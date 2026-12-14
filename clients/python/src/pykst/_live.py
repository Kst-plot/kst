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
"""

from __future__ import annotations

import threading
import time
from dataclasses import dataclass
from typing import TYPE_CHECKING, Callable, Dict, List, Optional

import numpy as np

from . import errors

if TYPE_CHECKING:   # pragma: no cover
    from .client import Client, KstObject

KINDS = ("data", "ui")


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
        self.counts = {"data": 0, "ui": 0}
        self.watchers: List["Watcher"] = []
        self.generation: Optional[int] = None
        self.handlers: Dict[str, List[Callable[[Event], None]]] = {"data": [], "ui": [], "reset": []}
        self.dispatcher: Optional[threading.Thread] = None
        self.dispatch_watcher: Optional["Watcher"] = None
        self.stopped = threading.Event()
        client._conn.add_event_handler(self._on_event)
        client._conn.add_close_handler(self._on_close)

    # kst's notifications, in the reader thread ---------------------------------

    def _on_event(self, method: str, params: dict) -> None:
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

    # subscriptions --------------------------------------------------------------

    def change(self, data: int, ui: int) -> None:
        """Adds data/ui (+1, -1 or 0) to what is wanted; tells kst when that turns on or off."""
        with self.lock:
            before = {k: self.counts[k] > 0 for k in KINDS}
            self.counts["data"] += data
            self.counts["ui"] += ui
            after = {k: self.counts[k] > 0 for k in KINDS}
        params = {k: after[k] for k in KINDS if after[k] != before[k]}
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
    (:meth:`poll`). Events that arrive while the script is busy are merged: at
    most one of each kind is pending.
    """

    def __init__(self, client: "Client", data: bool = True, ui: bool = False):
        self._client = client
        self._live = client._live_state()
        self._data = bool(data)
        self._ui = bool(ui)
        self._cv = threading.Condition()
        self._pending: Dict[str, Event] = {}
        self._closed = False
        with self._live.lock:
            self._live.watchers.append(self)
        self._live.change(int(self._data), int(self._ui))

    # public ---------------------------------------------------------------------

    def next(self, timeout: Optional[float] = None) -> Optional[Event]:
        """The next event; waits up to ``timeout`` seconds (``None``: as long as it takes).
        Returns ``None`` on timeout. Raises :class:`ConnectionClosed` once kst has gone
        and nothing is pending."""
        deadline = None if timeout is None else time.monotonic() + timeout
        with self._cv:
            while not self._pending:
                if self._closed or self._client._conn.closed:
                    raise errors.ConnectionClosed("the connection to kst was closed", reason="closed")
                wait = None if deadline is None else deadline - time.monotonic()
                if wait is not None and wait <= 0:
                    return None
                self._cv.wait(wait if wait is not None else 0.5)
            return self._take()

    def poll(self) -> List[Event]:
        """The events that have arrived, without waiting (an empty list if none)."""
        with self._cv:
            out = []
            while self._pending:
                out.append(self._take())
            return out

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
            self._live.change(-int(self._data), -int(self._ui))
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

    def _want(self, data: bool, ui: bool) -> None:
        """Changes what this watcher asks for."""
        dd = int(bool(data)) - int(self._data)
        du = int(bool(ui)) - int(self._ui)
        self._data, self._ui = bool(data), bool(ui)
        if dd or du:
            self._live.change(dd, du)

    def _push(self, ev: Event) -> None:
        if (ev.kind == "data" and not self._data) or (ev.kind == "ui" and not self._ui):
            return
        with self._cv:
            old = self._pending.get(ev.kind)
            if old is not None:
                ev.reset = ev.reset or old.reset
            self._pending[ev.kind] = ev
            self._cv.notify_all()

    def _take(self) -> Event:
        for kind in KINDS:
            if kind in self._pending:
                return self._pending.pop(kind)
        raise AssertionError("nothing pending")   # pragma: no cover

    def _wake(self) -> None:
        with self._cv:
            self._cv.notify_all()


# callbacks ----------------------------------------------------------------------

def add_handler(client: "Client", kind: str, fn: Callable[[Event], None]) -> None:
    if kind not in ("data", "ui", "reset"):
        raise errors.PykstError(f"no event {kind!r}: use 'data', 'ui' or 'reset'")
    live = client._live_state()
    live.handlers[kind].append(fn)
    data = bool(live.handlers["data"] or live.handlers["reset"])
    ui = bool(live.handlers["ui"])
    if live.dispatch_watcher is None:
        live.dispatch_watcher = Watcher(client, data=data, ui=ui)
        live.dispatcher = threading.Thread(target=_dispatch, args=(live,), name="pykst callbacks",
                                           daemon=True)
        live.dispatcher.start()
    else:
        live.dispatch_watcher._want(data, ui)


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
        targets = (live.handlers["reset"] if ev.reset else []) + live.handlers.get(ev.kind, [])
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
