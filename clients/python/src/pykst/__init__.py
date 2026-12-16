"""pykst: script kst from Python.

    import pykst as kst

    k = kst.connect()                 # the running kst session (see connect())
    ds = k.data_source(file="data.dat")
    x = k.data_vector(data_source=ds, field="Column 1")
    y = k.data_vector(data_source=ds, field="Column 2")
    c = k.curve(x=x, y=y, color="red")
    p = k.plot(title="y vs x")
    p.add(object=c)

Objects are named by handles (kst's short names, e.g. ``V3``); ``k["V3"]``
looks one up. Properties are read from and written to kst on access.
The protocol is described in kst's devel-docs/ipc_protocol.md.
"""

from __future__ import annotations

import os
from typing import Optional, Sequence

__version__ = "3.0.0.dev0"

from . import errors
from ._generated import *  # noqa: F401,F403
from ._generated import Client
from ._generated import __all__ as _generated_all
from ._session import SessionInfo, runtime_directory
from ._session import sessions as _sessions
from ._session import resolve as _resolve
from ._session import start_process as _start_process
from ._transport import PROTOCOL_VERSIONS, Connection
from .client import UNSET, Batch, KstObject, Tab
from ._live import Event, FrameReader, Watcher
from ._interaction import Action, ActionEvent, ClickEvent, ImageHit, RangeEvent
from ._stream import Stream, field, matrix_field
from ._live import data_vector_reader as _data_vector_reader
from . import conditions
from ._generated import DataVector as _DataVector
from ._generated import ViewItem as _ViewItem
from ._display import Snapshot
from ._display import view_item_png as _view_item_png
from ._display import snapshot as _snapshot

_DataVector.reader = _data_vector_reader
_ViewItem._repr_png_ = _view_item_png

#: The size, in pixels, of the pictures of plots and tabs a notebook shows
#: (``_repr_png_``, :meth:`Client.snapshot`).
display_size = (640, 480)


def _client_snapshot(self: Client, tab: Optional[int] = None, size: Optional[Sequence[float]] = None) -> Snapshot:
    """A picture of a tab (default: the current one), drawn by kst, as a :class:`Snapshot`:
    ``.png`` (bytes), ``.save(path)``, and shown inline in a notebook. ``size`` in pixels
    (default :data:`pykst.display_size`)."""
    return _snapshot(self, tab, size)


Client.snapshot = _client_snapshot
from .errors import (Blocked, Cancelled, ConnectionClosed, DataSourceError, DependencyFailed, InUse,  # noqa: F401
                     InvalidParams, KstError, KstTooOld, KstUnresponsive, NoSuchObject, NoSuchType, NotRunning,
                     OperationFailed, PykstError, StartupFailed, Timeout, UnknownMethod, VersionMismatch)


def sessions() -> list:
    """The running (listed) kst sessions of this user."""
    return _sessions()


def _program_name() -> str:
    """What kst calls this client by default: the script's name (``alert.py``), the module run
    with ``python -m``, else ``"pykst"`` (interactive Python, ``python -c``, Jupyter)."""
    import sys
    main = sys.modules.get("__main__")
    spec = getattr(main, "__spec__", None)
    name = getattr(spec, "name", None)
    if name and name != "__main__":   # python -m pkg (pkg.__main__) or python -m module
        if name.endswith(".__main__"):
            name = name[: -len(".__main__")]
        return "pykst" if name.split(".")[0] in ("ipykernel_launcher", "ipykernel") else name
    argv0 = sys.argv[0] if sys.argv else ""
    if not argv0 or argv0 in ("-c", "-"):
        return "pykst"
    base = os.path.basename(argv0)
    if base.startswith("ipykernel_launcher") or not base:
        return "pykst"
    return base


def connect(name: Optional[str] = None, *, path: Optional[str] = None, file=None, most_recent: bool = False,
            start: bool = False, client_name: Optional[str] = None, auto_reconnect: bool = False,
            **start_args) -> Client:
    """Connects to a running kst session.

    Which one:

    1. ``name`` (a session name, or a socket path) or ``path``; or ``file``, the session
       that has this .kst file open (relative to the script's working directory);
    2. else ``$KST_SESSION`` (set by kst for programs it starts);
    3. else the only session running; with several, an error lists them,
       unless ``most_recent=True`` picks the one used last.

    With no session to connect to, raises :class:`NotRunning`, or, with
    ``start=True``, starts one as :func:`start` does (``start_args`` are passed on).
    Windows of kst older than 3.3.0 have no scripting interface and are never found.

    ``client_name`` is what kst calls this script (in its toolbar's tooltips, its log and
    ``ping``); by default the script's file name.

    ``auto_reconnect=True``: a call made when the connection is known to be gone (kst quit or
    was restarted) first tries :meth:`Client.reconnect` once. A call that was in flight when
    the connection broke is not sent again (it may have been carried out): it raises
    :class:`ConnectionClosed`, and the next call reconnects.
    """
    if client_name is None:
        client_name = _program_name()
    if file is not None:
        file = os.path.abspath(os.fspath(file))
    try:
        socket = _resolve(name, path=path, most_recent=most_recent, file=file)
        client = Client(Connection(socket, client_name, __version__))
    except NotRunning:
        if not start:
            raise
        client = globals()["start"](name=name if name and "/" not in name else None,
                                    client_name=client_name, **start_args)
    else:
        client._how = {"kind": "connect", "name": name, "path": path, "file": file,
                       "most_recent": most_recent, "client_name": client_name}
    client._auto_reconnect = bool(auto_reconnect)
    return client


def start(*, headless: bool = False, kst: Optional[str] = None, name: Optional[str] = None,
          args: Sequence[str] = (), timeout: float = 30.0, keep: bool = True,
          client_name: Optional[str] = None, run_session_scripts: bool = False) -> Client:
    """Starts a kst and connects to it.

    By default kst opens a window and outlives the script (``keep=True``): it
    is an ordinary listed session that :func:`connect` finds (by ``name``, if
    given), and it stays until it is quit (its window, or ``Client.quit``).
    Starting a kept session under the name of one that is already running
    raises :class:`StartupFailed`; ``connect(name, start=True)`` reuses it.

    With ``keep=False`` the session is private (other scripts cannot find it)
    and owned by the returned client: kst exits when the client closes or the
    script ends. ``headless=True`` runs kst without a window; batch jobs use
    ``start(headless=True, keep=False)``. ``kst`` is the program to run
    (default ``$KST_BINARY``, else ``kst`` on the PATH); ``args`` are passed
    on to it (e.g. a .kst file).

    ``run_session_scripts=True`` runs the scripts of the sessions kst opens without asking
    (kst's ``--run-session-scripts``, the same as answering *Run Once*; nothing is
    remembered). Without it, a headless kst runs none.

    If kst does not come up, raises :class:`StartupFailed`; if it is a kst too old to be
    scripted (before 3.3.0, as ``kst --version`` tells), :class:`KstTooOld`, a kind of it.
    """
    if client_name is None:
        client_name = _program_name()
    if run_session_scripts:
        args = ("--run-session-scripts",) + tuple(args)
    connection, process = _start_process(headless=headless, kst=kst, name=name, args=tuple(args),
                                         timeout=timeout, keep=keep, client_name=client_name,
                                         client_version=__version__)
    client = Client(connection, process)
    client._how = {"kind": "start", "headless": headless, "kst": kst, "name": name, "args": tuple(args),
                   "timeout": timeout, "keep": keep, "client_name": client_name}
    return client


__all__ = list(_generated_all) + [
    "connect", "start", "sessions", "runtime_directory", "SessionInfo", "Client", "KstObject",
    "Batch", "Tab", "UNSET", "errors", "Watcher", "Event", "FrameReader", "Action", "ActionEvent", "ClickEvent", "ImageHit", "RangeEvent", "conditions", "PROTOCOL_VERSIONS", "PykstError", "KstError", "NotRunning",
    "ConnectionClosed", "Timeout", "KstUnresponsive", "StartupFailed", "KstTooOld",
    "Stream", "field", "matrix_field", "Snapshot", "display_size",
]
