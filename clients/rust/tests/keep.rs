//! A kept session outlives its client (StartOptions::keep).
//!
//! In a test binary of its own: it points $XDG_RUNTIME_DIR at a temporary
//! directory, which must not race with other tests.

use std::path::PathBuf;
use std::time::{Duration, Instant};

use kstrs::{json, Client, StartOptions};

fn pid_alive(pid: u32) -> bool {
    // A zombie still has /proc/<pid>; it counts as gone.
    match std::fs::read_to_string(format!("/proc/{}/stat", pid)) {
        Ok(stat) => !stat.rsplit(") ").next().unwrap_or("").starts_with('Z'),
        Err(_) => false,
    }
}

#[test]
fn kept_session_outlives_its_client() {
    let Some(kst) = std::env::var_os("KST_BINARY").map(PathBuf::from).filter(|p| p.exists()) else {
        eprintln!("KST_BINARY is not set: skipped");
        return;
    };
    let runtime = std::env::temp_dir().join(format!("kstrs-runtime-{}", std::process::id()));
    std::fs::create_dir_all(&runtime).unwrap();
    std::env::set_var("XDG_RUNTIME_DIR", &runtime);
    std::env::remove_var("KST_SESSION");

    let mut k = Client::start(StartOptions {
        kst: Some(kst),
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
    drop(k);
    assert!(pid_alive(pid), "kst exited with its client");

    let mut k2 = Client::connect_named("kept").unwrap();
    assert_eq!(k2.list(None, Some("seven")).unwrap().len(), 1);
    k2.quit().unwrap();
    drop(k2);
    let deadline = Instant::now() + Duration::from_secs(10);
    while pid_alive(pid) && Instant::now() < deadline {
        std::thread::sleep(Duration::from_millis(50));
    }
    let alive = pid_alive(pid);
    let _ = std::fs::remove_dir_all(&runtime);
    assert!(!alive, "kst did not quit");
}
