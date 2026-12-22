"""Finding and starting kst sessions (devel-docs/ipc_protocol.md, section 1)."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import tempfile
import time
from dataclasses import dataclass
from typing import List, Optional

from . import errors
from ._transport import Connection

STARTUP_TIMEOUT = 30.0

# kst 3.2.90 (development towards 3.3.0) is the first with this scripting interface.
FIRST_SCRIPTABLE = (3, 2, 90)
FIRST_RELEASE = "3.3.0"
# start() asks an old-looking kst for its version once no socket has appeared for this long.
VERSION_CHECK_AFTER = 2.0
OLD_KST_NOTE = f"(windows of kst older than {FIRST_RELEASE} cannot be scripted)"


def kst_version(binary: str, timeout: float = 10.0) -> Optional[str]:
    """What ``<binary> --version`` says (e.g. ``"3.2.1"``), or None if it says nothing useful.

    Every kst of the last 10+ years prints ``Kst <version>``.
    """
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
    try:
        out = subprocess.run([binary, "--version"], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, env=env, timeout=timeout).stdout
    except (OSError, subprocess.SubprocessError):
        return None
    m = re.search(rb"\bkst\s+v?(\d+(?:\.\d+){1,3})", out, re.IGNORECASE)
    return m.group(1).decode() if m else None


def _version_tuple(version: str) -> tuple:
    return tuple(int(p) for p in version.split("."))[:3]


def too_old(binary: str, stderr: str = "") -> Optional[errors.KstTooOld]:
    """A KstTooOld error if ``binary`` is a kst without the scripting interface, else None."""
    version = kst_version(binary)
    if version is None or _version_tuple(version) >= FIRST_SCRIPTABLE:
        return None
    return errors.KstTooOld(f"kst {version} at {binary} has no scripting interface; "
                            f"pykst needs kst {FIRST_RELEASE} or newer", stderr, version=version, binary=binary)


def runtime_directory() -> str:
    """Where listed kst sessions put their sockets."""
    xdg = os.environ.get("XDG_RUNTIME_DIR")
    if xdg:
        return os.path.join(xdg, "kst")
    return f"/tmp/kst-{os.getuid()}"


@dataclass(frozen=True)
class SessionInfo:
    """A running kst session, as :func:`sessions` finds it."""

    socket: str
    name: str
    pid: int
    file: Optional[str]
    start_time: str
    last_focus_time: Optional[str]
    kst_version: str
    cwd: str = ""

    def __str__(self) -> str:
        where = f", {self.file}" if self.file else ""
        return f"{self.name} (pid {self.pid}{where})"


def _pid_alive(pid: int) -> bool:
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True


def _probe(path: str) -> Optional[SessionInfo]:
    base = os.path.basename(path)
    if base.endswith(".sock") and base[:-5].isdigit() and not _pid_alive(int(base[:-5])):
        return None   # stale: kst removes these when it next starts
    try:
        conn = Connection(path, client_name="pykst discovery")
    except (errors.PykstError, OSError):
        return None
    try:
        info = conn.request("session.info", timeout=5)
    except errors.PykstError:
        return None
    finally:
        conn.close()
    return SessionInfo(socket=path, name=info.get("name", ""), pid=int(info.get("pid", 0)),
                       file=info.get("file"), start_time=info.get("start_time", ""),
                       last_focus_time=info.get("last_focus_time"),
                       kst_version=info.get("kst_version", ""), cwd=info.get("cwd", ""))


def sessions() -> List[SessionInfo]:
    """The listed kst sessions of this user (private sessions are not listed)."""
    directory = runtime_directory()
    try:
        names = sorted(os.listdir(directory))
    except OSError:
        return []
    found = []
    for name in names:
        if name.endswith(".sock"):
            info = _probe(os.path.join(directory, name))
            if info is not None:
                found.append(info)
    return found


def _same_file(a: str, b: str) -> bool:
    try:
        return os.path.samefile(a, b)
    except OSError:
        return os.path.realpath(a) == os.path.realpath(b)


def resolve(name: Optional[str] = None, *, path: Optional[str] = None,
            most_recent: bool = False, file: Optional[str] = None) -> str:
    """The socket to connect to, by the rules of ipc_plan.md ("Session discovery").

    Raises :class:`errors.NotRunning` if there is no (single) session.
    """
    if path:
        return path
    if file is not None:
        # Protocol section 10.7: the session that has this .kst file open.
        wanted = os.path.abspath(os.fspath(file))
        matches = [s for s in sessions()
                   if s.file and _same_file(os.path.join(s.cwd or "/", s.file), wanted)]
        if not matches:
            raise errors.NotRunning(f"no kst session has {wanted} open {OLD_KST_NOTE}")
        if len(matches) > 1 and not most_recent:
            raise errors.NotRunning(f"{len(matches)} kst sessions have {wanted} open; pass most_recent=True: "
                                    + ", ".join(str(s) for s in matches))
        return _most_recent(matches).socket
    if name and os.sep in name:
        return name
    if name:
        matches = [s for s in sessions() if s.name == name]
        if not matches:
            raise errors.NotRunning(f"no kst session named {name!r} {OLD_KST_NOTE}")
        if len(matches) > 1 and not most_recent:
            raise errors.NotRunning(f"{len(matches)} kst sessions are named {name!r}: "
                                    + ", ".join(str(s) for s in matches))
        return _most_recent(matches).socket
    env = os.environ.get("KST_SESSION")
    if env:
        return env
    found = sessions()
    if not found:
        raise errors.NotRunning(f"no kst session is running {OLD_KST_NOTE}")
    if len(found) > 1 and not most_recent:
        raise errors.NotRunning("several kst sessions are running; name one, or pass most_recent=True: "
                                + ", ".join(str(s) for s in found))
    return _most_recent(found).socket


def _most_recent(found: List[SessionInfo]) -> SessionInfo:
    return max(found, key=lambda s: (s.last_focus_time or "", s.start_time))


def kst_binary(kst: Optional[str] = None) -> str:
    candidate = kst or os.environ.get("KST_BINARY") or "kst"
    resolved = shutil.which(candidate) if os.sep not in candidate else candidate
    if not resolved or not os.access(resolved, os.X_OK):
        raise errors.StartupFailed(f"cannot find the kst program ({candidate}); "
                                   "pass kst=... or set KST_BINARY")
    return resolved


class StartedProcess:
    """A kst process started by :func:`pykst.start`, and its private socket directory."""

    def __init__(self, process: subprocess.Popen, directory: str, socket: str, keep: bool = False):
        self.process = process
        self.directory = directory
        self.socket = socket
        self.keep = keep   # kst outlives the client: finish() leaves it running

    def stderr_text(self) -> str:
        try:
            with open(os.path.join(self.directory, "kst.log"), errors="replace") as f:
                return f.read()
        except OSError:
            return ""

    def finish(self, timeout: float = 10.0) -> None:
        """Waits for kst to exit (it does when its owner disconnects), then cleans up."""
        if self.keep and self.process.poll() is None:
            return
        try:
            self.process.wait(timeout)
        except subprocess.TimeoutExpired:
            self.process.terminate()
            try:
                self.process.wait(5)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
        shutil.rmtree(self.directory, ignore_errors=True)


def start_process(*, headless: bool = False, kst: Optional[str] = None, name: Optional[str] = None,
                  args: tuple = (), timeout: float = STARTUP_TIMEOUT, keep: bool = True,
                  client_name: str = "pykst", client_version: str = ""):
    """Starts a kst and connects to it: (Connection, StartedProcess).

    Without ``keep`` the session is private (its socket is in a directory of
    its own) and owned by the connection (``--ipc-owned``). With ``keep`` it is
    an ordinary listed session that outlives the script.
    """
    binary = kst_binary(kst)
    if keep and name:
        running = [s for s in sessions() if s.name == name]
        if running:
            raise errors.StartupFailed(
                f"a kst session named {name!r} is already running ({running[0]}); "
                f"use connect({name!r}, start=True) to reuse it, or choose another name")
    directory = tempfile.mkdtemp(prefix="pykst-")   # mode 0700
    command = [binary]
    if not keep:
        path = os.path.join(directory, "kst.sock")
        command += ["--ipc-socket", path, "--ipc-owned"]
    if headless:
        command.append("--headless")
    if name:
        command += ["--session-name", name]
    command += list(args)
    log = open(os.path.join(directory, "kst.log"), "wb")
    try:
        # A kept kst gets a session of its own, so ^C in the script's terminal does not stop it.
        process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                   start_new_session=keep)
    except OSError as e:
        log.close()
        shutil.rmtree(directory, ignore_errors=True)
        raise errors.StartupFailed(f"cannot run {binary}: {e}") from None
    log.close()
    if keep:
        path = os.path.join(runtime_directory(), f"{process.pid}.sock")
    started = StartedProcess(process, directory, path, keep)
    began = time.monotonic()
    deadline = began + timeout
    version_checked = False
    while True:
        if process.poll() is not None:
            text = started.stderr_text()
            started.finish()
            old = too_old(binary, text)
            if old is not None:
                raise old
            raise errors.StartupFailed(f"kst exited with status {process.returncode} while starting", text)
        if not version_checked and time.monotonic() - began > VERSION_CHECK_AFTER and not os.path.exists(path):
            # No socket yet: a kst too old to have one would never make it.
            version_checked = True
            old = too_old(binary)
            if old is not None:
                process.kill()
                started.keep = False
                old.stderr = started.stderr_text()
                started.finish()
                raise old
        if os.path.exists(path):
            try:
                connection = Connection(path, client_name, client_version)
            except errors.NotRunning:
                pass
            else:
                if keep:
                    # kst keeps writing to the (now unlinked) log until it exits.
                    shutil.rmtree(directory, ignore_errors=True)
                return connection, started
        if time.monotonic() > deadline:
            text = started.stderr_text()
            process.kill()
            started.keep = False
            started.finish()
            old = None if version_checked else too_old(binary, text)
            if old is not None:
                raise old
            raise errors.StartupFailed(f"kst did not accept a connection within {timeout:.0f} s", text)
        time.sleep(0.05)
