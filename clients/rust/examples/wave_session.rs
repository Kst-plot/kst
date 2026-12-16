//! A session that starts its own Rust program: the kstrs counterpart of pykst's battery example.
//!
//! ```text
//! cargo run --example wave_session -- DIRECTORY
//! kst DIRECTORY/wave.kst
//! ```
//!
//! The first command writes, into DIRECTORY:
//! - `wave_producer`, a copy of this program (it is both the session maker and the script);
//! - `wave.kst`, a session with plots of the stream `wave`, and `./wave_producer --produce`
//!   in its session scripts (*File → Session Scripts...*), restarted if it crashes.
//!
//! It makes the session in a private kst with no window, so your own kst is left alone.
//!
//! Opening `wave.kst` asks first: Run Once, Run and Trust (remembered for this folder and
//! command) or Don't Run. The producer then streams a 1 kHz signal into kst (an IPC data
//! source, its own connection) and adds to kst:
//! - **Pause**, a checkable entry with an icon on the Scripts toolbar: stops and resumes
//!   the stream;
//! - **Next frequency** in the Scripts menu: cycles the signal's frequency.
//!
//! kst started it with `$KST_SESSION` set, so `Client::connect()` finds that kst, and
//! `$KST_SESSION_FILE` names the session file. kst stops it when the session is closed or
//! kst quits; its output is in the Session Scripts dialog.

use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

use kstrs::{json, ActionOptions, Client, Dtype, Icon, StartOptions, ViewEvent, Where};

const STREAM: &str = "wave";
const HZ: f64 = 1000.0;
const FREQUENCIES: [f64; 4] = [0.5, 1.0, 2.0, 5.0];

type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    if args.first().map(String::as_str) == Some("--produce") {
        produce()
    } else {
        make_session(Path::new(args.first().map_or(".", String::as_str)))
    }
}

/// Opens the stream `wave`: time, the signal, and the frequency it has.
fn open_stream(k: &Client) -> kstrs::Result<kstrs::Stream> {
    k.stream(STREAM)
        .field("t")
        .units("Time", "s")
        .field_spf("signal", 1, Dtype::F4)
        .units("Signal", "V")
        .field_spf("frequency", 1, Dtype::F4)
        .units("Frequency", "Hz")
        .open()
}

fn make_session(directory: &Path) -> Result<()> {
    std::fs::create_dir_all(directory)?;
    let directory = directory.canonicalize()?;
    let producer: PathBuf = directory.join("wave_producer");
    std::fs::copy(std::env::current_exe()?, &producer)?;

    let mut k = Client::start(StartOptions { headless: true, keep: false, ..Default::default() })?;
    // The stream is opened once here so the plots can name its fields; the session keeps
    // referring to IPC:wave, which fills in when the producer opens it again.
    let mut s = open_stream(&k)?;
    s.push(1).values("t", &[0.0f64]).values("signal", &[0.0f32]).values("frequency", &[FREQUENCIES[0] as f32]).send()?;
    s.flush()?;
    let ds = s.data_source().to_string();
    let window = (10.0 * HZ) as i64;
    let vector = |k: &mut Client, field: &str| {
        k.create("data_vector", json!({"data_source": ds, "field": field, "count_from_end": true, "num_frames": window}))
    };
    let t = vector(&mut k, "t")?;
    for (field, title, color) in [("signal", "The signal (last 10 s)", "blue"), ("frequency", "Its frequency", "black")] {
        let y = vector(&mut k, field)?;
        let c = k.create("curve", json!({"x": t, "y": y, "color": color}))?;
        let p = k.create("plot", json!({"title": title}))?;
        k.call(&p, "add", json!({"object": c}))?;
    }
    // Relative to the session file's folder, which is also the script's working directory.
    k.set_session_scripts(&[("./wave_producer --produce", true)])?;
    let session = k.save(Some(&directory.join("wave.kst")))?;
    s.close()?;
    println!("wrote {}; open it with: kst {}", session, session);
    Ok(())
}

fn produce() -> Result<()> {
    let mut k = Client::connect()?;
    println!("connected to kst for {}", std::env::var("KST_SESSION_FILE").unwrap_or_default());
    let mut s = open_stream(&k)?;

    k.add_action_with("pause", "Pause", Where::Toolbar, &ActionOptions {
        checkable: true,
        tooltip: Some("Pause the wave stream".into()),
        icon: Some(Icon::Theme("media-playback-pause".into())),
        ..Default::default()
    })?;
    k.add_action("frequency", "Next frequency", Where::Menu)?;

    let per_group = 50; // 20 groups a second
    let mut paused = false;
    let mut which = 0;
    let mut phase = 0.0f64;
    let mut frame: u64 = 0;
    let mut next = Instant::now();
    loop {
        // Ends with an error once kst closes the connection; kst also stops us itself.
        for e in k.poll_events()? {
            match e {
                ViewEvent::Action(a) if a.id == "pause" => {
                    paused = a.checked.unwrap_or(false);
                    println!("{}", if paused { "paused" } else { "resumed" });
                }
                ViewEvent::Action(a) if a.id == "frequency" => {
                    which = (which + 1) % FREQUENCIES.len();
                    println!("frequency {} Hz", FREQUENCIES[which]);
                }
                _ => {}
            }
        }
        if !paused {
            let f = FREQUENCIES[which];
            let mut t = Vec::with_capacity(per_group);
            let mut y = Vec::with_capacity(per_group);
            for i in 0..per_group {
                t.push((frame + i as u64) as f64 / HZ);
                phase += 2.0 * std::f64::consts::PI * f / HZ;
                y.push(phase.sin() as f32);
            }
            s.push(per_group).values("t", &t).values("signal", &y).values("frequency", &vec![f as f32; per_group]).send()?;
            frame += per_group as u64;
        }
        next += Duration::from_secs_f64(per_group as f64 / HZ);
        match next.checked_duration_since(Instant::now()) {
            Some(wait) => std::thread::sleep(wait),
            None => next = Instant::now(),
        }
    }
}
