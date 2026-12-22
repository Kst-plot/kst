"""Reconnecting a client to kst after kst quit, crashed or restarted (ipc_protocol.md, 13.8.3).

A client remembers how it found kst (:func:`pykst.connect`'s rule, or
:func:`pykst.start`'s arguments). :meth:`Client.reconnect` finds the session
again by that rule (or starts kst again), and restores what the client had
set up in kst: its name, what it watches, and its actions. Objects keep their
handles; whether they still exist depends on what kst opened. Streams are not
reopened: their producers call :meth:`pykst.Stream.reopen` when ready.
"""

from __future__ import annotations

import os
import threading
import time
from typing import TYPE_CHECKING, Any, Dict, Optional

from . import errors

if TYPE_CHECKING:   # pragma: no cover
    from .client import Client

#: How long :func:`pykst.connect`'s ``auto_reconnect`` waits for kst.
AUTO_RECONNECT_TIMEOUT = 10.0


def _find_socket(client: "Client", how: Dict[str, Any]) -> str:
    """The socket of the session the client's rule names now (raises NotRunning)."""
    from ._session import resolve
    if how["kind"] == "connect":
        return resolve(how.get("name"), path=how.get("path"), most_recent=how.get("most_recent", False),
                       file=how.get("file"))
    # Started by pykst: a kept session can be found by name; else only its old socket.
    if how.get("keep") and how.get("name"):
        return resolve(how["name"], most_recent=True)
    path = client._conn.path
    if not os.path.exists(path):
        raise errors.NotRunning(f"no kst session at {path}")
    return path


def reconnect(client: "Client", timeout: float = 30.0, restart: bool = False) -> None:
    from . import __version__
    from ._session import start_process
    from ._transport import Connection

    how = client._how or {"kind": "connect", "path": client._conn.path}
    with client._reconnect_lock:
        old = client._conn
        if not old.closed:
            client._closing = True
            try:
                old.close()
            finally:
                client._closing = False
        client_name = how.get("client_name") or "pykst"
        process = client._process
        if restart and (how["kind"] != "start" or process is None):
            raise errors.PykstError("reconnect(restart=True) restarts only a kst that pykst.start() started")
        conn = None
        deadline = time.monotonic() + timeout
        last: Optional[BaseException] = None
        while conn is None:
            if restart and process.process.poll() is not None:
                # It has exited (it may still have been exiting when the connection closed).
                process.keep = False
                process.finish(timeout=1.0)
                conn, client._process = start_process(
                    headless=how["headless"], kst=how["kst"], name=how["name"], args=tuple(how["args"]),
                    timeout=max(deadline - time.monotonic(), 1.0), keep=how["keep"], client_name=client_name,
                    client_version=__version__)
                break
            try:
                conn = Connection(_find_socket(client, how), client_name, __version__)
            except errors.NotRunning as e:
                last = e
                if time.monotonic() >= deadline:
                    raise errors.NotRunning(f"kst did not come back within {timeout:.0f} s: {last}") from None
                time.sleep(0.2)
        client._conn = conn
        client._forget_handles()
        client._describe = None
        live = client._live
        if live is not None:
            live.attach()
        _restore_actions(client)
    if live is not None:
        live.run_handlers("reconnect")


def _restore_actions(client: "Client") -> None:
    from ._interaction import _encode_icon
    for action in list(client._actions.values()):
        params: Dict[str, Any] = {"id": action.id, "text": action.text, "where": action.where}
        if action.tooltip:
            params["tooltip"] = action.tooltip
        if action.checkable:
            params["checkable"] = True
            params["checked"] = bool(action.checked)
        if not action.enabled:
            params["enabled"] = False
        if action.icon is not None:
            params["icon"] = _encode_icon(action.icon)
        client._conn.request("action.add", params)


def ensure_connected(client: "Client") -> None:
    """``auto_reconnect``: before a call, if the connection is known to be gone, reconnect once."""
    if client._auto_reconnect and client._conn.closed and not client._closing \
            and threading.current_thread().name != "pykst reader":
        reconnect(client, timeout=AUTO_RECONNECT_TIMEOUT)
