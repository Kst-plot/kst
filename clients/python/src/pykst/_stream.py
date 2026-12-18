"""Streaming data into kst: IPC data sources (devel-docs/ipc_protocol.md, section 11).

A producer opens a source ``IPC:<name>`` with a fixed frame layout, then sends
groups of complete frames. kst shows it as a data source like a growing file::

    s = k.stream("sim1", fields=[pykst.field("t", quantity="Time", units="s"),
                                  pykst.field("x", spf=10, dtype="f4", units="m")],
                 scalars={"gain": 2.5}, buffer_frames=1_000_000)
    s.append(t=t, x=x)          # NumPy arrays: N frames of every field
    s.close()                   # the data stays in kst
"""

from __future__ import annotations

import collections
from typing import Any, Callable, Dict, List, Mapping, Optional, Sequence, Union

import numpy as np

from . import errors
from ._transport import Connection

IN_FLIGHT = 8                 # appends sent but not yet answered, at most
SPLIT_BYTES = 16 << 20        # a bigger group is sent as several appends of whole frames
DTYPES = ("f8", "f4", "i8", "i4", "i2", "i1", "u8", "u4", "u2", "u1")


def field(name: str, *, spf: int = 1, dtype: str = "f8", quantity: Optional[str] = None,
          units: Optional[str] = None) -> Dict[str, Any]:
    """A vector field of a stream: ``spf`` samples per frame, kept as ``dtype``
    (``"f8"``, ``"f4"``, ``"i8"`` ... ``"u1"``). ``quantity`` and ``units`` make labels
    such as ``Position [m]``."""
    f: Dict[str, Any] = {"name": name, "spf": spf, "dtype": dtype}
    if quantity is not None:
        f["quantity"] = quantity
    if units is not None:
        f["units"] = units
    return f


def matrix_field(name: str, *, dtype: str = "f8", x_min: float = 0.0, y_min: float = 0.0,
                 x_step: float = 1.0, y_step: float = 1.0, quantity: Optional[str] = None,
                 units: Optional[str] = None, x_quantity: Optional[str] = None, x_units: Optional[str] = None,
                 y_quantity: Optional[str] = None, y_units: Optional[str] = None) -> Dict[str, Any]:
    """A matrix field of a stream: one matrix per frame, of any size, kept as ``dtype``.
    ``x_min``, ``y_min`` place pixel (0, 0); ``x_step``, ``y_step`` are the pixel size.
    ``quantity`` and ``units`` are those of the values; ``x_``/``y_`` ones of the axes."""
    f: Dict[str, Any] = {"name": name, "matrix": True, "dtype": dtype, "x_min": x_min, "y_min": y_min,
                         "x_step": x_step, "y_step": y_step}
    for k, v in (("quantity", quantity), ("units", units), ("x_quantity", x_quantity), ("x_units", x_units),
                 ("y_quantity", y_quantity), ("y_units", y_units)):
        if v is not None:
            f[k] = v
    return f


def _normalize(f: Union[str, Mapping[str, Any]]) -> Dict[str, Any]:
    if isinstance(f, str):
        return field(f)
    d = dict(f)
    if "name" not in d:
        raise ValueError(f"a stream field needs a name: {f!r}")
    d.setdefault("dtype", "f8")
    if d["dtype"] not in DTYPES:
        raise ValueError(f"field {d['name']!r}: dtype {d['dtype']!r} is not one of {', '.join(DTYPES)}")
    if not d.get("matrix"):
        d.setdefault("spf", 1)
    return d


class Stream:
    """A producer of an IPC data source ``IPC:<name>``, on a connection of its own to kst.

    Made by :meth:`pykst.Client.stream`. Use it as a context manager, or call
    :meth:`close`; the data stays in kst either way.
    """

    def __init__(self, path: Union[str, Callable[[], str]], name: str,
                 fields: Sequence[Union[str, Mapping[str, Any]]],
                 scalars: Optional[Mapping[str, float]] = None, strings: Optional[Mapping[str, str]] = None,
                 buffer_frames: Optional[int] = None, buffer_bytes: Optional[int] = None):
        if buffer_frames is not None and buffer_bytes is not None:
            raise ValueError("give buffer_frames or buffer_bytes, not both")
        self._fields = [_normalize(f) for f in fields]
        if not self._fields:
            raise ValueError("a stream needs at least one field")
        self._by_name = {f["name"]: f for f in self._fields}
        params: Dict[str, Any] = {"name": name, "fields": self._fields}
        if scalars:
            params["scalars"] = dict(scalars)
        if strings:
            params["strings"] = dict(strings)
        if buffer_frames is not None:
            params["buffer"] = {"frames": int(buffer_frames)}
        elif buffer_bytes is not None:
            params["buffer"] = {"bytes": int(buffer_bytes)}
        self._path = path
        self._params = params
        self._name = name
        self._open()

    def _open(self) -> None:
        from . import __version__
        path = self._path() if callable(self._path) else self._path
        self._conn = Connection(path, "pykst stream", __version__)
        try:
            r = self._conn.request("stream.open", self._params)
        except BaseException:
            self._conn.close()
            raise
        self._run: int = r["run"]
        self._data_source: str = r["data_source"]
        self._buffer: Dict[str, Optional[int]] = r["buffer"]
        self._frame_count = 0
        self._in_flight: collections.deque = collections.deque()
        self._error: Optional[BaseException] = None
        self._closed = False

    def reopen(self) -> None:
        """Opens the source again, with the same fields and options, on a new connection: after
        kst restarted (see :meth:`pykst.Client.reconnect`), or after :meth:`close`. This starts
        a new run: frames count from 0 again, and what was not yet sent is dropped."""
        if not self._closed:
            self._closed = True
            self._conn.close()
        self._open()

    # facts --------------------------------------------------------------------

    @property
    def name(self) -> str:
        """``<name>`` of ``IPC:<name>``."""
        return self._name

    @property
    def data_source(self) -> str:
        """Handle of the session's ``IPC:<name>`` data source when the stream was opened."""
        return self._data_source

    @property
    def run(self) -> int:
        """The run this producer started (grows each time the source is opened)."""
        return self._run

    @property
    def buffer(self) -> Dict[str, Optional[int]]:
        """The buffer size kst reported: ``{"frames": n or None, "bytes": n or None}``."""
        return dict(self._buffer)

    @property
    def frame_count(self) -> int:
        """Frames kst had received at the last answer taken in (see :meth:`flush`)."""
        self._take_answers()
        return self._frame_count

    @property
    def fields(self) -> List[Dict[str, Any]]:
        return [dict(f) for f in self._fields]

    # sending ------------------------------------------------------------------

    def append(self, data: Optional[Mapping[str, Any]] = None, /, **arrays: Any) -> None:
        """Appends N complete frames: every field, as a NumPy array (or anything
        ``numpy.asarray`` takes). A vector field gets ``N * spf`` values; a matrix field
        an array of shape ``(N, height, width)``, or a list of N 2-d arrays when their
        sizes differ. Values are converted to the field's dtype. Field names that are
        not Python identifiers go in ``data``.

        Does not wait for kst's answer: up to 8 appends are in flight, and an error from
        an earlier one is raised by a later call or by :meth:`flush`. Blocks while kst
        cannot keep up.
        """
        if self._closed:
            raise errors.PykstError(f"stream {self._name!r} is closed")
        self._raise_pending()
        given: Dict[str, Any] = dict(data or {})
        given.update(arrays)
        unknown = sorted(set(given) - set(self._by_name))
        if unknown:
            raise ValueError(f"stream {self._name!r} has no field {', '.join(map(repr, unknown))}")
        missing = [f["name"] for f in self._fields if f["name"] not in given]
        if missing:
            raise ValueError(f"every field is needed in every frame; missing {', '.join(map(repr, missing))}")
        parts: Dict[str, Any] = {}
        frames: Optional[int] = None
        for f in self._fields:
            name, dtype = f["name"], np.dtype("<" + f["dtype"])
            value = given[name]
            if f.get("matrix"):
                if isinstance(value, (list, tuple)):
                    ms = [np.ascontiguousarray(m, dtype=dtype) for m in value]
                    if any(m.ndim != 2 for m in ms):
                        raise ValueError(f"{name!r}: each matrix must be 2-d")
                    n = len(ms)
                else:
                    a = np.ascontiguousarray(value, dtype=dtype)
                    if a.ndim == 2:
                        a = a[np.newaxis]
                    if a.ndim != 3:
                        raise ValueError(f"{name!r}: a matrix field takes shape (N, height, width) or a list of 2-d arrays")
                    ms = list(a)
                    n = a.shape[0]
                parts[name] = ms
            else:
                a = np.ascontiguousarray(value, dtype=dtype).reshape(-1)
                spf = f["spf"]
                if a.size % spf:
                    raise ValueError(f"{name!r}: {a.size} values are not whole frames of {spf}")
                n = a.size // spf
                parts[name] = a
            if frames is None:
                frames = n
            elif n != frames:
                raise ValueError(f"fields disagree on the number of frames ({frames} and {n} for {name!r})")
        if not frames:
            raise ValueError("an append needs at least one frame")
        # Whole frames, at most SPLIT_BYTES per append.
        sizes = np.zeros(frames, dtype=np.int64)
        for f in self._fields:
            p = parts[f["name"]]
            if f.get("matrix"):
                sizes += np.fromiter((m.nbytes for m in p), dtype=np.int64, count=frames)
            else:
                sizes += f["spf"] * p.itemsize
        ends = np.cumsum(sizes)
        start = 0
        while start < frames:
            base = ends[start - 1] if start else 0
            stop = int(np.searchsorted(ends, base + SPLIT_BYTES, side="right"))
            stop = max(stop, start + 1)
            self._send(parts, start, min(stop, frames))
            start = stop

    def _send(self, parts: Dict[str, Any], start: int, stop: int) -> None:
        data: Dict[str, Any] = {}
        for f in self._fields:
            p = parts[f["name"]]
            if f.get("matrix"):
                ms = p[start:stop]
                if all(m.shape == ms[0].shape for m in ms):
                    data[f["name"]] = np.stack(ms)
                else:
                    data[f["name"]] = ms
            else:
                spf = f["spf"]
                data[f["name"]] = p[start * spf:stop * spf]
        while len(self._in_flight) >= IN_FLIGHT:
            self._wait_oldest()
        rid = self._conn.send_request("stream.append",
                                      {"name": self._name, "frames": stop - start, "data": data})
        self._in_flight.append(rid)
        self._take_answers()

    # answers ------------------------------------------------------------------

    def _file(self, response: Any) -> None:
        if not isinstance(response, dict):
            return
        if "error" in response:
            if self._error is None:
                self._error = errors.error_from_response(response["error"])
        else:
            n = (response.get("result") or {}).get("frame_count")
            if isinstance(n, int):
                self._frame_count = max(self._frame_count, n)

    def _take_answers(self) -> None:
        while self._in_flight:
            response = self._conn.take_response(self._in_flight[0])
            if response is None:
                break
            self._in_flight.popleft()
            self._file(response)

    def _wait_oldest(self) -> None:
        rid = self._in_flight[0]
        try:
            response = self._conn.wait_response(rid, "stream.append")
        finally:
            if self._in_flight and self._in_flight[0] == rid:
                self._in_flight.popleft()
        self._file(response)

    def _raise_pending(self) -> None:
        self._take_answers()
        if self._error is not None:
            e, self._error = self._error, None
            raise e

    def flush(self) -> None:
        """Waits for the answers to every append sent; raises the first error among them."""
        while self._in_flight:
            self._wait_oldest()
        self._raise_pending()

    def close(self) -> None:
        """Sends what is pending, stops producing and closes the stream's connection.
        The data stays in kst."""
        if self._closed:
            return
        self._closed = True
        try:
            self.flush()
            self._conn.request("stream.close", {"name": self._name})
        finally:
            self._conn.close()

    def __enter__(self) -> "Stream":
        return self

    def __exit__(self, *exc: Any) -> None:
        if exc[0] is None:
            self.close()
        else:
            self._closed = True
            self._conn.close()

    def __repr__(self) -> str:
        return f"<pykst.Stream IPC:{self._name} run {self._run}>"

