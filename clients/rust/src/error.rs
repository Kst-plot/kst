//! Errors (devel-docs/ipc_protocol.md, sections 3.2 and 7).

use std::fmt;

use serde_json::{Map, Value};

/// The protocol error codes, by `data.name`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
#[non_exhaustive]
pub enum ErrorKind {
    ParseError,
    InvalidRequest,
    UnknownMethod,
    InvalidParams,
    Internal,
    VersionMismatch,
    HelloRequired,
    NoSuchObject,
    NoSuchType,
    OperationFailed,
    DataSourceError,
    InUse,
    Blocked,
    Cancelled,
    DependencyFailed,
    /// A code this version of kstrs does not know.
    Other,
}

impl ErrorKind {
    pub fn from_name(name: &str) -> ErrorKind {
        match name {
            "parse_error" => ErrorKind::ParseError,
            "invalid_request" => ErrorKind::InvalidRequest,
            "unknown_method" => ErrorKind::UnknownMethod,
            "invalid_params" => ErrorKind::InvalidParams,
            "internal" => ErrorKind::Internal,
            "version_mismatch" => ErrorKind::VersionMismatch,
            "hello_required" => ErrorKind::HelloRequired,
            "no_such_object" => ErrorKind::NoSuchObject,
            "no_such_type" => ErrorKind::NoSuchType,
            "operation_failed" => ErrorKind::OperationFailed,
            "data_source_error" => ErrorKind::DataSourceError,
            "in_use" => ErrorKind::InUse,
            "blocked" => ErrorKind::Blocked,
            "cancelled" => ErrorKind::Cancelled,
            "dependency_failed" => ErrorKind::DependencyFailed,
            _ => ErrorKind::Other,
        }
    }
}

/// kst answered a request with an error.
#[derive(Debug, Clone, PartialEq)]
pub struct KstError {
    pub kind: ErrorKind,
    pub code: i64,
    pub message: String,
    /// The error's `data` object: `name`, and the parameter, handle, ... it is about.
    pub data: Map<String, Value>,
}

impl KstError {
    pub(crate) fn from_json(error: &Value) -> KstError {
        let data = error.get("data").and_then(Value::as_object).cloned().unwrap_or_default();
        let name = data.get("name").and_then(Value::as_str).unwrap_or("");
        KstError {
            kind: ErrorKind::from_name(name),
            code: error.get("code").and_then(Value::as_i64).unwrap_or(0),
            message: error.get("message").and_then(Value::as_str).unwrap_or("").to_string(),
            data,
        }
    }

    /// The parameter or property the error is about, if any.
    pub fn param(&self) -> Option<&str> {
        self.data.get("param").and_then(Value::as_str)
    }

    /// For [`ErrorKind::InUse`]: the handles of the objects using it.
    pub fn used_by(&self) -> Vec<String> {
        self.data
            .get("used_by")
            .and_then(Value::as_array)
            .map(|a| a.iter().filter_map(|v| v.as_str().map(String::from)).collect())
            .unwrap_or_default()
    }
}

impl fmt::Display for KstError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}", self.message)
    }
}

/// Why the connection ended.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CloseReason {
    /// kst said it was quitting (`session.closing`).
    Quit,
    /// The connection ended without notice.
    Crash,
}

/// Everything that can go wrong.
#[derive(Debug)]
#[non_exhaustive]
pub enum Error {
    /// kst answered with an error.
    Kst(KstError),
    /// No kst session to connect to.
    NotRunning(String),
    /// The connection ended. `outcome_unknown`: a request was in flight, and kst may
    /// or may not have carried it out.
    ConnectionClosed { reason: CloseReason, outcome_unknown: bool },
    /// A request with a timeout took longer; it was cancelled if it had not started.
    Timeout,
    /// kst stopped answering pings while a request was outstanding.
    KstUnresponsive,
    /// A kst started by [`crate::Client::start`] did not come up.
    StartupFailed { message: String, output: String },
    /// kst sent something that is not the protocol.
    Protocol(String),
    /// The kst program is too old to be scripted (`version` is what `kst --version`
    /// said). A kind of startup failure: [`Error::is_startup_failure`] is true.
    KstTooOld { version: String, binary: std::path::PathBuf },
    /// An argument the client could not send (e.g. values that do not fill a matrix).
    InvalidArgument(String),
}

impl Error {
    /// The protocol error kind, if kst answered with an error.
    pub fn kind(&self) -> Option<ErrorKind> {
        match self {
            Error::Kst(e) => Some(e.kind),
            _ => None,
        }
    }

    /// A kst started by [`crate::Client::start`] did not come up (including
    /// [`Error::KstTooOld`]).
    pub fn is_startup_failure(&self) -> bool {
        matches!(self, Error::StartupFailed { .. } | Error::KstTooOld { .. })
    }
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Kst(e) => write!(f, "kst: {}", e),
            Error::NotRunning(m) => write!(f, "{}", m),
            Error::ConnectionClosed { reason: CloseReason::Quit, .. } => write!(f, "kst quit"),
            Error::ConnectionClosed { reason: CloseReason::Crash, .. } => {
                write!(f, "the connection to kst was lost")
            }
            Error::Timeout => write!(f, "kst did not answer in time"),
            Error::KstUnresponsive => write!(f, "kst stopped answering pings"),
            Error::StartupFailed { message, output } => {
                write!(f, "{}", message)?;
                if !output.trim().is_empty() {
                    write!(f, "\n{}", output.trim())?;
                }
                Ok(())
            }
            Error::Protocol(m) => write!(f, "protocol error: {}", m),
            Error::KstTooOld { version, binary } => write!(
                f,
                "kst {} at {} has no scripting interface; kstrs needs kst {} or newer",
                version,
                binary.display(),
                crate::session::FIRST_RELEASE
            ),
            Error::InvalidArgument(m) => write!(f, "{}", m),
        }
    }
}

impl std::error::Error for Error {}

impl From<KstError> for Error {
    fn from(e: KstError) -> Error {
        Error::Kst(e)
    }
}

pub type Result<T> = std::result::Result<T, Error>;
