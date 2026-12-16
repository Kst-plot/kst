"""Live updates (protocol section 10): watchers, callbacks and frame readers.

kst does not push values. It says when looking again is worthwhile, with two
coarse notifications: ``data`` (an update cycle changed something: new data,
edited, created or deleted objects) and ``ui`` (the view changed: zoom,
layout, tabs, window size). A script then reads what it cares about with the
ordinary properties. The notifications are only for efficiency: a script may
just as well poll on its own timer and get the same answers.

Notifications are coalesced: however many arrive while a script is busy, it
sees at most one ``data`` and one ``ui`` event when it looks again. Their
number means nothing; do not count them. History is kept in data, not in
events: :meth:`FrameReader.read` returns every sample since the last read.

The user's own actions (section 12: chosen actions, clicks, zooms) are
different: they are queued and each one is delivered (see ``_interaction``).
"""

from __future__ import annotations

import asyncio
import inspect
import logging
import threading
import time
from collections import deque
from dataclasses import dataclass
from typing import TYPE_CHECKING, Any, Callable, Deque, Dict, List, Optional, Tuple

import numpy as np

from . import errors

log = logging.getLogger("pykst")

if TYPE_CHECKING:   # pragma: no cover
    from .client import Client, KstObject

KINDS = ("data", "ui")
#: What a client asks kst for with session.watch.
WATCH = ("data", "ui", "clicks", "ranges")
#: kst's messages for the queued events of section 12.
QUEUED = {"action.triggered": "actions", "view.clicked": "clicks", "view.range_changed": "ranges"}


@dataclass
class Event:
    """Something may have changed in kst: look again.

    Attributes:
        kind: ``"data"`` (data or objects changed) or ``"ui"`` (the view changed).
        generation: kst's session generation. It grows when every handle became invalid
            (New Session, opening a .kst file, ``Client.clear``).
        reset: the generation changed since this watcher's previous event: objects the
            script made or looked up are gone; make them again.
        serial: kst's update serial (``data`` events), else ``None``.
    """

    kind: str
    generation: int
    reset: bool = False
    serial: Optional[int] = None


class _Live:
    """The per-client side of notifications: what kst has been asked to send, the
    session generation, and the watchers to hand events to."""

    def __init__(self, client: "Client"):
        self.client = client
        self.lock = threading.Lock()
        self.counts = {k: 0 for k in WATCH}
        self.watchers: List["Watcher"] = []
        self.generation: Optional[int] = None
        self.handlers: Dict[str, List[Callable[[Any], None]]] = {k: [] for k in HANDLER_KINDS}
        self.want_actions = False
        self.dispatcher: Optional[threading.Thread] = None
        self.dispatch_watcher: Optional["Watcher"] = None
        self.stopped = threading.Event()
        client._conn.add_event_handler(self._on_event)
        client._conn.add_close_handler(self._on_close)

    # kst's notifications, in the reader thread ---------------------------------

    def _on_event(self, method: str, params: dict) -> None:
        if method == "action.triggered":
            # A checkable action's state follows the user's clicks, whether or not anything
            # listens for the event.
            action = self.client._actions.get(params.get("id", ""))
            if action is not None and params.get("checked") is not None:
                action._checked = bool(params["checked"])
        if method in QUEUED:
            generation = int(params.get("generation", 0))
            with self.lock:
                newer = self.generation is None or generation > self.generation
                if newer:
                    self.generation = generation
                watchers = list(self.watchers)
            if newer:
                self.client._forget_handles()
            for w in watchers:
                w._queue_message(method, params)
            return
        if method == "data.changed":
            kind = "data"
        elif method == "ui.changed":
            kind = "ui"
        else:
            return
        generation = int(params.get("generation", 0))
        with self.lock:
            reset = self.generation is not None and generation != self.generation
            self.generation = generation
            watchers = list(self.watchers)
        if reset:
            self.client._forget_handles()
        serial = params.get("serial")
        for w in watchers:
            w._push(Event(kind, generation, reset, None if serial is None else int(serial)))

    def _on_close(self) -> None:
        with self.lock:
            watchers = list(self.watchers)
        for w in watchers:
            w._wake()
        self.stopped.set()
        if self.handlers["disconnect"] and not self.client._closing:
            # Not in the reader thread: a callback may well call reconnect().
            threading.Thread(target=self.run_handlers, args=("disconnect",), name="pykst disconnect",
                             daemon=True).start()

    def run_handlers(self, kind: str) -> None:
        """Runs the ``disconnect`` or ``reconnect`` callbacks, in this thread."""
        with self.lock:
            generation = self.generation or 0
        ev = Event(kind, generation)
        for fn in list(self.handlers[kind]):
            try:
                fn(ev)
            except Exception:
                log.exception("pykst: a callback for %s failed", kind)

    def attach(self) -> None:
        """After a reconnect: listen to the new connection, ask kst again for what is watched,
        and start the callback thread again."""
        conn = self.client._conn
        conn.add_event_handler(self._on_event)
        conn.add_close_handler(self._on_close)
        with self.lock:
            self.generation = None
            wanted = {k: True for k in WATCH if self.counts[k] > 0}
        result = conn.request("session.watch", wanted)
        with self.lock:
            self.generation = int(result.get("generation", 0))
        self.stopped.clear()
        if self.dispatch_watcher is not None and (self.dispatcher is None or not self.dispatcher.is_alive()):
            self.dispatcher = threading.Thread(target=_dispatch, args=(self,), name="pykst callbacks", daemon=True)
            self.dispatcher.start()

    # subscriptions --------------------------------------------------------------

    def change(self, data: int, ui: int, clicks: int = 0, ranges: int = 0) -> None:
        """Adds to what is wanted (+1, -1 or 0 each); tells kst when that turns on or off."""
        with self.lock:
            before = {k: self.counts[k] > 0 for k in WATCH}
            for k, d in zip(WATCH, (data, ui, clicks, ranges)):
                self.counts[k] += d
            after = {k: self.counts[k] > 0 for k in WATCH}
        params = {k: after[k] for k in WATCH if after[k] != before[k]}
        if params or self.generation is None:
            if self.client._conn.closed:
                return
            result = self.client._conn.request("session.watch", params)
            with self.lock:
                if self.generation is None:
                    self.generation = int(result.get("generation", 0))


class Watcher:
    """Notifications from kst, as events (see :meth:`Client.watch`).

    Iterate over it to wait for events (``for ev in w``), ask for the next one
    with a timeout (:meth:`next`), or take what has arrived without waiting
    (:meth:`poll`). ``data`` and ``ui`` events that arrive while the script is
    busy are merged: at most one of each kind is pending. Action and click
    events are queued, each one delivered; range events are merged per plot.
    """

    def __init__(self, client: "Client", data: bool = True, ui: bool = False, clicks: bool = False,
                 ranges: bool = False, actions: bool = False):
        self._client = client
        self._live = client._live_state()
        self._data = bool(data)
        self._ui = bool(ui)
        self._clicks = bool(clicks)
        self._ranges = bool(ranges)
        self._actions = bool(actions)
        self._cv = threading.Condition()
        self._pending: Dict[str, Event] = {}
        self._queue: Deque[Tuple[str, dict]] = deque()
        self._closed = False
        # asyncio: the loop this watcher was first used from, and an event set when something arrives.
        self._loop: Optional[asyncio.AbstractEventLoop] = None
        self._arrived: Optional[asyncio.Event] = None
        with self._live.lock:
            self._live.watchers.append(self)
        self._live.change(int(self._data), int(self._ui), int(self._clicks), int(self._ranges))

    # public ---------------------------------------------------------------------

    def next(self, timeout: Optional[float] = None) -> Optional[Event]:
        """The next event; waits up to ``timeout`` seconds (``None``: as long as it takes).
        Returns ``None`` on timeout. Raises :class:`ConnectionClosed` once kst has gone
        and nothing is pending."""
        deadline = None if timeout is None else time.monotonic() + timeout
        with self._cv:
            while not self._pending and not self._queue:
                if self._closed or self._client._conn.closed:
                    raise errors.ConnectionClosed("the connection to kst was closed", reason="closed")
                wait = None if deadline is None else deadline - time.monotonic()
                if wait is not None and wait <= 0:
                    return None
                self._cv.wait(wait if wait is not None else 0.5)
            item = self._take()
        return self._convert(item)

    def poll(self) -> List[Any]:
        """The events that have arrived, without waiting (an empty list if none)."""
        with self._cv:
            items = []
            while self._pending or self._queue:
                items.append(self._take())
        return [self._convert(i) for i in items]

    async def next_async(self, timeout: Optional[float] = None) -> Optional[Event]:
        """As :meth:`next`, awaited on the running event loop instead of blocking it. The
        watcher binds to that loop the first time; use it from that loop only."""
        loop = asyncio.get_running_loop()
        with self._cv:
            if self._loop is None:
                self._loop = loop
                self._arrived = asyncio.Event()
            elif self._loop is not loop:
                raise errors.PykstError("this watcher is used from another event loop")
        assert self._arrived is not None
        deadline = None if timeout is None else loop.time() + timeout
        while True:
            self._arrived.clear()
            with self._cv:
                if self._pending or self._queue:
                    item = self._take()
                    break
                if self._closed or self._client._conn.closed:
                    raise errors.ConnectionClosed("the connection to kst was closed", reason="closed")
            wait = None if deadline is None else deadline - loop.time()
            if wait is not None and wait <= 0:
                return None
            try:
                # A short wait at most: a closed connection is noticed on the next round.
                await asyncio.wait_for(self._arrived.wait(), 0.5 if wait is None else min(wait, 0.5))
            except asyncio.TimeoutError:
                pass
        return self._convert(item)

    def __aiter__(self) -> "Watcher":
        return self

    async def __anext__(self) -> Event:
        try:
            ev = await self.next_async()
        except errors.ConnectionClosed:
            raise StopAsyncIteration from None
        if ev is None:   # pragma: no cover - next_async() without timeout returns an event
            raise StopAsyncIteration
        return ev

    def close(self) -> None:
        """Stops the notifications this watcher asked for."""
        with self._cv:
            if self._closed:
                return
            self._closed = True
            self._cv.notify_all()
        with self._live.lock:
            if self in self._live.watchers:
                self._live.watchers.remove(self)
        try:
            self._live.change(-int(self._data), -int(self._ui), -int(self._clicks), -int(self._ranges))
        except errors.PykstError:
            pass   # kst has gone: nothing to stop

    def __iter__(self) -> "Watcher":
        return self

    def __next__(self) -> Event:
        try:
            ev = self.next()
        except errors.ConnectionClosed:
            raise StopIteration from None
        if ev is None:   # pragma: no cover - next() without timeout returns an event
            raise StopIteration
        return ev

    def __enter__(self) -> "Watcher":
        return self

    def __exit__(self, *exc) -> None:
        self.close()

    # internal -------------------------------------------------------------------

    def _want(self, data: bool, ui: bool, clicks: bool = False, ranges: bool = False,
              actions: bool = False) -> None:
        """Changes what this watcher asks for."""
        dd = int(bool(data)) - int(self._data)
        du = int(bool(ui)) - int(self._ui)
        dc = int(bool(clicks)) - int(self._clicks)
        dr = int(bool(ranges)) - int(self._ranges)
        self._data, self._ui, self._clicks, self._ranges = bool(data), bool(ui), bool(clicks), bool(ranges)
        self._actions = bool(actions)
        if dd or du or dc or dr:
            self._live.change(dd, du, dc, dr)

    def _queue_message(self, method: str, params: dict) -> None:
        wanted = {"actions": self._actions, "clicks": self._clicks, "ranges": self._ranges}[QUEUED[method]]
        if not wanted:
            return
        with self._cv:
            if method == "view.range_changed":
                # One entry per plot; a newer range for a plot replaces the pending one.
                dropped = params.get("dropped", 0)
                for p in params.get("plots") or []:
                    one = {"generation": params.get("generation", 0), "plots": [p], "dropped": dropped}
                    dropped = 0
                    for i, (m, old) in enumerate(self._queue):
                        if m == method and old["plots"][0].get("plot") == p.get("plot"):
                            self._queue[i] = (method, one)
                            break
                    else:
                        self._queue.append((method, one))
            else:
                self._queue.append((method, params))
            self._cv.notify_all()
        self._signal_loop()

    def _signal_loop(self) -> None:
        loop, arrived = self._loop, self._arrived
        if loop is not None and arrived is not None and not loop.is_closed():
            try:
                loop.call_soon_threadsafe(arrived.set)
            except RuntimeError:   # the loop closed meanwhile
                pass

    def _push(self, ev: Event) -> None:
        if (ev.kind == "data" and not self._data) or (ev.kind == "ui" and not self._ui):
            return
        with self._cv:
            old = self._pending.get(ev.kind)
            if old is not None:
                ev.reset = ev.reset or old.reset
            self._pending[ev.kind] = ev
            self._cv.notify_all()
        self._signal_loop()

    def _take(self) -> Any:
        if self._queue:
            return self._queue.popleft()
        for kind in KINDS:
            if kind in self._pending:
                return self._pending.pop(kind)
        raise AssertionError("nothing pending")   # pragma: no cover

    def _convert(self, item: Any) -> Any:
        if isinstance(item, Event):
            return item
        from ._interaction import make_events
        method, params = item
        with self._live.lock:
            generation = self._live.generation
        return make_events(self._client, method, params, generation)[0]

    def _wake(self) -> None:
        with self._cv:
            self._cv.notify_all()
        self._signal_loop()


# callbacks ----------------------------------------------------------------------

HANDLER_KINDS = ("data", "ui", "reset", "click", "range", "disconnect", "reconnect")


def as_callback(fn: Callable[[Any], Any]) -> Callable[[Any], None]:
    """A plain function as it is; an ``async def`` one as a function that schedules it on the
    event loop running now (raises RuntimeError if none is), logging what it raises."""
    if not inspect.iscoroutinefunction(fn):
        return fn
    loop = asyncio.get_running_loop()   # RuntimeError: no running event loop

    def done(future: Any) -> None:
        if future.cancelled():
            return
        e = future.exception()
        if e is not None:
            log.error("pykst: an async callback (%s) failed", getattr(fn, "__name__", fn), exc_info=e)

    def schedule(ev: Any) -> None:
        if loop.is_closed():
            log.warning("pykst: the event loop of %s has closed; not calling it", getattr(fn, "__name__", fn))
            return
        asyncio.run_coroutine_threadsafe(fn(ev), loop).add_done_callback(done)
    schedule.__wrapped__ = fn   # type: ignore[attr-defined]
    return schedule


def add_handler(client: "Client", kind: str, fn: Callable[[Any], None]) -> None:
    if kind not in HANDLER_KINDS:
        raise errors.PykstError(f"no event {kind!r}: use one of {', '.join(map(repr, HANDLER_KINDS))}")
    callback = as_callback(fn)
    live = client._live_state()
    live.handlers[kind].append(callback)
    if kind not in ("disconnect", "reconnect"):
        _update_dispatcher(client, live)


def add_action_handler(client: "Client") -> None:
    live = client._live_state()
    live.want_actions = True
    _update_dispatcher(client, live)


def _update_dispatcher(client: "Client", live: _Live) -> None:
    want = dict(data=bool(live.handlers["data"] or live.handlers["reset"]), ui=bool(live.handlers["ui"]),
                clicks=bool(live.handlers["click"]), ranges=bool(live.handlers["range"]),
                actions=live.want_actions)
    if live.dispatch_watcher is None:
        live.dispatch_watcher = Watcher(client, **want)
        live.dispatcher = threading.Thread(target=_dispatch, args=(live,), name="pykst callbacks",
                                           daemon=True)
        live.dispatcher.start()
    else:
        live.dispatch_watcher._want(**want)


def _dispatch(live: _Live) -> None:
    import logging
    log = logging.getLogger("pykst")
    w = live.dispatch_watcher
    assert w is not None
    while not live.stopped.is_set():
        try:
            ev = w.next(timeout=0.5)
        except errors.ConnectionClosed:
            break
        if ev is None:
            continue
        if ev.kind == "action":
            targets = list(ev.action._handlers) if ev.action is not None else []
        else:
            targets = (live.handlers["reset"] if getattr(ev, "reset", False) else []) + live.handlers.get(ev.kind, [])
        for fn in list(targets):
            try:
                fn(ev)
            except Exception:
                log.exception("pykst: a callback for %s failed", ev.kind)
    live.stopped.set()


def run_forever(client: "Client") -> None:
    live = client._live_state()
    try:
        while not live.stopped.wait(0.2):
            if client._conn.closed:
                break
    except KeyboardInterrupt:
        pass


# frames ----------------------------------------------------------------------------

class FrameReader:
    """Reads a data vector's new frames, one batch at a time (see ``DataVector.reader``).

    Each :meth:`read` returns the samples of the frames that came in since the
    previous one, however long ago that was, as long as the vector still holds
    them: a vector that keeps only its last N frames (``count_from_end``) may
    have moved past some, and :attr:`missed` then says how many frames were lost.
    """

    def __init__(self, vector: "KstObject", from_frame: Optional[int] = None):
        self.vector = vector
        #: Frame the next read starts at (``None``: whatever the vector holds).
        self.next_frame: Optional[int] = from_frame
        #: Frames that were no longer in the vector at the last read.
        self.missed: int = 0
        #: Frame range ``(first, end)`` of the samples the last read returned.
        self.frames: tuple = (0, 0)

    def read(self) -> np.ndarray:
        """The samples since the last read (float64; may be empty)."""
        args = {} if self.next_frame is None else {"from_frame": self.next_frame}
        r = self.vector.call("read", **args)
        first, end = int(r["from_frame"]), int(r["to_frame"])
        self.missed = max(0, first - self.next_frame) if self.next_frame is not None else 0
        self.next_frame = end
        self.frames = (first, end)
        values = r["values"]
        return values if isinstance(values, np.ndarray) else np.asarray(values, dtype=np.float64)


def data_vector_reader(self: "KstObject", from_frame: Optional[int] = None, *, new_only: bool = False) -> FrameReader:
    """A :class:`FrameReader` for this vector's new frames.

    Args:
        from_frame: first frame the first read returns. Default: everything the vector holds.
        new_only: start at the vector's current end: the first read returns only frames that
            arrive from now on.
    """
    if new_only:
        from_frame = int(self.get("frame_end")["frame_end"])
    return FrameReader(self, from_frame)
