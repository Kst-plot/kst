"""The hand-written core: :class:`Client`, :class:`KstObject`, batches, value conversion.

The typed classes (``DataVector``, ``Plot``, ...) and the ``Client`` factory
methods (``k.data_vector(...)``) are generated from kst's ``describe`` into
``_generated.py``; they are thin layers over :meth:`KstObject.get`,
:meth:`KstObject.set`, :meth:`KstObject.call` and :meth:`Client.create`.
"""

from __future__ import annotations

import os
import re
import threading
from collections import namedtuple
from typing import Any, Callable, Dict, List, Optional, Sequence, Type, Union

import numpy as np

from . import errors
from ._transport import Connection, decode_float, encode_float

# A name with a URL scheme (ssdb://host:port): a data source that is not a file.
_URL = re.compile(r"^[A-Za-z][A-Za-z0-9+.-]*://")

if False:   # typing only
    from ._interaction import Action  # noqa: F401
    from ._live import Watcher  # noqa: F401
    from ._stream import Stream  # noqa: F401

#: Default for optional keyword arguments of generated methods: "not given".
UNSET: Any = type("Unset", (), {"__repr__": lambda self: "UNSET", "__bool__": lambda self: False})()

Tab = namedtuple("Tab", "index name")


def _version() -> str:
    from . import __version__
    return __version__


class KstObject:
    """An object in a kst session, named by its handle (its short name, e.g. ``"V3"``).

    Properties are read from and written to kst on each access; nothing is
    cached here. Subclasses for each kst type are generated from ``describe``.
    """

    _type: str = "object"
    _schema: Dict[str, Any] = {}   # property name -> type descriptor (filled in by _generated)

    def __init__(self, client: "Client", handle: Optional[str], ref: Any = None):
        self._client = client
        self._handle = handle
        self._ref = ref   # id of the batch request that creates it, until the batch is sent

    @property
    def handle(self) -> str:
        """The object's handle (short name), e.g. ``"V3"``."""
        if self._handle is None:
            raise errors.PykstError("this object is created by a batch that has not been sent yet")
        return self._handle

    @property
    def client(self) -> "Client":
        return self._client

    def __repr__(self) -> str:
        return f"<{type(self).__name__} {self._handle or '(pending)'}>"

    def __eq__(self, other: Any) -> bool:
        return (isinstance(other, KstObject) and other._client is self._client
                and self._handle is not None and other._handle == self._handle)

    def __hash__(self) -> int:
        return hash((id(self._client), self._handle))

    # generic access ------------------------------------------------------

    def get(self, *names: str) -> Dict[str, Any]:
        """Reads properties (all readable ones if none are named) in one request."""
        params: Dict[str, Any] = {"handle": self.handle}
        if names:
            params["props"] = list(names)
        result = self._client._read("object.get", params)
        return {k: self._client._decode(self._descriptor(k), v, k) for k, v in result["props"].items()}

    def set(self, **props: Any) -> None:
        """Sets properties in one request. All are checked before any is changed."""
        self._client._write("object.set", {"handle": self._ref_or_handle(),
                                           "props": self._client._encode_props(type(self), props)})

    def call(self, method: str, **args: Any) -> Any:
        """Calls one of the object's methods (see ``describe``)."""
        return self._call_method(method, args)

    def _call_method(self, method: str, args: Dict[str, Any]) -> Any:
        result = self._client._write("object.call", {"handle": self._ref_or_handle(), "method": method,
                                                     "args": self._client._encode_props(None, args)})
        if isinstance(result, dict) and "value" in result:
            return self._client._decode(None, result["value"], method)
        return None

    def delete(self, cascade: bool = False) -> List[str]:
        """Deletes the object; with ``cascade``, also everything that uses it.
        Returns the handles deleted."""
        result = self._client._write("object.delete", {"handle": self.handle, "cascade": cascade})
        deleted = list(result["deleted"]) if isinstance(result, dict) else []
        for h in deleted:
            self._client._types.pop(h, None)
        return deleted

    # used by the generated properties -------------------------------------

    def _get(self, name: str) -> Any:
        return self.get(name)[name]

    def _set(self, name: str, value: Any) -> None:
        self.set(**{name: value})

    @classmethod
    def _descriptor(cls, name: str) -> Optional[dict]:
        for klass in cls.__mro__:
            schema = klass.__dict__.get("_schema")
            if schema and name in schema:
                return schema[name]
        return None

    def _ref_or_handle(self) -> Any:
        return {"$ref": self._ref} if self._handle is None else self._handle


class _Pending:
    """The result of a request made inside a batch; filled in when the batch is sent."""

    def __init__(self, rid: int):
        self.id = rid
        self.done = False
        self.result: Any = None
        self.error: Optional[errors.KstError] = None


class Batch:
    """Collects write requests and sends them as one batch (see :meth:`Client.batch`)."""

    def __init__(self, client: "Client"):
        self._client = client
        self.messages: List[dict] = []
        self.pending: List[_Pending] = []
        self.created: Dict[int, KstObject] = {}
        self.errors: List[errors.KstError] = []

    def add(self, method: str, params: dict) -> _Pending:
        rid = self._client._conn.new_id()
        self.messages.append({"jsonrpc": "2.0", "id": rid, "method": method, "params": params})
        p = _Pending(rid)
        self.pending.append(p)
        return p

    def send(self) -> None:
        if not self.messages:
            return
        responses = self._client._connection().batch(self.messages)
        for p, response in zip(self.pending, responses):
            p.done = True
            if "error" in response:
                p.error = errors.error_from_response(response["error"])
                self.errors.append(p.error)
            else:
                p.result = response.get("result")
                obj = self.created.get(p.id)
                if obj is not None and isinstance(p.result, dict):
                    obj._handle = p.result.get("handle")
                    obj._ref = None
                    self._client._types[obj._handle] = p.result.get("type", obj._type)


class Client:
    """A connection to one kst session. Use :func:`pykst.connect` or :func:`pykst.start`."""

    # filled in by _generated: kst type name -> class
    _classes: Dict[str, Type[KstObject]] = {}

    def __init__(self, connection: Connection, process: Any = None):
        self._conn = connection
        self._process = process
        self._types: Dict[str, str] = {}   # handle -> kst type, as far as known
        self._local = threading.local()
        self._describe: Optional[dict] = None
        self._live: Any = None
        self._live_lock = threading.Lock()
        self._actions: Dict[str, Any] = {}   # id -> Action
        # How kst was found (pykst.connect's rule or pykst.start's arguments), for reconnect().
        self._how: Optional[Dict[str, Any]] = None
        self._auto_reconnect = False
        self._reconnect_lock = threading.RLock()
        self._closing = False   # close() or reconnect() is closing the connection on purpose

    # connection ---------------------------------------------------------------

    @property
    def hello(self) -> dict:
        """What kst said in the handshake: versions, instance, session."""
        return self._conn.hello

    @property
    def protocol_version(self) -> str:
        return self._conn.protocol_version

    @property
    def kst_version(self) -> str:
        return self._conn.hello.get("kst_version", "")

    @property
    def socket(self) -> str:
        return self._conn.path

    def close(self) -> None:
        """Closes the connection. A kst started by :func:`pykst.start` then exits, unless it was
        started with ``keep=True``."""
        self._closing = True
        self._conn.close()
        if self._process is not None:
            self._process.finish()
            self._process = None

    @property
    def connected(self) -> bool:
        """Whether the connection to kst is open."""
        return not self._conn.closed

    def reconnect(self, timeout: float = 30.0, restart: bool = False) -> None:
        """Connects again after kst quit, crashed or was restarted.

        kst is found by the rule this client was made with: the same session name, ``file=``
        or socket (see :func:`pykst.connect`). ``restart=True`` starts kst again, with the same
        arguments, if pykst started it (:func:`pykst.start`) and it is no longer running.
        Waits up to ``timeout`` seconds for kst.

        What the client had set up is restored: its name, what it watches (:meth:`watch`,
        :meth:`on`) and its actions (:meth:`action`, with the same handlers). Objects keep
        their handles: if kst opened the same .kst file they are the same objects again;
        otherwise using one raises :class:`pykst.NoSuchObject`. Temporary objects are gone.
        Streams are not reopened: call :meth:`pykst.Stream.reopen` on each when its producer is
        ready. ``@k.on("reconnect")`` callbacks run (in this thread) once it is done;
        ``@k.on("disconnect")`` callbacks ran when the connection was lost.
        """
        from ._reconnect import reconnect
        reconnect(self, timeout=timeout, restart=restart)

    def __enter__(self) -> "Client":
        return self

    def __exit__(self, *exc: Any) -> None:
        self.close()

    def add_event_handler(self, handler: Callable[[str, dict], None]) -> None:
        """Calls ``handler(method, params)`` for each event kst sends (in a background thread)."""
        self._conn.add_event_handler(handler)

    def request(self, method: str, params: Optional[dict] = None, timeout: Optional[float] = None) -> Any:
        """Sends any request as is and returns its result (the escape hatch)."""
        return self._connection().request(method, params, timeout)

    def _connection(self) -> Connection:
        """The connection, reconnected first if ``auto_reconnect`` is on and it is known to be gone."""
        if self._auto_reconnect and self._conn.closed:
            from ._reconnect import ensure_connected
            ensure_connected(self)
        return self._conn

    # IPC data sources (section 11) ---------------------------------------------

    def stream(self, name: str, fields: Sequence[Any], *, scalars: Optional[Dict[str, float]] = None,
               strings: Optional[Dict[str, str]] = None, buffer_frames: Optional[int] = None,
               buffer_bytes: Optional[int] = None) -> "Stream":
        """Opens the IPC data source ``IPC:<name>`` as its producer, on a connection of its own
        (so this client stays free for control calls), and returns the :class:`pykst.Stream`.

        ``fields`` is the frame layout: :func:`pykst.field` and :func:`pykst.matrix_field`
        entries, or plain names (one ``f8`` sample per frame). ``scalars`` and ``strings`` are
        static values for the run. The buffer keeps the newest ``buffer_frames`` frames, or the
        newest frames that fit in ``buffer_bytes`` bytes (default: 1 GiB, or a quarter of
        kst's machine's RAM if smaller). Opening a source again starts a new run.
        """
        from ._stream import Stream
        return Stream(lambda: self.socket, name, fields, scalars=scalars, strings=strings,
                      buffer_frames=buffer_frames, buffer_bytes=buffer_bytes)

    def streams(self) -> List[dict]:
        """The IPC data sources in this kst (``stream.list``)."""
        return self._conn.request("stream.list")["streams"]

    def delete_stream(self, name: str) -> None:
        """Frees an IPC data source's data now (``stream.delete``); its data sources show no
        data until a producer opens it again."""
        self._write("stream.delete", {"name": name})

    # live updates (section 10) -------------------------------------------------

    def _live_state(self) -> Any:
        from ._live import _Live
        with self._live_lock:
            if self._live is None:
                self._live = _Live(self)
            return self._live

    def watch(self, data: bool = True, ui: bool = False, *, clicks: bool = False, ranges: bool = False,
              actions: bool = False) -> "Watcher":
        """Notifications from kst that looking again is worthwhile, as a :class:`Watcher`.

        ``data``: an update cycle changed something (new data, objects edited, created or
        deleted). ``ui``: the view changed (zoom, autoscale, layout, tabs, window size).
        The events carry no values: read what you need with the ordinary properties.
        They are for efficiency only; polling on a timer gets the same answers.

        The user's own actions come as events too, each one delivered:
        ``clicks`` (:class:`pykst.ClickEvent`: left clicks in plots), ``ranges``
        (:class:`pykst.RangeEvent`: zooms, merged per plot) and ``actions``
        (:class:`pykst.ActionEvent`: this client's :meth:`action` entries chosen)::

            with k.watch(data=False, clicks=True) as w:
                for ev in w:
                    print(ev.plot, ev.point, ev.curve)

        A ``data`` watcher, for example::

            with k.watch(data=True) as w:
                for ev in w:                  # or w.next(timeout=1.0), or w.poll()
                    if ev.reset:              # New Session or a .kst file opened: handles are gone
                        ...
                    if limit.value > 45:
                        k.notify("Battery over temperature", level="error")
        """
        from ._live import Watcher
        return Watcher(self, data=data, ui=ui, clicks=clicks, ranges=ranges, actions=actions)

    def on(self, kind: str) -> Callable[[Callable], Callable]:
        """Decorator: calls the function with each event of ``kind`` in a pykst thread:
        ``"data"``, ``"ui"``, ``"reset"`` (a new session generation), ``"click"``
        (:class:`pykst.ClickEvent`), ``"range"`` (:class:`pykst.RangeEvent`, one call per
        zoomed plot), ``"disconnect"`` (the connection to kst was lost) or ``"reconnect"``
        (:meth:`reconnect` is done)::

            @k.on("data")
            def check(ev):
                ...

            @k.on("click")
            def clicked(ev):
                print(ev.plot, ev.point, ev.curve)

            k.run_forever()

        Callbacks run one at a time, in the order events arrive; a slow one delays the rest.
        They may make requests. Anything they share with other threads needs the usual care.

        An ``async def`` callback runs on the asyncio event loop that was running when it was
        registered (in Jupyter, the notebook's), so it can ``await``; registering one with no
        loop running raises RuntimeError. What it raises is logged.
        """
        from ._live import add_handler

        def register(fn: Callable) -> Callable:
            add_handler(self, kind, fn)
            return fn
        return register

    # asyncio ----------------------------------------------------------------------

    async def call_async(self, method: str, params: Optional[dict] = None) -> Any:
        """Any request, awaited: the low-level :meth:`request` without blocking the event loop."""
        import asyncio
        return await asyncio.get_running_loop().run_in_executor(None, lambda: self.request(method, params))

    async def wait_for_data_async(self) -> None:
        """:meth:`wait_for_data`, awaited."""
        import asyncio
        await asyncio.get_running_loop().run_in_executor(None, self.wait_for_data)

    async def export_async(self, file: "str | os.PathLike | None" = None, **kwargs: Any) -> Any:
        """:meth:`export`, awaited."""
        import asyncio
        return await asyncio.get_running_loop().run_in_executor(None, lambda: self.export(file, **kwargs))

    async def wait_closed(self) -> None:
        """Waits until the connection to kst closes (kst quit, or :meth:`close`)."""
        import asyncio
        loop = asyncio.get_running_loop()
        closed = asyncio.Event()
        conn = self._conn
        conn.add_close_handler(lambda: loop.call_soon_threadsafe(closed.set) if not loop.is_closed() else None)
        await closed.wait()

    def run_forever(self) -> None:
        """Waits, running callbacks (:meth:`on`), until kst closes the connection,
        :meth:`stop` is called or Ctrl-C."""
        from ._live import run_forever
        run_forever(self)

    def stop(self) -> None:
        """Makes :meth:`run_forever` return; callbacks stop being called."""
        self._live_state().stopped.set()

    # interaction (section 12) ------------------------------------------------------

    def action(self, text: str, where: str = "plot", *, id: Optional[str] = None,
               tooltip: Optional[str] = None, checkable: bool = False, checked: bool = False,
               enabled: bool = True, icon: Any = None) -> "Action":
        """Adds an entry to kst's menus or toolbar, as a :class:`pykst.Action`.

        ``where``: ``"plot"`` (a plot's context menu), ``"curve"`` (the context menu, acting on
        the curve under the cursor, else on one chosen from a submenu), ``"image"`` (likewise
        for images), ``"toolbar"`` (kst's Scripts toolbar) or ``"menu"`` (kst's Scripts menu).
        ``icon``: a theme icon name (e.g. ``"media-playback-start"``), or an image as a path
        (``pathlib.Path``) or bytes (PNG, SVG, ...; at most 1 MiB). ``id`` defaults to one made
        from ``text``.

        Use it as a decorator, or keep it and decorate later with ``.triggered``::

            @k.action("Fit Lorentzian", where="curve")
            def fit(ev):                  # a pykst.ActionEvent
                d = ev.curve.data(x_range=ev.x_range)
                ...

            run = k.action("Start run", where="toolbar", checkable=True)
            run.enabled = False

            k.run_forever()

        The entry is this client's: it goes away when the client disconnects, and it is never
        saved with the session.
        """
        from ._interaction import add_action
        return add_action(self, text, where, id=id, tooltip=tooltip, checkable=checkable, checked=checked,
                          enabled=enabled, icon=icon)

    def actions(self) -> List["Action"]:
        """This client's actions."""
        return list(self._actions.values())

    def session_scripts(self) -> List[dict]:
        """The session's scripts and their state (``session.scripts``): a dict per script with
        ``command``, ``restart``, ``state`` (e.g. ``"running"``, ``"waiting_for_trust"``,
        ``"exited"``), ``pid``, ``exit_code``, ``restarts``, ``trusted`` and ``error``."""
        return self._read("session.scripts", {})["scripts"]

    def notify(self, message: str, level: str = "info", timeout_ms: Optional[int] = None) -> None:
        """Shows a message in kst's status bar: ``"info"`` plain, ``"warning"`` orange,
        ``"error"`` red (warnings and errors are also logged). ``timeout_ms``: how long it
        stays (default 10 s; 0: until the next message)."""
        params: Dict[str, Any] = {"message": message, "level": level}
        if timeout_ms is not None:
            params["timeout_ms"] = int(timeout_ms)
        self._write("session.notify", params)

    # batches ------------------------------------------------------------------

    def batch(self) -> "_BatchContext":
        """Sends the writes made inside ``with k.batch():`` as one batch.

        They run together on kst's GUI thread, in one round trip. Objects created
        in the batch can be used in later requests of the same batch; their
        handles are known once the block ends. Reading properties inside a
        batch is an error. If any request fails, the first error is raised
        when the block ends (the requests before it have run; ``errors``
        on the exception lists all of them).
        """
        return _BatchContext(self)

    @property
    def _batch(self) -> Optional[Batch]:
        return getattr(self._local, "batch", None)

    def _read(self, method: str, params: dict) -> Any:
        if self._batch is not None:
            raise errors.PykstError(f"{method}: cannot read inside a batch")
        return self._connection().request(method, params)

    def _write(self, method: str, params: dict) -> Any:
        if self._batch is not None:
            return self._batch.add(method, params)
        return self._connection().request(method, params)

    # objects ------------------------------------------------------------------

    def describe(self, types: Optional[List[str]] = None) -> dict:
        """kst's type registry and method list (``describe``)."""
        if types:
            return self._read("describe", {"types": list(types)})
        if self._describe is None:
            self._describe = self._read("describe", {})
        return self._describe

    def create(self, type: str, *, temporary: bool = False, replace: bool = False, **props: Any) -> KstObject:
        """Creates an object of a kst type; ``props`` as in ``describe``.

        ``temporary``: the object belongs to this connection: kst deletes it when the connection
        closes and never saves it, unless something permanent comes to use it.
        ``replace``: if an object of this type is already named ``props["name"]``, set the given
        properties on it instead (its handle is kept, so plots using it follow).
        """
        cls = self._class(type)
        params: Dict[str, Any] = {"type": type, "props": self._encode_props(cls, props)}
        if temporary:
            params["temporary"] = True
        if replace:
            params["replace"] = True
        batch = self._batch
        if batch is not None:
            pending = batch.add("object.create", params)
            obj = cls(self, None, ref=pending.id)
            batch.created[pending.id] = obj
            return obj
        result = self._conn.request("object.create", params)
        self._types[result["handle"]] = result["type"]
        obj = self._class(result["type"])(self, result["handle"])
        return obj

    def __getitem__(self, handle: str) -> KstObject:
        """The object with this handle, e.g. ``k["V3"]``."""
        return self._wrap(handle)

    def objects(self, type: Optional[str] = None, name: Optional[str] = None,
                tab: Optional[int] = None) -> List[KstObject]:
        """Objects of a type (and its subtypes), with a descriptive name, or on a tab."""
        params: Dict[str, Any] = {}
        if type is not None:
            params["type"] = type
        if name is not None:
            params["name"] = name
        if tab is not None:
            params["tab"] = tab
        found = []
        for o in self._read("object.list", params)["objects"]:
            self._types[o["handle"]] = o["type"]
            found.append(self._class(o["type"])(self, o["handle"]))
        return found

    def _class(self, type_name: str) -> Type[KstObject]:
        cls = self._classes.get(type_name)
        if cls is not None:
            return cls
        # A type newer than this pykst: use the nearest ancestor it knows.
        types = self.describe().get("types", {}) if self._batch is None else {}
        parent = types.get(type_name, {}).get("inherits")
        while parent:
            if parent in self._classes:
                return self._classes[parent]
            parent = types.get(parent, {}).get("inherits")
        return KstObject

    def _wrap(self, handle: Optional[str]) -> Optional[KstObject]:
        if handle is None:
            return None
        type_name = self._types.get(handle)
        if type_name is None:
            type_name = self._read("object.get", {"handle": handle, "props": ["type"]})["type"]
            self._types[handle] = type_name
        return self._class(type_name)(self, handle)

    def _forget_handles(self) -> None:
        self._types.clear()

    # values -------------------------------------------------------------------

    def _encode_props(self, cls: Optional[Type[KstObject]], props: Dict[str, Any]) -> dict:
        out = {}
        for name, value in props.items():
            if value is UNSET:
                continue
            desc = None
            if cls is not None:
                desc = cls._descriptor(name)
            out[name] = self._encode(desc, value)
        return out

    def _encode(self, desc: Optional[dict], value: Any) -> Any:
        kind = (desc or {}).get("kind")
        if kind == "array" and value is not None:
            # Sent as a blob by the transport; lists and the like become arrays first.
            array = value if isinstance(value, np.ndarray) else np.asarray(value)
            if array.dtype.kind not in "biuf":
                try:
                    array = array.astype(np.float64)
                except (TypeError, ValueError):
                    raise errors.PykstError(f"kst takes arrays of numbers, not of {array.dtype}") from None
            return array
        if kind == "image" and isinstance(value, (bytes, bytearray, memoryview)):
            # The file's bytes, sent as a u1 blob (a path is sent as a string).
            return np.frombuffer(bytes(value), dtype=np.uint8)
        if isinstance(value, np.ndarray):
            return value.item() if value.ndim == 0 else self._encode(desc, value.tolist())
        if kind == "handle" and (desc or {}).get("or_value") and isinstance(value, str):
            # A plugin's string input given a string, not a String object.
            return {"value": value}
        if isinstance(value, KstObject):
            if value._client is not self:
                raise errors.PykstError(f"{value!r} belongs to another kst session")
            return value._ref_or_handle()
        if value is None:
            return None
        if kind in ("path", "image") or isinstance(value, os.PathLike):
            path = os.fspath(value)
            if isinstance(path, str) and (path.startswith("IPC:") or _URL.match(path)):
                return path  # an IPC data source or a server (ssdb://host:port), not a file
            # Relative to this script, not to kst's working directory.
            return os.path.abspath(path)
        if isinstance(value, bool) or isinstance(value, str):
            return value
        if isinstance(value, float):
            return encode_float(value)
        if isinstance(value, dict):
            return {k: self._encode(None, v) for k, v in value.items()}
        if isinstance(value, (list, tuple)):
            items = (desc or {}).get("items")
            return [self._encode(items, v) for v in value]
        if hasattr(value, "item") and not hasattr(value, "__len__"):   # numpy scalar
            return self._encode(desc, value.item())
        return value

    def _decode(self, desc: Optional[dict], value: Any, name: str = "") -> Any:
        kind = (desc or {}).get("kind")
        if value is None:
            return None
        if kind == "float":
            return decode_float(value)
        if kind == "handle":
            return self._wrap(value)
        if kind in ("range", "point", "size"):
            return tuple(decode_float(v) for v in value)
        if kind == "list":
            return [self._decode(desc.get("items"), v) for v in value]
        if kind == "image":
            return np.asarray(value, dtype=np.uint8).tobytes()
        if kind == "object" and name in ("outputs", "inputs"):
            return {k: self._wrap(v) for k, v in value.items()}
        return value

    # session ------------------------------------------------------------------

    def session_info(self) -> dict:
        """Facts about the session: name, pid, file, cwd, times, clients, ..."""
        return self._read("session.info", {})

    def open(self, file: "str | os.PathLike") -> None:
        """Replaces the session with a .kst file (without asking to save the current one)."""
        self._forget_handles()
        self._write("session.open", {"file": os.path.abspath(os.fspath(file))})
        self._forget_handles()

    def save(self, file: "str | os.PathLike | None" = None) -> str:
        """Saves the session (to its current file if none is given); returns the file."""
        params = {} if file is None else {"file": os.path.abspath(os.fspath(file))}
        result = self._write("session.save", params)
        return result["file"] if isinstance(result, dict) else ""

    def clear(self) -> None:
        """Clears the session, like File > New Session, without asking."""
        self._write("session.clear", {})
        self._forget_handles()

    def tabs(self) -> List[Tab]:
        """The tabs, as ``Tab(index, name)`` in order."""
        return [Tab(t["index"], t["name"]) for t in self._read("session.tabs", {})["tabs"]]

    def add_tab(self, name: Optional[str] = None) -> int:
        """Adds a tab, which becomes the current tab; returns its index."""
        result = self._write("session.add_tab", {} if name is None else {"name": name})
        return result["index"] if isinstance(result, dict) else -1

    def remove_tab(self, index: int) -> None:
        """Removes a tab and deletes the plots and other items on it. Removing the last tab
        leaves one empty tab."""
        self._write("session.remove_tab", {"index": index})

    def rename_tab(self, index: int, name: str) -> None:
        """Renames a tab."""
        self._write("session.rename_tab", {"index": index, "name": name})

    def cleanup_layout(self, tab: Optional[int] = None, columns: Optional[int] = None) -> None:
        """Arranges the plots of a tab (default: the current tab) in a grid, like
        *Cleanup layout* in kst; ``columns`` sets the number of columns (default: automatic)."""
        params: Dict[str, Any] = {}
        if tab is not None:
            params["tab"] = tab
        if columns is not None:
            params["columns"] = columns
        self._write("session.cleanup_layout", params)

    def export(self, file: "str | os.PathLike | None" = None, *, format: Optional[str] = None,
               tabs: Union[None, int, str, Sequence[Union[int, str]]] = None,
               item: Optional[KstObject] = None,
               size: Optional[Sequence[float]] = None) -> Union[List[str], bytes, List[bytes]]:
        """Renders tabs (or one plot) to a graphics file, or returns the file's bytes.

        Args:
            file: where to write, on kst's machine. Without it the bytes are returned.
            format: ``"png"``, ``"jpg"``, ``"svg"``, ``"pdf"``, ... (see
                ``session_info()["export_formats"]``). Default: from ``file``'s suffix, else png.
            tabs: a tab index or name, a list of them, or ``"all"``. Default: the current tab.
            item: a plot (or other view item) to export on its own, instead of tabs.
            size: ``(width, height)``, in pixels, or points for pdf and svg; either may be 0 to
                keep the tab's aspect ratio. Default: the size on screen. Batch scripts should
                give it: a headless kst's window size is arbitrary.

        Returns:
            With ``file``, the files written: one, or for several tabs in a format other than
            pdf, one per tab named ``<base>_<tab name>.<ext>``. Without ``file``, the bytes:
            ``bytes`` for one file or page set (pdf), else a list of ``bytes``, one per tab.

        Data still loading is not waited for; call :meth:`wait_for_data` first.
        """
        params: Dict[str, Any] = {}
        if file is not None:
            params["file"] = os.path.abspath(os.fspath(file))
        if format is not None:
            params["format"] = format
        if tabs is not None:
            params["tabs"] = self._tab_indexes(tabs)
        if item is not None:
            params["item"] = self._encode(None, item)
        if size is not None:
            params["size"] = [float(size[0]), float(size[1])]
        result = self._read("session.export", params)
        if "files" in result:
            return list(result["files"])
        data = [np.asarray(d).tobytes() for d in result["data"]]
        return data[0] if len(data) == 1 else data

    def _tab_indexes(self, tabs: Union[int, str, Sequence[Union[int, str]]]) -> List[int]:
        if isinstance(tabs, str) and tabs == "all":
            return [t.index for t in self.tabs()]
        wanted = [tabs] if isinstance(tabs, (int, str)) else list(tabs)
        if all(isinstance(t, int) for t in wanted):
            return wanted
        by_name = {t.name: t.index for t in self.tabs()}
        out = []
        for t in wanted:
            if isinstance(t, str):
                if t not in by_name:
                    raise errors.PykstError(f"no tab named {t!r}; the tabs are {', '.join(by_name)}")
                out.append(by_name[t])
            else:
                out.append(t)
        return out

    def wait_for_data(self) -> None:
        """Runs an update cycle now and returns when data sources have been read."""
        self._write("session.wait_for_data", {})

    def data_range(self, action: str, scale: Optional[float] = None) -> None:
        """The *Range* menu, applied to every data vector and matrix.

        ``action`` is ``"back"`` or ``"forward"`` (by ``scale`` of the range shown, default 1;
        0.2 is the small step), ``"read_from_end"`` (count from end), ``"read_to_end"``, or
        ``"reload"`` (re-read every data source)."""
        params: Dict[str, Any] = {"action": action}
        if scale is not None:
            params["scale"] = float(scale)
        self._write("session.data_range", params)

    def quit(self) -> None:
        """Quits kst without asking to save."""
        try:
            self._write("session.quit", {})
        except errors.ConnectionClosed:
            pass

    def _session_get(self, name: str) -> Any:
        return self._read("session.get", {"props": [name]})["props"][name]

    def _session_set(self, name: str, value: Any) -> None:
        self._write("session.set", {"props": {name: value}})

    session_name = property(lambda self: self._session_get("name"),
                            lambda self, v: self._session_set("name", v), doc="The session's name.")
    current_tab = property(lambda self: self._session_get("current_tab"),
                           lambda self, v: self._session_set("current_tab", v), doc="Index of the current tab.")
    paused = property(lambda self: self._session_get("paused"),
                      lambda self, v: self._session_set("paused", v), doc="Data source updates paused.")
    update_period_ms = property(lambda self: self._session_get("update_period_ms"),
                                lambda self, v: self._session_set("update_period_ms", v),
                                doc="Minimum time between update cycles.")
    scripts = property(lambda self: self._session_get("scripts"),
                       lambda self, v: self._session_set("scripts", [
                           {"command": e} if isinstance(e, str) else e for e in v]),
                       doc='The session\'s scripts: a list of {"command": ..., "restart": "never" or '
                           '"on_crash"}; a plain string is a command. Run when the session is opened '
                           '(after the user trusts them); saved with it.')
    window_state = property(lambda self: self._session_get("window_state"),
                            lambda self, v: self._session_set("window_state", v),
                            doc='"normal", "minimized", "maximized" or "hidden".')


class _BatchContext:
    def __init__(self, client: Client):
        self._client = client
        self.batch: Optional[Batch] = None

    def __enter__(self) -> Batch:
        if self._client._batch is not None:
            raise errors.PykstError("batches do not nest")
        self.batch = Batch(self._client)
        self._client._local.batch = self.batch
        return self.batch

    def __exit__(self, exc_type: Any, exc: Any, tb: Any) -> None:
        self._client._local.batch = None
        if exc_type is not None:
            return   # nothing is sent
        self.batch.send()
        if self.batch.errors:
            first = self.batch.errors[0]
            first.errors = list(self.batch.errors)
            raise first

