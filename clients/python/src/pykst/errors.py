"""Exceptions raised by pykst.

Two families (devel-docs/ipc_protocol.md, section 7):

* :class:`KstError` and its subclasses: kst answered a request with an error.
  There is one subclass per protocol error code, chosen by ``data.name``.
* Connection problems: :class:`NotRunning`, :class:`ConnectionClosed`,
  :class:`Timeout`, :class:`KstUnresponsive`, :class:`StartupFailed`.

Both derive from :class:`PykstError`.
"""

from __future__ import annotations

from typing import Any, Dict, Optional


class PykstError(Exception):
    """Base of every pykst exception."""


# ---------------------------------------------------------------------------
# Protocol errors


class KstError(PykstError):
    """kst answered a request with an error.

    ``code`` is the protocol error code, ``name`` its name (e.g.
    ``"no_such_object"``) and ``data`` the error's data object (which names
    the parameter, handle, ... it is about).
    """

    name = "error"

    def __init__(self, message: str, code: int = 0, data: Optional[Dict[str, Any]] = None,
                 method: Optional[str] = None):
        super().__init__(message)
        self.message = message
        self.code = code
        self.data = dict(data or {})
        self.method = method or self.data.get("method")

    @property
    def param(self) -> Optional[str]:
        """The parameter or property the error is about, if any."""
        return self.data.get("param")


class ParseError(KstError):
    name = "parse_error"


class InvalidRequest(KstError):
    name = "invalid_request"


class UnknownMethod(KstError):
    name = "unknown_method"


class InvalidParams(KstError):
    name = "invalid_params"


class InternalError(KstError):
    name = "internal"


class VersionMismatch(KstError):
    """No protocol version is spoken by both this client and kst."""

    name = "version_mismatch"


class HelloRequired(KstError):
    name = "hello_required"


class NoSuchObject(KstError):
    name = "no_such_object"


class NoSuchType(KstError):
    name = "no_such_type"


class OperationFailed(KstError):
    name = "operation_failed"


class DataSourceError(KstError):
    name = "data_source_error"


class InUse(KstError):
    """The object is used by others; ``used_by`` lists their handles."""

    name = "in_use"

    @property
    def used_by(self):
        return list(self.data.get("used_by", []))


class Blocked(KstError):
    """kst could not run the request now (a modal dialog is open)."""

    name = "blocked"


class Cancelled(KstError):
    name = "cancelled"


class DependencyFailed(KstError):
    """A ``$ref`` in a batch referred to a request that failed."""

    name = "dependency_failed"


_BY_NAME = {cls.name: cls for cls in (
    ParseError, InvalidRequest, UnknownMethod, InvalidParams, InternalError, VersionMismatch,
    HelloRequired, NoSuchObject, NoSuchType, OperationFailed, DataSourceError, InUse, Blocked,
    Cancelled, DependencyFailed)}


def error_from_response(error: Dict[str, Any]) -> KstError:
    """The exception for the ``error`` member of a response."""
    data = error.get("data") or {}
    cls = _BY_NAME.get(data.get("name"), KstError)
    return cls(str(error.get("message", "")), int(error.get("code", 0)), data)


# ---------------------------------------------------------------------------
# Connection errors


class NotRunning(PykstError):
    """No kst session to connect to (no socket, or the connection was refused)."""


class ConnectionClosed(PykstError):
    """The connection to kst ended.

    ``reason`` is ``"quit"`` if kst said it was quitting (``session.closing``),
    else ``"crash"``. ``outcome_unknown`` is true if a request was in flight:
    kst may or may not have carried it out.
    """

    def __init__(self, message: str, reason: str = "crash", outcome_unknown: bool = False):
        super().__init__(message)
        self.reason = reason
        self.outcome_unknown = outcome_unknown


class Timeout(PykstError):
    """A request given ``timeout=`` took longer. It was cancelled if it had not started."""


class KstUnresponsive(PykstError):
    """kst stopped answering pings while a request was outstanding."""


class StartupFailed(PykstError):
    """A kst started by :func:`pykst.start` did not come up."""

    def __init__(self, message: str, stderr: str = ""):
        super().__init__(message + (f"\n{stderr.strip()}" if stderr.strip() else ""))
        self.stderr = stderr


class KstTooOld(StartupFailed):
    """The kst program is too old to be scripted (it has no scripting interface, or speaks
    another protocol). ``version`` is what ``kst --version`` said, ``binary`` the program."""

    def __init__(self, message: str, stderr: str = "", version: str = "", binary: str = ""):
        PykstError.__init__(self, message)   # an old kst's output only distracts
        self.stderr = stderr
        self.version = version
        self.binary = binary
