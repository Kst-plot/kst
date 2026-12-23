//! kstrs against a headless kst (devel-docs/ipc_protocol.md).
//!
//! Needs a kst binary in $KST_BINARY; each test passes without doing anything if it is unset.

use std::fs;
use std::io::Write;
use std::path::PathBuf;
use std::time::Duration;

use kstrs::{
    as_f64, float, json, ActionOptions, Array, Attachments, CloseReason, Client, CreateOptions, DataRange, Error,
    ErrorKind, ExportOptions, Icon, NotificationKind, StartOptions, ViewEvent, Where,
};

fn kst() -> Option<PathBuf> {
    let path = PathBuf::from(std::env::var_os("KST_BINARY")?);
    path.exists().then_some(path)
}

fn start() -> Option<Client> {
    let kst = match kst() {
        Some(k) => k,
        None => {
            eprintln!("KST_BINARY is not set: skipped");
            return None;
        }
    };
    Some(Client::start(StartOptions { kst: Some(kst), headless: true, keep: false, ..Default::default() }).expect("kst starts"))
}

fn data_file(name: &str) -> PathBuf {
    let dir = std::env::temp_dir().join(format!("kstrs-test-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    let path = dir.join(name);
    let text: String = (1..=100).map(|i| format!("{} {}\n", i, i * i)).collect();
    fs::write(&path, text).unwrap();
    path
}

fn kind<T: std::fmt::Debug>(r: Result<T, Error>) -> ErrorKind {
    r.expect_err("an error").kind().expect("a kst error")
}

#[test]
fn hello_and_info() {
    let Some(mut k) = start() else { return };
    assert_eq!(k.protocol_version(), "1.0");
    assert!(!k.kst_version().is_empty());
    let info = k.session_info().unwrap();
    assert_eq!(info["private"], json!(true));
    assert_eq!(info["headless"], json!(true));
}

#[test]
fn objects() {
    let Some(mut k) = start() else { return };
    let file = data_file("objects.dat");
    let ds = k.create("data_source", json!({"file": kstrs::path(&file)})).unwrap();
    // An ASCII file is an ascii_source, a data_source subtype (section 13.5).
    assert_eq!(k.type_of(&ds).unwrap(), "ascii_source");
    assert_eq!(k.get(&ds, &["data_line"]).unwrap()["data_line"], json!(1));
    let x = k.create("data_vector", json!({"data_source": ds, "field": "Column 1"})).unwrap();
    let y = k.create("data_vector", json!({"data_source": ds, "field": "Column 2", "name": "squares"})).unwrap();
    k.wait_for_data().unwrap();
    let props = k.get(&y, &["length", "max", "name"]).unwrap();
    assert_eq!(props["length"], json!(100));
    assert_eq!(as_f64(&props["max"]), Some(10000.0));
    assert_eq!(props["name"], json!("squares"));
    k.set(&y, json!({"num_frames": 10})).unwrap();
    k.wait_for_data().unwrap();
    assert_eq!(k.get_prop(&y, "length").unwrap(), json!(10));

    let c = k.create("curve", json!({"x": x, "y": y, "color": "red"})).unwrap();
    assert_eq!(k.get_prop(&c, "color").unwrap(), json!("#ff0000"));
    assert_eq!(k.get_prop(&c, "y_error").unwrap(), json!(null));
    let p = k.create("plot", json!({})).unwrap();
    assert_eq!(k.call(&p, "add", json!({"object": c})).unwrap(), None);
    assert_eq!(k.get_prop(&p, "relations").unwrap(), json!([c]));

    let s = k.create("scalar", json!({"value": float(f64::NAN)})).unwrap();
    assert!(as_f64(&k.get_prop(&s, "value").unwrap()).unwrap().is_nan());

    let found = k.list(Some("vector"), Some("squares")).unwrap();
    assert_eq!(found.len(), 1);
    assert_eq!(found[0].handle, y);
    assert_eq!(found[0].type_name, "data_vector");
}

#[test]
fn errors() {
    let Some(mut k) = start() else { return };
    let file = data_file("errors.dat");
    let ds = k.create("data_source", json!({"file": kstrs::path(&file)})).unwrap();
    let e = k.create("data_vector", json!({"data_source": ds, "field": "nope"})).unwrap_err();
    match &e {
        Error::Kst(err) => {
            assert_eq!(err.kind, ErrorKind::DataSourceError);
            assert_eq!(err.param(), Some("field"));
        }
        other => panic!("unexpected {:?}", other),
    }
    assert_eq!(kind(k.create("no_such_type", json!({}))), ErrorKind::NoSuchType);
    assert_eq!(kind(k.get("V999", &[])), ErrorKind::NoSuchObject);
    assert_eq!(kind(k.create("generated_vector", json!({"bogus": 1}))), ErrorKind::InvalidParams);
    assert_eq!(kind(k.request("no.such.method", json!({}))), ErrorKind::UnknownMethod);
    let v = k.create("generated_vector", json!({})).unwrap();
    let c = k.create("curve", json!({"x": v, "y": v})).unwrap();
    match k.delete(&v, false) {
        Err(Error::Kst(err)) => {
            assert_eq!(err.kind, ErrorKind::InUse);
            assert_eq!(err.used_by(), vec![c.clone()]);
        }
        other => panic!("unexpected {:?}", other),
    }
    let mut deleted = k.delete(&v, true).unwrap();
    deleted.sort();
    let mut expected = vec![v, c];
    expected.sort();
    assert_eq!(deleted, expected);
}

#[test]
fn batches() {
    let Some(mut k) = start() else { return };
    let mut b = k.batch();
    let x = b.create("generated_vector", json!({"from": 0, "to": 1, "num_samples": 11}));
    let e = b.create("equation", json!({"equation": "x^2", "x": x.handle()}));
    let get = b.request("object.get", json!({"handle": e.handle(), "props": ["x"]}));
    let results = k.send_batch(b).unwrap();
    assert_eq!(results.len(), 3);
    let x_handle = results[x.index()].as_ref().unwrap()["handle"].clone();
    assert_eq!(results[get.index()].as_ref().unwrap()["props"]["x"], x_handle);

    let mut b = k.batch();
    let bad = b.create("no_such_type", json!({}));
    let dependent = b.create("curve", json!({"x": bad.handle(), "y": bad.handle()}));
    let results = k.send_batch(b).unwrap();
    assert_eq!(results[bad.index()].as_ref().unwrap_err().kind, ErrorKind::NoSuchType);
    assert_eq!(results[dependent.index()].as_ref().unwrap_err().kind, ErrorKind::DependencyFailed);
}

#[test]
fn session_calls() {
    let Some(mut k) = start() else { return };
    k.create("scalar", json!({"value": 42, "name": "answer"})).unwrap();
    let file = data_file("session.kst");
    assert_eq!(k.save(Some(&file)).unwrap(), file.to_string_lossy());
    k.clear().unwrap();
    assert!(k.list(None, Some("answer")).unwrap().is_empty());
    k.open(&file).unwrap();
    assert_eq!(k.list(None, Some("answer")).unwrap().len(), 1);
    assert_eq!(k.tabs().unwrap()[0].0, 0);
    assert_eq!(k.describe().unwrap()["protocol_version"], json!("1.0"));
}

#[test]
fn timeout_cancels() {
    let Some(mut k) = start() else { return };
    let r = k.request_with_timeout("session.wait_for_data", json!({}), Some(Duration::ZERO));
    assert!(matches!(r, Err(Error::Timeout)));
    assert_eq!(k.tabs().unwrap().len(), 1);
}

/// Waits for kst to close the connection after quit(): kst answers session.quit first
/// and exits a moment later, so a request sent at once can still be answered.
fn wait_closed(k: &mut Client) {
    let deadline = std::time::Instant::now() + Duration::from_secs(10);
    while k.next_notification(Some(Duration::from_millis(200))).is_ok() {
        assert!(std::time::Instant::now() < deadline, "kst did not close the connection after quit");
    }
}

#[test]
fn quit() {
    let Some(mut k) = start() else { return };
    k.quit().unwrap();
    wait_closed(&mut k);
    match k.tabs() {
        Err(Error::ConnectionClosed { reason, .. }) => assert_eq!(reason, CloseReason::Quit),
        other => panic!("unexpected {:?}", other),
    }
    assert!(k.take_events().iter().any(|e| e.method == "session.closing"));
}

#[test]
fn not_running_and_startup_failure() {
    assert!(matches!(Client::connect_path("/nonexistent/kst.sock"), Err(Error::NotRunning(_))));
    if kst().is_none() {
        return;
    }
    let r = Client::start(StartOptions { kst: Some("/bin/false".into()), headless: true, keep: false, ..Default::default() });
    assert!(matches!(r, Err(Error::StartupFailed { .. })));
}

#[test]
fn editable_vectors() {
    let Some(mut k) = start() else { return };
    let v = k.editable_vector(&[1u16, 2, 3]).unwrap();
    assert_eq!(k.type_of(&v).unwrap(), "editable_vector");
    let a = k.values(&v).unwrap();
    assert_eq!(a.dtype(), "f8");
    assert_eq!(a.shape(), &[3]);
    assert_eq!(a.to_f64(), vec![1.0, 2.0, 3.0]);
    assert!(!k.get(&v, &[]).unwrap().contains_key("values")); // bulk
    let big: Vec<f64> = (0..1_000_000).map(|i| i as f64 * 0.5).collect();
    k.set_values(&v, &big).unwrap();
    assert_eq!(k.values(&v).unwrap().to_f64(), big);
    k.set_values(&v, &[f64::NAN, -1.0]).unwrap();
    let back = k.values(&v).unwrap().to_f64();
    assert!(back[0].is_nan() && back[1] == -1.0);
    for values in [vec![1i8, -2], vec![0, 127]] {
        k.set_values(&v, &values).unwrap();
        assert_eq!(k.values(&v).unwrap().to_f64(), values.iter().map(|&x| x as f64).collect::<Vec<_>>());
    }
    // Plain JSON arrays work too.
    k.set(&v, json!({"values": [4, 5]})).unwrap();
    assert_eq!(k.get_prop(&v, "length").unwrap(), json!(2));
    assert_eq!(kind(k.set_values::<f64>(&v, &[])), ErrorKind::InvalidParams);
    // A blob attached but not referred to.
    let mut att = Attachments::new();
    att.add(Array::from_slice(&[1.0f32]));
    assert_eq!(kind(k.request_attached("ping", json!({}), att)), ErrorKind::InvalidParams);
    // Data vectors' values.
    let file = data_file("values.dat");
    let ds = k.create("data_source", json!({"file": kstrs::path(&file)})).unwrap();
    let y = k.create("data_vector", json!({"data_source": ds, "field": "Column 2"})).unwrap();
    k.wait_for_data().unwrap();
    assert_eq!(k.values(&y).unwrap().to_f64(), (1..=100).map(|i| (i * i) as f64).collect::<Vec<_>>());
}

#[test]
fn matrices_images_and_batches() {
    let Some(mut k) = start() else { return };
    let z: Vec<f32> = (0..12).map(|i| i as f32).collect();
    assert!(matches!(k.editable_matrix(&z, 5, 2), Err(Error::InvalidArgument(_))));
    let m = k.editable_matrix(&z, 3, 4).unwrap();
    let props = k.get(&m, &["width", "height"]).unwrap();
    assert_eq!((props["width"].clone(), props["height"].clone()), (json!(4), json!(3)));
    let a = k.values(&m).unwrap();
    assert_eq!(a.shape(), &[3, 4]);
    assert_eq!(a.to_f64(), (0..12).map(|i| i as f64).collect::<Vec<_>>());
    let im = k.create("image", json!({"matrix": m, "palette": "spectrum"})).unwrap();
    let p = k.create("plot", json!({})).unwrap();
    k.call(&p, "add", json!({"object": im})).unwrap();
    k.set_matrix_values(&m, &vec![1.0f64; 40 * 30], 30, 40).unwrap();
    k.wait_for_data().unwrap();
    assert_eq!(k.get_prop(&m, "width").unwrap(), json!(40));

    let mut b = k.batch();
    let one = b.attach(Array::from_slice(&[1.0, 2.0]));
    let two = b.attach(Array::from_slice(&[3i32, 4, 5]));
    let r1 = b.create("editable_vector", json!({"values": one}));
    let r2 = b.create("editable_vector", json!({"values": two}));
    b.create("curve", json!({"x": r1.handle(), "y": r1.handle()}));
    let results = k.send_batch(b).unwrap();
    let h2 = results[r2.index()].as_ref().unwrap()["handle"].as_str().unwrap().to_string();
    assert_eq!(k.values(&h2).unwrap().to_f64(), vec![3.0, 4.0, 5.0]);
    assert!(results.iter().all(|r| r.is_ok()));
}

#[test]
fn export() {
    let Some(mut k) = start() else { return };
    let x = k.editable_vector(&[0.0, 1.0, 2.0]).unwrap();
    let c = k.create("curve", json!({"x": x, "y": x})).unwrap();
    let p = k.create("plot", json!({})).unwrap();
    k.call(&p, "add", json!({"object": c})).unwrap();
    k.wait_for_data().unwrap();
    let png = k.export(&ExportOptions { size: Some((120.0, 80.0)), ..Default::default() }).unwrap();
    assert_eq!(png.len(), 1);
    assert!(png[0].starts_with(b"\x89PNG"));
    assert_eq!(&png[0][16..24], &[0, 0, 0, 120, 0, 0, 0, 80]);
    let pdf = k
        .export(&ExportOptions { format: Some("pdf".into()), item: Some(p.clone()), size: Some((200.0, 0.0)), ..Default::default() })
        .unwrap();
    assert!(pdf[0].starts_with(b"%PDF"));
    let dir = std::env::temp_dir().join(format!("kstrs-export-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    let files = k.export_to_file(dir.join("plot.svg"), &ExportOptions { size: Some((100.0, 100.0)), ..Default::default() }).unwrap();
    assert_eq!(files.len(), 1);
    assert!(fs::read_to_string(&files[0]).unwrap().contains("<svg"));
    assert_eq!(kind(k.export(&ExportOptions { format: Some("doc".into()), ..Default::default() })), ErrorKind::InvalidParams);
    assert_eq!(kind(k.export_to_file("/nonexistent/dir/x.png", &ExportOptions::default())), ErrorKind::OperationFailed);
    let _ = fs::remove_dir_all(&dir);
}

fn fake_kst(name: &str, version: &str, exits: bool) -> PathBuf {
    use std::os::unix::fs::PermissionsExt;
    let dir = std::env::temp_dir().join(format!("kstrs-old-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    let path = dir.join(name);
    let rest = if exits { "exit 1\n" } else { "exec sleep 60\n" };
    fs::write(&path, format!("#!/bin/sh\nif [ \"$1\" = \"--version\" ]; then echo \"Kst {}\"; exit 0; fi\n{}", version, rest)).unwrap();
    fs::set_permissions(&path, fs::Permissions::from_mode(0o755)).unwrap();
    path
}

/// Client::start on a script just written. Another test thread starting a process at the same
/// moment can briefly hold the script open for writing ("Text file busy"); try again then.
fn start_fake(kst: PathBuf) -> Result<Client, Error> {
    for _ in 0..50 {
        match Client::start(StartOptions { kst: Some(kst.clone()), headless: true, keep: false, ..Default::default() }) {
            Err(Error::StartupFailed { message, .. }) if message.contains("os error 26") => {
                std::thread::sleep(Duration::from_millis(20))
            }
            other => return other,
        }
    }
    panic!("{} stayed busy", kst.display());
}

#[test]
fn old_kst() {
    let began = std::time::Instant::now();
    match start_fake(fake_kst("kst-old", "3.2.1", false)) {
        Err(e @ Error::KstTooOld { .. }) => {
            assert!(e.is_startup_failure());
            let text = e.to_string();
            assert!(text.starts_with("kst 3.2.1 at "), "{}", text);
            assert!(text.ends_with("kstrs needs kst 3.3.0 or newer"), "{}", text);
        }
        other => panic!("expected KstTooOld, got {:?}", other.err()),
    }
    assert!(began.elapsed() < Duration::from_secs(15));
    assert!(matches!(start_fake(fake_kst("kst-older", "2.0.8", true)), Err(Error::KstTooOld { .. })));
    assert!(matches!(start_fake(fake_kst("kst-new", "3.2.90", true)), Err(Error::StartupFailed { .. })));
    match Client::connect_named("no-such-kstrs-session") {
        Err(Error::NotRunning(m)) => assert!(m.contains("older than 3.3.0"), "{}", m),
        other => panic!("expected NotRunning, got {:?}", other.err()),
    }
}

#[test]
fn plugins() {
    let Some(mut k) = start() else { return };
    // Every plugin is a type of its own in describe.
    let d = k.describe().unwrap();
    assert_eq!(d["types"]["gaussian_fit"]["plugin"], json!("Gaussian Fit"));
    assert_eq!(d["types"]["gaussian_fit"]["inherits"], json!("fit"));
    assert_eq!(d["types"]["polynomial_fit"]["properties"]["order"]["type"]["or_value"], json!(true));

    let xs: Vec<f64> = (0..=200).map(|i| -5.0 + 0.05 * i as f64).collect();
    let ys: Vec<f64> = xs.iter().map(|x| 3.0 * (-0.5 * ((x - 0.7) / 1.2).powi(2)).exp() + 0.5).collect();
    let x = k.editable_vector(&xs).unwrap();
    let y = k.editable_vector(&ys).unwrap();
    let fit = k.create("gaussian_fit", json!({"x": x, "y": y})).unwrap();
    assert_eq!(k.type_of(&fit).unwrap(), "gaussian_fit");
    k.wait_for_data().unwrap();
    let props = k.get(&fit, &["parameters", "fit", "parameter_names", "error"]).unwrap();
    assert_eq!(props["error"], json!(""));
    assert_eq!(props["parameter_names"], json!(["A", "\\sigma", "x_o", "C"]));
    let p = k.values(props["parameters"].as_str().unwrap()).unwrap().to_f64();
    for (got, want) in p.iter().zip([3.0, 1.2, 0.7, 0.5]) {
        assert!((got - want).abs() < 1e-4, "{p:?}");
    }
    // The fitted curve can be plotted.
    k.create("curve", json!({"x": x, "y": props["fit"]})).unwrap();

    // A number for a scalar input, a {"value": ...} for a string input.
    let poly = k.create("polynomial_fit", json!({"x": x, "y": y, "order": 3})).unwrap();
    k.set(&poly, json!({"order": 4})).unwrap();
    k.wait_for_data().unwrap();
    assert_eq!(k.get_prop(&poly, "parameter_names").unwrap().as_array().unwrap().len(), 5);
    let gf = k
        .create("generic_filter", json!({"vector": y, "numerator": {"value": "1"}, "denominator": {"value": "1;0.1"}}))
        .unwrap();
    let num = k.get_prop(&gf, "numerator").unwrap();
    assert_eq!(k.get_prop(num.as_str().unwrap(), "value").unwrap(), json!("1"));
    assert_eq!(kind(k.create("polynomial_fit", json!({"x": x}))), ErrorKind::InvalidParams);

    // Spectrograms.
    let g = k.create("spectrogram", json!({"vector": y, "window_size": 50})).unwrap();
    k.wait_for_data().unwrap();
    assert!(k.get_prop(&g, "matrix").unwrap().as_str().unwrap().starts_with('M'));
    assert_eq!(kind(k.delete(&fit, false)), ErrorKind::InUse);
    assert!(k.delete(&fit, true).unwrap().contains(&fit));
}

#[test]
fn live_updates() {
    let Some(mut k) = start() else { return };
    let file = data_file("live.dat");
    let ds = k.create("data_source", json!({"file": file.to_str().unwrap()})).unwrap();
    let v = k.create("data_vector", json!({"data_source": ds, "field": "Column 1"})).unwrap();
    k.wait_for_data().unwrap();
    let all = k.read_frames(&v, None).unwrap();
    assert_eq!((all.from_frame, all.to_frame, all.values.len()), (0, 100, 100));
    assert!(k.read_frames(&v, Some(all.to_frame)).unwrap().values.is_empty());

    let generation = k.watch(true, false).unwrap();
    k.poll_notifications().unwrap();
    let text: String = (101..=103).map(|i| format!("{} {}\n", i, i * i)).collect();
    fs::OpenOptions::new().append(true).open(&file).unwrap().write_all(text.as_bytes()).unwrap();
    k.wait_for_data().unwrap();
    let n = k.next_notification(Some(Duration::from_secs(10))).unwrap().expect("a notification");
    assert_eq!(n.kind, NotificationKind::Data);
    assert_eq!(n.generation, generation);
    assert!(!n.reset);
    let new = k.read_frames(&v, Some(all.to_frame)).unwrap();
    assert_eq!(new.values, vec![101.0, 102.0, 103.0]);
    k.poll_notifications().unwrap();
    assert_eq!(k.next_notification(Some(Duration::from_millis(500))).unwrap(), None);

    k.clear().unwrap();
    let n = k.next_notification(Some(Duration::from_secs(10))).unwrap().expect("a notification");
    assert!(n.reset);

    k.notify_user("hello", "warning", Some(100)).unwrap();
    assert_eq!(kind(k.notify_user("hello", "alarm", None)), ErrorKind::InvalidParams);
}

#[test]
fn temporary_and_replace() {
    let Some(mut k) = start() else { return };
    let (t, replaced) = k
        .create_with("generated_vector", json!({"name": "helper"}), CreateOptions { temporary: true, replace: false })
        .unwrap();
    assert!(!replaced);
    assert_eq!(k.get_prop(&t, "temporary").unwrap(), json!(true));
    let (a, _) = k.create_with("scalar", json!({"name": "s", "value": 1}), CreateOptions { replace: true, ..Default::default() }).unwrap();
    let (b, replaced) = k.create_with("scalar", json!({"name": "s", "value": 2}), CreateOptions { replace: true, ..Default::default() }).unwrap();
    assert_eq!((a.as_str(), replaced), (b.as_str(), true));
    assert_eq!(as_f64(&k.get_prop(&b, "value").unwrap()), Some(2.0));
}

// ---- IPC data sources (section 11)

fn vector(k: &mut Client, ds: &str, field: &str) -> String {
    k.create("data_vector", json!({"data_source": ds, "field": field})).unwrap()
}

#[test]
fn stream_appends_pipelined() {
    let Some(mut k) = start() else { return };
    let mut s = k
        .stream("rs1")
        .field("t")
        .units("Time", "s")
        .field_spf("x", 4, kstrs::Dtype::I2)
        .matrix("cam", kstrs::Dtype::U1)
        .units("Intensity", "counts")
        .geometry(0.0, 0.0, 0.5, 0.5)
        .scalar("gain", 2.5)
        .string("cfg", "fast")
        .buffer_frames(1000)
        .open()
        .unwrap();
    assert_eq!(s.run(), 1);
    assert_eq!(s.buffer()["frames"], json!(1000));
    let ds = s.data_source().to_string();
    // 100 groups without waiting for answers; f64 values go in as i2 and u1.
    for g in 0..100 {
        let t = [g as f64];
        let x: Vec<f64> = (0..4).map(|i| (g * 4 + i) as f64).collect();
        let img: Vec<u8> = (0..6).map(|i| (g + i) as u8).collect();
        s.push(1).values("t", &t).values("x", &x).matrix("cam", &img, 2, 3).send().unwrap();
    }
    // Matrices of two sizes in one group.
    s.push(2).values("t", &[100.0, 101.0]).values("x", &[0i16; 8]).matrix("cam", &[1u8], 1, 1).matrix("cam", &[7u8; 4], 2, 2).send().unwrap();
    s.flush().unwrap();
    assert_eq!(s.frame_count(), 102);
    k.wait_for_data().unwrap();
    let t = vector(&mut k, &ds, "t");
    let x = vector(&mut k, &ds, "x");
    k.wait_for_data().unwrap();
    let tv = k.values(&t).unwrap().to_f64();
    assert_eq!(tv.len(), 102);
    assert_eq!(tv[99], 99.0);
    assert_eq!(k.values(&x).unwrap().to_f64()[5], 5.0);
    let m = k.create("data_matrix", json!({"data_source": ds, "field": "cam", "frame": 101})).unwrap();
    k.wait_for_data().unwrap();
    assert_eq!(k.get_prop(&m, "width").unwrap(), json!(2));
    let props = k.get(&ds, &["type", "producer", "scalars", "strings"]).unwrap();
    assert_eq!(props["type"], json!("ipc_source"));
    assert_eq!(props["producer"], json!(true));
    // Errors come back from a later call.
    let e = s.push(1).values("t", &[1.0]).send();
    assert!(matches!(e, Err(Error::InvalidArgument(_))), "{:?}", e);
    s.close().unwrap();
    assert_eq!(k.get(&ds, &["producer"]).unwrap()["producer"], json!(false));
    assert!(k.streams().unwrap().iter().any(|v| v["name"] == json!("rs1")));
}

#[test]
fn stream_in_use_and_delete() {
    let Some(mut k) = start() else { return };
    let s = k.stream("rs2").field("a").open().unwrap();
    let e = k.stream("rs2").field("a").open();
    assert_eq!(kind(e.map(|_| ())), ErrorKind::InUse);
    // A session data source before any producer: it waits, then fills in.
    let ds = k.create("data_source", json!({"file": kstrs::path("IPC:rs3")})).unwrap();
    assert_eq!(k.get_prop(&ds, "initialized").unwrap(), json!(false));
    let mut p = k.stream("rs3").field("a").open().unwrap();
    p.push(3).values("a", &[1.0, 2.0, 3.0]).send().unwrap();
    p.flush().unwrap();
    k.wait_for_data().unwrap();
    let v = vector(&mut k, &ds, "a");
    k.wait_for_data().unwrap();
    assert_eq!(k.values(&v).unwrap().to_f64(), vec![1.0, 2.0, 3.0]);
    k.delete_stream("rs3").unwrap();
    k.wait_for_data().unwrap();
    assert_eq!(k.get_prop(&ds, "initialized").unwrap(), json!(false));
    drop(s);
    drop(p);
}

#[test]
fn stream_big_group_is_split() {
    let Some(k) = start() else { return };
    // 3 frames of a 1500×1500 f8 matrix: 54 MB, more than 16 MiB: sent as 3 appends.
    let mut s = k.stream("rs4").field("t").matrix("m", kstrs::Dtype::F8).open().unwrap();
    let img = vec![1.5f64; 3 * 1500 * 1500];
    s.push(3).values("t", &[0.0, 1.0, 2.0]).matrix("m", &img, 1500, 1500).send().unwrap();
    s.flush().unwrap();
    assert_eq!(s.frame_count(), 3);
}

// ---- interaction (section 12)

fn plot_with_curve(k: &mut Client, file: &str) -> (String, String) {
    let file = data_file(file);
    let ds = k.create("data_source", json!({"file": kstrs::path(&file)})).unwrap();
    let x = vector(k, &ds, "Column 1");
    let y = vector(k, &ds, "Column 2");
    let c = k.create("curve", json!({"x": x, "y": y})).unwrap();
    let p = k.create("plot", json!({})).unwrap();
    k.call(&p, "add", json!({"object": c})).unwrap();
    k.set(&p, json!({"x_range": [0, 100], "y_range": [0, 10000]})).unwrap();
    k.wait_for_data().unwrap();
    (p, c)
}

#[test]
fn actions() {
    let Some(mut k) = start() else { return };
    k.add_action("fit", "Fit Lorentzian", Where::Curve).unwrap();
    k.add_action_with("run", "Start run", Where::Toolbar, &ActionOptions {
        checkable: true,
        tooltip: Some("Starts it".into()),
        icon: Some(Icon::Theme("media-playback-start".into())),
        ..Default::default()
    })
    .unwrap();
    let list = k.list_actions().unwrap();
    assert_eq!(list.len(), 2);
    assert_eq!(list[0]["where"], json!("curve"));
    assert_eq!(list[1]["icon"], json!("media-playback-start"));
    assert_eq!(list[1]["checkable"], json!(true));
    k.set_action("run", json!({"enabled": false, "text": "Stop run"})).unwrap();
    k.set_action_icon("run", Some(Icon::Image(b"not an image".to_vec()))).unwrap();
    let list = k.list_actions().unwrap();
    assert_eq!((list[1]["enabled"].clone(), list[1]["text"].clone()), (json!(false), json!("Stop run")));
    assert_eq!(list[1]["icon"], json!(true));
    k.set_action_icon("run", None).unwrap();
    assert_eq!(k.list_actions().unwrap()[1]["icon"], json!(null));
    assert_eq!(kind(k.set_action("nope", json!({"enabled": true}))), ErrorKind::InvalidParams);
    assert_eq!(kind(k.request("action.add", json!({"id": "x", "text": "x", "where": "nowhere"}))), ErrorKind::InvalidParams);
    k.remove_action("fit").unwrap();
    assert_eq!(k.list_actions().unwrap().len(), 1);
}

#[test]
fn range_events() {
    let Some(mut k) = start() else { return };
    let (p, _c) = plot_with_curve(&mut k, "ranges.dat");
    k.watch_view(false, true).unwrap();
    std::thread::sleep(Duration::from_millis(300));
    let _ = k.poll_events().unwrap();
    k.set(&p, json!({"x_range": [10, 30]})).unwrap();
    let mut found = None;
    while let Some(e) = k.next_event(Some(Duration::from_secs(5))).unwrap() {
        if let ViewEvent::Range(r) = e {
            if r.x_range == (10.0, 30.0) {
                found = Some(r);
                break;
            }
        }
    }
    let r = found.expect("a range event");
    assert_eq!(r.plot.as_deref(), Some(p.as_str()));
    assert_eq!(r.y_range, (0.0, 10000.0));
    assert_eq!(r.x_zoom_mode, "fixed");
    assert!(!r.stale);
}

#[test]
fn curve_data() {
    let Some(mut k) = start() else { return };
    let (_p, c) = plot_with_curve(&mut k, "curvedata.dat");
    let d = k.curve_data(&c, Some((20.0, 10.0)), None, false).unwrap();
    assert_eq!(d.x, (10..=20).map(f64::from).collect::<Vec<_>>());
    assert_eq!(d.y[0], 100.0);
    assert_eq!(d.index, (9..=19).collect::<Vec<i64>>());
    assert_eq!(d.x_error, None);
    let d = k.curve_data(&c, Some((0.0, 100.0)), Some((0.0, 50.0)), false).unwrap();
    assert_eq!(d.x, vec![1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0]);
    assert_eq!(k.curve_data(&c, None, None, false).unwrap().x.len(), 100);
    assert!(k.curve_data(&c, Some((1000.0, 2000.0)), None, false).unwrap().x.is_empty());
}

#[test]
fn session_scripts() {
    let Some(kst) = kst() else { return };
    let dir = std::env::temp_dir().join(format!("kstrs-scripts-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    let session = dir.join("session.kst");
    {
        let mut maker = start().unwrap();
        assert!(maker.session_scripts().unwrap().is_empty());
        maker.set_session_scripts(&[("sh -c 'echo \"$KST_SESSION_FILE\" > ran.txt'", false)]).unwrap();
        let listed = maker.request("session.get", json!({"props": ["scripts"]})).unwrap();
        assert_eq!(listed["props"]["scripts"][0]["restart"], json!("never"));
        maker.save(Some(&session)).unwrap();
    }
    let mut k = Client::start(StartOptions {
        kst: Some(kst),
        headless: true,
        keep: false,
        run_session_scripts: true,
        args: vec![session.to_string_lossy().into_owned()],
        ..Default::default()
    })
    .unwrap();
    let deadline = std::time::Instant::now() + Duration::from_secs(10);
    while k.session_scripts().unwrap()[0]["state"] != json!("exited") && std::time::Instant::now() < deadline {
        std::thread::sleep(Duration::from_millis(50));
    }
    let s = &k.session_scripts().unwrap()[0];
    assert_eq!(s["exit_code"], json!(0));
    assert_eq!(s["trusted"], json!(false));
    let ran = fs::read_to_string(dir.join("ran.txt")).unwrap();
    assert!(ran.trim().ends_with("session.kst"));
    drop(k);
    let _ = fs::remove_dir_all(&dir);
}

#[test]
fn reconnect_restart() {
    let Some(mut k) = start() else { return };
    k.add_action_with("run", "Start run", Where::Toolbar, &ActionOptions {
        checkable: true,
        checked: true,
        icon: Some(Icon::Theme("media-playback-start".into())),
        ..Default::default()
    })
    .unwrap();
    k.set_action("run", json!({"text": "Stop run"})).unwrap();
    k.add_action("gone", "Gone", Where::Curve).unwrap();
    k.remove_action("gone").unwrap();
    k.watch(true, false).unwrap();
    let first_pid = k.session_info().unwrap()["pid"].clone();
    let mut s = k.stream("re").field("x").open().unwrap();
    k.quit().unwrap();
    wait_closed(&mut k);
    assert!(k.tabs().is_err());
    assert!(!k.connected());
    k.reconnect(Duration::from_secs(30), true).unwrap();
    assert!(k.connected());
    assert_ne!(k.session_info().unwrap()["pid"], first_pid);
    let actions = k.list_actions().unwrap();
    assert_eq!(actions.len(), 1);
    assert_eq!(
        (actions[0]["id"].clone(), actions[0]["text"].clone(), actions[0]["checked"].clone(), actions[0]["icon"].clone()),
        (json!("run"), json!("Stop run"), json!(true), json!("media-playback-start"))
    );
    // The data watch is back.
    k.editable_vector(&[1.0, 2.0]).unwrap();
    k.wait_for_data().unwrap();
    let n = k.next_notification(Some(Duration::from_secs(5))).unwrap();
    assert!(n.is_some());
    // Streams are reopened by the program: a new run on the new kst.
    s.reopen(&k).unwrap();
    s.push(2).values("x", &[1.0, 2.0]).send().unwrap();
    s.flush().unwrap();
    assert_eq!(s.frame_count(), 2);
    assert!(k.streams().unwrap().iter().any(|v| v["name"] == json!("re")));
    s.close().unwrap();
}

#[test]
fn reconnect_rules() {
    let Some(k) = start() else { return };
    let mut other = Client::connect_path(k.socket()).unwrap();
    assert!(matches!(other.reconnect(Duration::from_secs(1), true), Err(Error::InvalidArgument(_))));
    // Without restart: a connected client gets a new connection to the same kst.
    other.watch_view(true, false).unwrap();
    other.reconnect(Duration::from_secs(5), false).unwrap();
    assert!(other.connected());
    assert!(!other.tabs().unwrap().is_empty());
    drop(other);
    drop(k);
}

#[test]
fn view_item_helpers() {
    let Some(mut k) = start() else { return };
    let p1 = k.create("plot", json!({})).unwrap();
    let p2 = k.create("plot", json!({})).unwrap();
    let l = k.label("x^2").unwrap();
    assert_eq!(k.type_of(&l).unwrap(), "label");
    assert_eq!(k.get_prop(&l, "text").unwrap(), json!("x^2"));
    k.set(&l, json!({"parent": p1, "data_pos": [0.5, 0.5]})).unwrap();
    assert_eq!(k.get_prop(&l, "parent").unwrap(), json!(p1));
    let lg = k.legend(&p1).unwrap();
    assert_eq!(k.legend(&p1).unwrap(), lg);
    assert_eq!(k.get_prop(&p1, "legend").unwrap(), json!(lg));
    let b = k.shared_axis_box(&[&p1, &p2]).unwrap();
    assert_eq!(k.get_prop(&p2, "shared_axis_box").unwrap(), json!(b));
    k.delete(&b, false).unwrap();
    assert_eq!(k.get_prop(&p2, "shared_axis_box").unwrap(), json!(null));
    k.data_range(DataRange::Reload, None).unwrap();
    k.data_range(DataRange::Back, Some(0.5)).unwrap();
    assert_eq!(kind(k.data_range(DataRange::ReadToEnd, Some(2.0))), ErrorKind::InvalidParams);
}
