//! A kept session outlives its client (StartOptions::keep), and
//! Client::connect_or_start.
//!
//! In a test binary of its own: it points $XDG_RUNTIME_DIR at a temporary
//! directory, which must not race with other tests.

use std::path::PathBuf;
use std::time::{Duration, Instant};

use kstrs::{json, Client, Error, StartOptions};

fn pid_alive(pid: u32) -> bool {
    // A zombie still has /proc/<pid>; it counts as gone.
    match std::fs::read_to_string(format!("/proc/{}/stat", pid)) {
        Ok(stat) => !stat.rsplit(") ").next().unwrap_or("").starts_with('Z'),
        Err(_) => false,
    }
}

#[test]
fn kept_sessions_and_connect_or_start() {
    let Some(kst) = std::env::var_os("KST_BINARY").map(PathBuf::from).filter(|p| p.exists()) else {
        eprintln!("KST_BINARY is not set: skipped");
        return;
    };
    let runtime = std::env::temp_dir().join(format!("kstrs-runtime-{}", std::process::id()));
    std::fs::create_dir_all(&runtime).unwrap();
    std::env::set_var("XDG_RUNTIME_DIR", &runtime);
    std::env::remove_var("KST_SESSION");

    let mut k = Client::start(StartOptions {
        kst: Some(kst.clone()),
        headless: true,
        keep: true,
        name: Some("kept".into()),
        ..Default::default()
    })
    .expect("kst starts");
    let info = k.session_info().unwrap();
    assert_eq!(info["private"], json!(false));
    let pid = info["pid"].as_u64().unwrap() as u32;
    k.create("scalar", json!({"value": 7, "name": "seven"})).unwrap();
    let dup = Client::start(StartOptions {
        kst: Some(kst.clone()),
        headless: true,
        name: Some("kept".into()),
        ..Default::default()
    });
    match dup {
        Err(Error::StartupFailed { message, .. }) => assert!(message.contains("already running"), "{}", message),
        Err(e) => panic!("unexpected error {}", e),
        Ok(_) => panic!("a second kst named \"kept\" started"),
    }
    assert_eq!(kstrs::sessions().len(), 1);
    drop(k);
    assert!(pid_alive(pid), "kst exited with its client");

    let mut k2 = Client::connect_named("kept").unwrap();
    assert_eq!(k2.list(None, Some("seven")).unwrap().len(), 1);
    // connect_file: the session that has this .kst file open.
    let kst_file = runtime.join("kept.kst");
    k2.save(Some(&kst_file)).unwrap();
    let mut k3 = Client::connect_file(&kst_file).expect("connect_file finds the session");
    assert_eq!(k3.session_info().unwrap()["pid"].as_u64(), Some(pid as u64));
    drop(k3);
    assert!(matches!(Client::connect_file(runtime.join("other.kst")), Err(Error::NotRunning(_))));
    k2.quit().unwrap();
    drop(k2);
    let gone = wait_gone(pid);

    // connect_or_start: nothing is running, so it starts "again"; the second call finds it.
    let options = || StartOptions { kst: Some(kst.clone()), headless: true, ..Default::default() };
    let started_pid = (|| {
        let mut a = Client::connect_or_start(Some("again"), options()).ok()?;
        let a_pid = a.session_info().ok()?["pid"].as_u64()? as u32;
        drop(a);
        let mut b = Client::connect_or_start(Some("again"), options()).ok()?;
        let b_pid = b.session_info().ok()?["pid"].as_u64()? as u32;
        let _ = b.quit();
        Some((a_pid, b_pid))
    })();
    let again_gone = started_pid.map(|(p, _)| wait_gone(p));

    let _ = std::fs::remove_dir_all(&runtime);
    assert!(gone, "kst did not quit");
    let (a_pid, b_pid) = started_pid.expect("connect_or_start starts and then finds kst");
    assert_eq!(a_pid, b_pid, "the second connect_or_start started another kst");
    assert_eq!(again_gone, Some(true), "the started kst did not quit");
}

fn wait_gone(pid: u32) -> bool {
    let deadline = Instant::now() + Duration::from_secs(10);
    while pid_alive(pid) && Instant::now() < deadline {
        std::thread::sleep(Duration::from_millis(50));
    }
    !pid_alive(pid)
}
