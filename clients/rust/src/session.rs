//! Finding and starting kst sessions (devel-docs/ipc_protocol.md, section 1).

use std::fs;
use std::os::unix::fs::DirBuilderExt;
use std::os::unix::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use serde_json::json;

use crate::{Client, Error, Result};

/// Where listed kst sessions put their sockets: `$XDG_RUNTIME_DIR/kst`, else
/// `/tmp/kst-<uid>`.
pub fn runtime_directory() -> PathBuf {
    match std::env::var_os("XDG_RUNTIME_DIR") {
        Some(dir) if !dir.is_empty() => PathBuf::from(dir).join("kst"),
        _ => PathBuf::from(format!("/tmp/kst-{}", uid())),
    }
}

fn uid() -> u32 {
    use std::os::unix::fs::MetadataExt;
    // /proc/self belongs to this process's user.
    fs::metadata("/proc/self").map(|m| m.uid()).unwrap_or(0)
}

/// A running kst session, as [`sessions`] finds it.
#[derive(Debug, Clone, PartialEq)]
pub struct SessionInfo {
    pub socket: PathBuf,
    pub name: String,
    pub pid: u32,
    pub file: Option<String>,
    pub start_time: String,
    pub last_focus_time: Option<String>,
    pub kst_version: String,
}

fn pid_alive(pid: u32) -> bool {
    Path::new(&format!("/proc/{}", pid)).exists() || !Path::new("/proc/self").exists()
}

fn probe(socket: &Path) -> Option<SessionInfo> {
    if let Some(pid) = socket
        .file_stem()
        .and_then(|s| s.to_str())
        .and_then(|s| s.parse::<u32>().ok())
    {
        if !pid_alive(pid) {
            return None; // stale; kst removes these when it next starts
        }
    }
    let mut client = Client::connect_path(socket).ok()?;
    let info = client
        .request_with_timeout("session.info", json!({}), Some(Duration::from_secs(5)))
        .ok()?;
    let s = |key: &str| info[key].as_str().map(String::from);
    Some(SessionInfo {
        socket: socket.to_path_buf(),
        name: s("name").unwrap_or_default(),
        pid: info["pid"].as_u64().unwrap_or(0) as u32,
        file: s("file"),
        start_time: s("start_time").unwrap_or_default(),
        last_focus_time: s("last_focus_time"),
        kst_version: s("kst_version").unwrap_or_default(),
    })
}

/// The listed kst sessions of this user (private sessions are not listed).
pub fn sessions() -> Vec<SessionInfo> {
    let mut sockets: Vec<PathBuf> = match fs::read_dir(runtime_directory()) {
        Ok(entries) => entries
            .filter_map(|e| e.ok().map(|e| e.path()))
            .filter(|p| p.extension().is_some_and(|x| x == "sock"))
            .collect(),
        Err(_) => return Vec::new(),
    };
    sockets.sort();
    sockets.iter().filter_map(|s| probe(s)).collect()
}

fn describe(found: &[SessionInfo]) -> String {
    found
        .iter()
        .map(|s| format!("{} (pid {})", s.name, s.pid))
        .collect::<Vec<_>>()
        .join(", ")
}

pub(crate) fn resolve(name: Option<&str>) -> Result<PathBuf> {
    if let Some(name) = name {
        if name.contains('/') {
            return Ok(PathBuf::from(name));
        }
        let matches: Vec<SessionInfo> = sessions().into_iter().filter(|s| s.name == name).collect();
        return match matches.len() {
            0 => Err(Error::NotRunning(format!("no kst session named {:?}", name))),
            1 => Ok(matches[0].socket.clone()),
            n => Err(Error::NotRunning(format!(
                "{} kst sessions are named {:?}: {}",
                n,
                name,
                describe(&matches)
            ))),
        };
    }
    if let Some(env) = std::env::var_os("KST_SESSION") {
        if !env.is_empty() {
            return Ok(PathBuf::from(env));
        }
    }
    let found = sessions();
    match found.len() {
        0 => Err(Error::NotRunning("no kst session is running".into())),
        1 => Ok(found[0].socket.clone()),
        _ => Err(Error::NotRunning(format!(
            "several kst sessions are running; name one: {}",
            describe(&found)
        ))),
    }
}

/// How [`Client::start`] runs kst.
#[derive(Debug, Clone)]
pub struct StartOptions {
    /// Without a window (`--headless`). Default false.
    pub headless: bool,
    /// The kst program. Default: `$KST_BINARY`, else `kst` on the PATH.
    pub kst: Option<PathBuf>,
    /// The session name (`--session-name`).
    pub name: Option<String>,
    /// More arguments for kst (e.g. a .kst file).
    pub args: Vec<String>,
    /// How long to wait for kst to accept a connection. Default 30 s.
    pub timeout: Duration,
    /// Let kst outlive the client. Default true: it is an ordinary listed
    /// session (found by [`crate::Client::connect`], by `name` if given) that
    /// stays until it is quit; starting one under the name of a session that
    /// is already running fails with [`Error::StartupFailed`]. With
    /// `keep: false` the session is private and kst exits when the client is
    /// dropped.
    pub keep: bool,
}

impl Default for StartOptions {
    fn default() -> Self {
        StartOptions {
            headless: false,
            kst: None,
            name: None,
            args: Vec::new(),
            timeout: Duration::from_secs(30),
            keep: true,
        }
    }
}

/// A kst started by [`Client::start`], and its private directory.
pub(crate) struct Started {
    child: Child,
    directory: PathBuf,
    /// kst outlives the client: `finish` leaves it running.
    keep: bool,
}

impl Started {
    fn output(&self) -> String {
        fs::read(self.directory.join("kst.log"))
            .map(|b| String::from_utf8_lossy(&b).into_owned())
            .unwrap_or_default()
    }

    /// Waits for kst to exit (it does when its owner disconnects), then cleans up.
    pub(crate) fn finish(mut self) {
        if self.keep && matches!(self.child.try_wait(), Ok(None)) {
            return;
        }
        let deadline = Instant::now() + Duration::from_secs(10);
        loop {
            match self.child.try_wait() {
                Ok(Some(_)) | Err(_) => break,
                Ok(None) if Instant::now() >= deadline => {
                    let _ = self.child.kill();
                    let _ = self.child.wait();
                    break;
                }
                Ok(None) => std::thread::sleep(Duration::from_millis(20)),
            }
        }
        let _ = fs::remove_dir_all(&self.directory);
    }
}

fn private_directory() -> Result<PathBuf> {
    // The counter keeps threads that start kst at the same moment apart.
    static COUNT: AtomicU64 = AtomicU64::new(0);
    let nanos = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
    let n = COUNT.fetch_add(1, Ordering::Relaxed);
    let dir = std::env::temp_dir().join(format!("kstrs-{}-{}-{}", std::process::id(), nanos, n));
    fs::DirBuilder::new()
        .mode(0o700)
        .create(&dir)
        .map_err(|e| Error::StartupFailed { message: format!("cannot create {}: {}", dir.display(), e), output: String::new() })?;
    Ok(dir)
}

fn kst_binary(kst: Option<PathBuf>) -> PathBuf {
    kst.or_else(|| std::env::var_os("KST_BINARY").filter(|v| !v.is_empty()).map(PathBuf::from))
        .unwrap_or_else(|| PathBuf::from("kst"))
}

pub(crate) fn start(options: StartOptions) -> Result<Client> {
    let binary = kst_binary(options.kst);
    if let (true, Some(name)) = (options.keep, &options.name) {
        if let Some(s) = sessions().into_iter().find(|s| &s.name == name) {
            return Err(Error::StartupFailed {
                message: format!(
                    "a kst session named {:?} is already running (pid {}); use \
                     Client::connect_or_start to reuse it, or choose another name",
                    name, s.pid
                ),
                output: String::new(),
            });
        }
    }
    let directory = private_directory()?;
    let mut socket = directory.join("kst.sock");
    let log = fs::File::create(directory.join("kst.log")).map_err(|e| Error::StartupFailed {
        message: format!("cannot create the log file: {}", e),
        output: String::new(),
    })?;
    let mut command = Command::new(&binary);
    if options.keep {
        // A process group of its own, so ^C in the caller's terminal does not stop it.
        command.process_group(0);
    } else {
        command.arg("--ipc-socket").arg(&socket).arg("--ipc-owned");
    }
    if options.headless {
        command.arg("--headless");
    }
    if let Some(name) = &options.name {
        command.arg("--session-name").arg(name);
    }
    command.args(&options.args);
    command.stdin(Stdio::null()).stdout(log.try_clone().map(Stdio::from).unwrap_or(Stdio::null()));
    command.stderr(Stdio::from(log));
    let child = match command.spawn() {
        Ok(c) => c,
        Err(e) => {
            let _ = fs::remove_dir_all(&directory);
            return Err(Error::StartupFailed {
                message: format!("cannot run {}: {}", binary.display(), e),
                output: String::new(),
            });
        }
    };
    if options.keep {
        socket = runtime_directory().join(format!("{}.sock", child.id()));
    }
    let mut started = Started { child, directory, keep: options.keep };
    let deadline = Instant::now() + options.timeout;
    loop {
        if let Ok(Some(status)) = started.child.try_wait() {
            let output = started.output();
            started.finish();
            return Err(Error::StartupFailed { message: format!("kst exited ({}) while starting", status), output });
        }
        if socket.exists() {
            match Client::connect_path(&socket) {
                Ok(mut client) => {
                    if options.keep {
                        // kst keeps writing to the (now unlinked) log until it exits.
                        let _ = fs::remove_dir_all(&started.directory);
                    }
                    client.started = Some(started);
                    return Ok(client);
                }
                Err(Error::NotRunning(_)) => {}
                Err(e) => {
                    let _ = started.child.kill();
                    started.keep = false;
                    started.finish();
                    return Err(e);
                }
            }
        }
        if Instant::now() >= deadline {
            let output = started.output();
            let _ = started.child.kill();
            started.keep = false;
            started.finish();
            return Err(Error::StartupFailed {
                message: format!("kst did not accept a connection within {:?}", options.timeout),
                output,
            });
        }
        std::thread::sleep(Duration::from_millis(50));
    }
}
