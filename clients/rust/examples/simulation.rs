//! A simulation streaming its state into kst (an IPC data source).
//!
//! Six signals sampled at 1 kHz go to kst `--rate` times a second, in groups of
//! complete frames, while kst plots the last 10 s of each. The stream has its own
//! connection; this program's `Client` stays free and pings kst after each group
//! to measure how responsive kst's GUI stays.
//!
//! ```text
//! cargo run --release --example simulation -- [--rate HZ] [--seconds S] [--hz SAMPLE_HZ]
//!     [--fields N] [--camera] [--headless] [--flat-out]
//! ```
//!
//! `--flat-out` sends as fast as kst takes the data (a throughput test);
//! `--camera` adds a 64×64 image per frame; `--headless` starts a private kst
//! with no window.

use std::time::{Duration, Instant};

use kstrs::{json, Client, Dtype, StartOptions};

struct Options {
    rate: f64,
    seconds: f64,
    hz: f64,
    fields: usize,
    camera: bool,
    headless: bool,
    flat_out: bool,
}

fn options() -> Options {
    let mut o = Options { rate: 30.0, seconds: 20.0, hz: 1000.0, fields: 6, camera: false, headless: false, flat_out: false };
    let mut args = std::env::args().skip(1);
    while let Some(a) = args.next() {
        let mut value = || args.next().and_then(|v| v.parse::<f64>().ok()).expect("a number after the option");
        match a.as_str() {
            "--rate" => o.rate = value(),
            "--seconds" => o.seconds = value(),
            "--hz" => o.hz = value(),
            "--fields" => o.fields = value() as usize,
            "--camera" => o.camera = true,
            "--headless" => o.headless = true,
            "--flat-out" => o.flat_out = true,
            other => panic!("unknown option {}", other),
        }
    }
    o
}

fn percentile(v: &mut [f64], p: f64) -> f64 {
    if v.is_empty() {
        return f64::NAN;
    }
    v.sort_by(|a, b| a.partial_cmp(b).unwrap());
    v[((v.len() - 1) as f64 * p).round() as usize]
}

fn main() -> kstrs::Result<()> {
    let o = options();
    let mut k = if o.headless {
        Client::start(StartOptions { headless: true, keep: false, ..Default::default() })?
    } else {
        Client::connect_or_start(Some("simulation"), StartOptions::default())?
    };

    // The frame layout: time, then the signals; one frame per sample.
    let names: Vec<String> = (0..o.fields).map(|i| format!("s{}", i)).collect();
    let mut b = k.stream("sim").field("t").units("Time", "s");
    for n in &names {
        b = b.field_spf(n, 1, Dtype::F4).units("Signal", "V");
    }
    if o.camera {
        b = b.matrix("camera", Dtype::U1).units("Brightness", "");
    }
    let mut s = b.scalar("sample_rate", o.hz).string("model", "damped oscillators").open()?;
    let ds = s.data_source().to_string();

    // Plots of the last 10 s, one per signal, on a tab of their own.
    k.request("session.add_tab", json!({"name": "simulation"}))?;
    let window = (10.0 * o.hz) as i64;
    let t = k.create("data_vector", json!({"data_source": ds, "field": "t", "count_from_end": true, "num_frames": window}))?;
    for n in &names {
        let y = k.create("data_vector", json!({"data_source": ds, "field": n, "count_from_end": true, "num_frames": window}))?;
        let c = k.create("curve", json!({"x": t, "y": y}))?;
        let p = k.create("plot", json!({}))?;
        k.call(&p, "add", json!({"object": c}))?;
    }
    if o.camera {
        let m = k.create("data_matrix", json!({"data_source": ds, "field": "camera", "frame": -1}))?;
        let img = k.create("image", json!({"matrix": m}))?;
        let p = k.create("plot", json!({}))?;
        k.call(&p, "add", json!({"object": img}))?;
    }

    let per_group = if o.flat_out { (o.hz / 10.0).max(1.0) as usize } else { (o.hz / o.rate).round().max(1.0) as usize };
    let mut t_buf = vec![0f64; per_group];
    let mut sig: Vec<Vec<f32>> = vec![vec![0f32; per_group]; o.fields];
    let mut cam = if o.camera { vec![0u8; per_group * 64 * 64] } else { Vec::new() };

    let start = Instant::now();
    let mut frame: u64 = 0;
    let mut group: u64 = 0;
    let mut pings = Vec::new();
    let mut heartbeat = Vec::new();
    let mut send_ms = Vec::new();
    while start.elapsed().as_secs_f64() < o.seconds {
        // One group of frames of the simulation.
        for i in 0..per_group {
            let time = (frame + i as u64) as f64 / o.hz;
            t_buf[i] = time;
            for (j, v) in sig.iter_mut().enumerate() {
                let f = 0.2 + 0.3 * j as f64;
                v[i] = ((2.0 * std::f64::consts::PI * f * time).sin() * (-0.02 * time).exp()) as f32;
            }
            if o.camera {
                let phase = (time * 20.0) as usize;
                for (p, px) in cam[i * 4096..(i + 1) * 4096].iter_mut().enumerate() {
                    *px = ((p % 64 + p / 64 + phase) % 256) as u8;
                }
            }
        }
        let sent = Instant::now();
        let mut push = s.push(per_group).values("t", &t_buf);
        for (n, v) in names.iter().zip(&sig) {
            push = push.values(n, v);
        }
        if o.camera {
            push = push.matrix("camera", &cam, 64, 64);
        }
        push.send()?;
        send_ms.push(sent.elapsed().as_secs_f64() * 1e3);
        frame += per_group as u64;
        group += 1;

        // How responsive is kst? A ping is answered by kst's I/O thread at once;
        // heartbeat_age_ms says how long ago the GUI thread last got round to its timer.
        if group % 3 == 0 || o.flat_out {
            let p0 = Instant::now();
            let r = k.request("ping", json!({}))?;
            pings.push(p0.elapsed().as_secs_f64() * 1e3);
            heartbeat.push(r["gui"]["heartbeat_age_ms"].as_f64().unwrap_or(f64::NAN));
        }
        if !o.flat_out {
            let next = start + Duration::from_secs_f64(group as f64 / o.rate);
            if let Some(wait) = next.checked_duration_since(Instant::now()) {
                std::thread::sleep(wait);
            }
        }
    }
    s.flush()?;
    let elapsed = start.elapsed().as_secs_f64();
    k.wait_for_data()?;
    let shown = k.get_prop(&t, "length")?;
    let bytes_per_frame = 8 + 4 * o.fields + if o.camera { 4096 } else { 0 };
    println!(
        "sent {} frames in {} groups in {:.1} s: {:.0} frames/s, {:.2} MB/s; kst has {} frames, plots show {}",
        frame,
        group,
        elapsed,
        frame as f64 / elapsed,
        frame as f64 * bytes_per_frame as f64 / elapsed / 1e6,
        s.frame_count(),
        shown
    );
    println!(
        "send(): median {:.2} ms, 99% {:.2} ms | ping: median {:.2} ms, max {:.2} ms | GUI heartbeat age: median {:.0} ms, max {:.0} ms",
        percentile(&mut send_ms.clone(), 0.5),
        percentile(&mut send_ms, 0.99),
        percentile(&mut pings.clone(), 0.5),
        percentile(&mut pings, 1.0),
        percentile(&mut heartbeat.clone(), 0.5),
        percentile(&mut heartbeat, 1.0)
    );
    s.close()?;
    Ok(())
}
