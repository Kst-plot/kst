"""The wire protocol: framing, blobs, request ids, the reader thread, liveness.

See devel-docs/ipc_protocol.md. A frame is ``length:u32le json_length:u32le
json blobs``; messages are JSON-RPC 2.0 with named params. NumPy arrays in a
message travel as blobs (section 9) and come back as NumPy arrays. A background
thread reads every message, so responses (which may arrive out of order)
and events are separated from each other, and a thread waiting for a
response can ping kst to tell a busy kst from a dead one.
"""

from __future__ import annotations

import json
import logging
import math
import socket
import struct
import threading
import time
from typing import Any, Callable, Dict, List, Optional, Tuple

import numpy as np

from . import errors

log = logging.getLogger("pykst")

#: Protocol versions this client speaks, best first.
PROTOCOL_VERSIONS = ["0.7"]

# Section 7 of the spec: ping when a response is slow, give up when pings
# go unanswered.
FIRST_PING_AFTER = 2.0
PING_INTERVAL = 3.0
PING_TIMEOUT = 10.0
STATUS_LOG_INTERVAL = 30.0

_HEADER = struct.Struct("<II")
_BLOB_SIZE = struct.Struct("<Q")
MAX_FRAME = 1024 * 1024 * 1024

# dtypes kst takes as they are (section 9.2); others are converted.
_DTYPES = {"f8", "f4", "i8", "i4", "i2", "i1", "u8", "u4", "u2", "u1"}


def array_dtype(array: np.ndarray) -> np.dtype:
    """The little-endian dtype an array is sent as."""
    kind, size = array.dtype.kind, array.dtype.itemsize
    if f"{kind}{size}" in _DTYPES:
        return array.dtype.newbyteorder("<")
    if kind == "b":
        return np.dtype("u1")
    if kind == "f" and size < 4:
        return np.dtype("<f4")
    if kind in "fiu":
        return np.dtype("<f8")
    raise TypeError(f"kst cannot take an array of {array.dtype}")


def _blob_ref(array: np.ndarray, blobs: List[bytes]) -> Dict[str, Any]:
    data = np.ascontiguousarray(array, dtype=array_dtype(array))
    blobs.append(data.tobytes())
    return {"$blob": len(blobs) - 1, "dtype": data.dtype.str[1:], "shape": list(data.shape)}


def encode_frame(message: Any) -> bytes:
    """A frame for a message; NumPy arrays in it become blobs."""
    blobs: List[bytes] = []

    def default(value: Any) -> Any:
        if isinstance(value, np.ndarray):
            if value.ndim == 0:
                return value.item()
            return _blob_ref(value, blobs)
        if isinstance(value, np.generic):
            return value.item()
        if hasattr(value, "tolist"):
            return value.tolist()
        raise TypeError(f"cannot send {type(value).__name__} to kst")

    payload = json.dumps(message, separators=(",", ":"), ensure_ascii=False, allow_nan=False,
                         default=default).encode("utf-8")
    area = bytearray()
    for b in blobs:
        area += _BLOB_SIZE.pack(len(b))
        area += b
        area += bytes(-len(b) % 8)
    length = 4 + len(payload) + len(area)
    if length > MAX_FRAME:
        raise errors.PykstError(f"message too large for one frame ({length} bytes; the limit is 1 GiB)")
    return _HEADER.pack(length, len(payload)) + payload + bytes(area)


def decode_blobs(area: memoryview) -> List[memoryview]:
    """Splits a frame's blob area into blobs."""
    blobs = []
    pos = 0
    while pos < len(area):
        if len(area) - pos < 8:
            raise ValueError("trailing bytes after the last blob")
        (n,) = _BLOB_SIZE.unpack_from(area, pos)
        pos += 8
        if pos + n > len(area):
            raise ValueError("blob runs past the end of the frame")
        blobs.append(area[pos:pos + n])
        pos += n + (-n % 8)
    return blobs


def resolve_blobs(value: Any, blobs: List[memoryview]) -> Any:
    """Replaces blob references in a decoded message by NumPy arrays (own copies, writable)."""
    if isinstance(value, dict):
        if "$blob" in value and "dtype" in value and "shape" in value:
            data = blobs[value["$blob"]]
            array = np.frombuffer(bytearray(data), dtype="<" + value["dtype"])
            return array.reshape(value["shape"]).astype(array.dtype.newbyteorder("="), copy=False)
        return {k: resolve_blobs(v, blobs) for k, v in value.items()}
    if isinstance(value, list):
        return [resolve_blobs(v, blobs) for v in value]
    return value


class Connection:
    """One connection to a kst session, after a successful ``hello``.

    Thread-safe: several threads may make requests at once.
    """

    def __init__(self, path: str, client_name: str = "pykst", client_version: str = ""):
        self.path = path
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            sock.connect(path)
        except (FileNotFoundError, ConnectionRefusedError) as e:
            sock.close()
            raise errors.NotRunning(f"no kst session at {path}: {e.strerror}") from None
        except OSError as e:
            sock.close()
            raise errors.NotRunning(f"cannot connect to {path}: {e}") from None
        self._sock = sock
        self._send_lock = threading.Lock()
        self._cv = threading.Condition()
        self._next_id = 0
        self._waiting: Dict[Any, Any] = {}     # request id -> key its response is filed under
        self._responses: Dict[Any, Any] = {}   # key -> response (a dict, or a list for a batch)
        self._null_responses: List[dict] = []  # errors kst could not attach to a request
        self._closed = False
        self._closing_reason: Optional[str] = None
        self._event_handlers: List[Callable[[str, dict], None]] = []
        self._close_handlers: List[Callable[[], None]] = []
        self._reader = threading.Thread(target=self._read_loop, name="pykst reader", daemon=True)
        self._reader.start()
        try:
            self.hello = self.request("hello", {"protocol_versions": PROTOCOL_VERSIONS,
                                                "client": {"name": client_name,
                                                           "version": client_version,
                                                           "language": "python"}})
        except BaseException:
            self.close()
            raise
        self.protocol_version: str = self.hello["protocol_version"]

    # ------------------------------------------------------------------
    # public

    @property
    def closed(self) -> bool:
        return self._closed

    def new_id(self) -> int:
        with self._cv:
            self._next_id += 1
            return self._next_id

    def add_event_handler(self, handler: Callable[[str, dict], None]) -> None:
        """Calls ``handler(method, params)`` (in the reader thread) for each event."""
        self._event_handlers.append(handler)

    def add_close_handler(self, handler: Callable[[], None]) -> None:
        """Calls ``handler()`` (in the reader thread) once the connection has closed."""
        self._close_handlers.append(handler)
        if self._closed:
            handler()

    def request(self, method: str, params: Optional[dict] = None, timeout: Optional[float] = None) -> Any:
        """Sends a request and returns its result; raises :class:`errors.KstError` on error."""
        rid = self.new_id()
        message = {"jsonrpc": "2.0", "id": rid, "method": method}
        if params:
            message["params"] = params
        response = self._exchange(message, [rid], rid, timeout, method)
        if "error" in response:
            raise errors.error_from_response(response["error"])
        return response.get("result")

    def batch(self, messages: List[dict], timeout: Optional[float] = None) -> List[dict]:
        """Sends complete request messages (with ids) as one batch; returns the responses
        in the order of the requests that have an id."""
        ids = [m["id"] for m in messages if "id" in m]
        if not ids:
            self._send(messages)
            return []
        response = self._exchange(messages, ids, ids[0], timeout, "batch")
        if isinstance(response, dict):   # the whole batch was refused
            raise errors.error_from_response(response.get("error", {}))
        by_id = {r.get("id"): r for r in response}
        return [by_id.get(i, {"id": i, "error": {"code": -32603, "message": "no response",
                                                  "data": {"name": "internal"}}}) for i in ids]

    # Pipelining: several requests in flight, answers taken later (e.g. a stream's appends).

    def send_request(self, method: str, params: Optional[dict] = None) -> int:
        """Sends a request without waiting; returns its id. Take the answer with
        :meth:`take_response` or :meth:`wait_response` (each answer is taken once)."""
        rid = self.new_id()
        message = {"jsonrpc": "2.0", "id": rid, "method": method}
        if params:
            message["params"] = params
        with self._cv:
            self._waiting[rid] = rid
        try:
            self._send(message)
        except BaseException:
            self._forget([rid])
            raise
        return rid

    def take_response(self, rid: int) -> Optional[dict]:
        """The response to a request sent with :meth:`send_request`, if it has arrived; else ``None``."""
        with self._cv:
            if rid not in self._responses:
                return None
            self._waiting.pop(rid, None)
            return self._responses.pop(rid)

    def wait_response(self, rid: int, method: str = "request", timeout: Optional[float] = None) -> dict:
        """Waits for the response to a request sent with :meth:`send_request` (pinging a slow
        kst, as :meth:`request` does) and returns it, error or not."""
        return self._wait([rid], rid, timeout, method)

    def wait_closed(self, timeout: Optional[float] = None) -> bool:
        """Waits until the connection has closed; returns whether it has."""
        with self._cv:
            return self._cv.wait_for(lambda: self._closed, timeout)

    def notify(self, method: str, params: Optional[dict] = None) -> None:
        """Sends a request without id: kst sends no response."""
        message = {"jsonrpc": "2.0", "method": method}
        if params:
            message["params"] = params
        self._send(message)

    def close(self) -> None:
        if not self._closed:
            try:
                self._sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
        if self._reader is not threading.current_thread():
            self._reader.join(5)
        self._sock.close()

    # ------------------------------------------------------------------
    # sending and waiting

    def _send(self, message: Any) -> None:
        data = encode_frame(message)
        with self._send_lock:
            if self._closed:
                raise self._closed_error(False)
            try:
                self._sock.sendall(data)
            except OSError:
                # Let the reader take in what kst sent before it went away
                # (a session.closing event says it quit).
                self._reader.join(2)
                raise self._closed_error(False) from None

    def _closed_error(self, in_flight: bool) -> errors.ConnectionClosed:
        reason = self._closing_reason or "crash"
        what = "kst quit" if reason == "quit" else "the connection to kst was lost"
        return errors.ConnectionClosed(what + (" before answering" if in_flight else ""),
                                       reason=reason, outcome_unknown=in_flight)

    def _exchange(self, message: Any, ids: List[Any], key: Any, timeout: Optional[float], method: str) -> Any:
        with self._cv:
            for i in ids:
                self._waiting[i] = key
        try:
            self._send(message)
        except BaseException:
            self._forget(ids)
            raise
        return self._wait(ids, key, timeout, method)

    def _forget(self, ids: List[Any]) -> None:
        with self._cv:
            for i in ids:
                self._waiting.pop(i, None)

    def _wait(self, ids: List[Any], key: Any, timeout: Optional[float], method: str) -> Any:
        start = time.monotonic()
        deadline = None if timeout is None else start + timeout
        next_ping = start + FIRST_PING_AFTER
        ping_id = None
        ping_sent = 0.0
        last_status_log = None
        while True:
            send_ping = False
            with self._cv:
                while True:
                    if key in self._responses:
                        for i in ids:
                            self._waiting.pop(i, None)
                        if ping_id is not None:
                            self._waiting.pop(ping_id, None)
                            self._responses.pop(ping_id, None)
                        return self._responses.pop(key)
                    if self._null_responses:
                        # An error kst could not tie to an id (e.g. a batch refused
                        # before hello). Requests from one thread are answered in
                        # order, so it belongs to the oldest one waiting.
                        for i in ids:
                            self._waiting.pop(i, None)
                        return self._null_responses.pop(0)
                    if self._closed:
                        for i in ids:
                            self._waiting.pop(i, None)
                        raise self._closed_error(True)
                    now = time.monotonic()
                    if deadline is not None and now >= deadline:
                        break
                    if ping_id is not None and ping_id in self._responses:
                        status = self._responses.pop(ping_id).get("result", {})
                        self._waiting.pop(ping_id, None)
                        ping_id = None
                        next_ping = now + PING_INTERVAL
                        if last_status_log is None or now - last_status_log >= STATUS_LOG_INTERVAL:
                            last_status_log = now
                            self._log_status(method, now - start, status)
                    if ping_id is not None and now - ping_sent > PING_TIMEOUT:
                        for i in ids + [ping_id]:
                            self._waiting.pop(i, None)
                        raise errors.KstUnresponsive(
                            f"kst did not answer a ping for {PING_TIMEOUT:.0f} s while waiting for {method}")
                    if ping_id is None and now >= next_ping:
                        ping_id = self._next_id = self._next_id + 1
                        self._waiting[ping_id] = ping_id
                        ping_sent = now
                        send_ping = True
                        break
                    wake = [next_ping if ping_id is None else ping_sent + PING_TIMEOUT]
                    if deadline is not None:
                        wake.append(deadline)
                    self._cv.wait(max(0.0, min(wake) - now))
            if send_ping:
                try:
                    self._send({"jsonrpc": "2.0", "id": ping_id, "method": "ping"})
                except errors.ConnectionClosed:
                    pass   # noticed on the next round
                continue
            # timed out
            self._forget(ids)
            try:
                self.notify("cancel", {"ids": ids})
            except errors.ConnectionClosed:
                pass
            raise errors.Timeout(f"{method}: no response within {timeout} s")

    @staticmethod
    def _log_status(method: str, waited: float, status: dict) -> None:
        gui = status.get("gui", {})
        blocked = gui.get("blocked")
        running = gui.get("running")
        if blocked:
            what = f"blocked ({blocked.get('reason')}"
            if blocked.get("dialog"):
                what += f": {blocked['dialog']}"
            what += ")"
        elif running:
            what = f"running {running.get('method')} for {running.get('client_name') or 'a client'}"
        else:
            what = "busy"
        log.info("waiting %.0f s for %s: kst is %s; %d request(s) ahead",
                 waited, method, what, status.get("queue", {}).get("position", 0))

    # ------------------------------------------------------------------
    # reader thread

    def _read_loop(self) -> None:
        buf = bytearray()
        try:
            while True:
                try:
                    chunk = self._sock.recv(1 << 16)
                except OSError:
                    break
                if not chunk:
                    break
                buf += chunk
                while len(buf) >= 8:
                    length, json_length = _HEADER.unpack_from(buf)
                    if length < 4 or length > MAX_FRAME or json_length > length - 4:
                        return   # not kst; give up on this connection
                    if len(buf) < 4 + length:
                        break
                    payload = bytes(buf[8:8 + json_length])
                    area = bytes(buf[8 + json_length:4 + length])
                    del buf[:4 + length]
                    try:
                        message = json.loads(payload)
                        if area:
                            message = resolve_blobs(message, decode_blobs(memoryview(area)))
                    except (ValueError, IndexError, KeyError, TypeError):
                        continue
                    self._dispatch(message)
        finally:
            with self._cv:
                self._closed = True
                self._cv.notify_all()
            for handler in list(self._close_handlers):
                try:
                    handler()
                except Exception:
                    log.exception("pykst close handler failed")

    def _dispatch(self, message: Any) -> None:
        if isinstance(message, list):
            with self._cv:
                for m in message:
                    key = self._waiting.get(m.get("id")) if isinstance(m, dict) else None
                    if key is not None:
                        self._responses[key] = message
                        self._cv.notify_all()
                        break
            return
        if not isinstance(message, dict):
            return
        if "id" not in message:
            method = message.get("method", "")
            params = message.get("params") or {}
            if method == "session.closing":
                self._closing_reason = params.get("reason", "quit")
            for handler in list(self._event_handlers):
                try:
                    handler(method, params)
                except Exception:   # a handler's bug must not kill the reader
                    log.exception("pykst event handler failed")
            return
        rid = message["id"]
        with self._cv:
            if rid is None:
                self._null_responses.append(message)
            else:
                key = self._waiting.get(rid)
                if key is None:
                    return   # e.g. the answer to a request that timed out
                self._responses[key] = message
            self._cv.notify_all()


# ---------------------------------------------------------------------------
# values (section 4)

def encode_float(value: float) -> Any:
    value = float(value)
    if math.isnan(value):
        return "nan"
    if math.isinf(value):
        return "inf" if value > 0 else "-inf"
    return value


def decode_float(value: Any) -> Any:
    if isinstance(value, str):
        return {"nan": math.nan, "inf": math.inf, "-inf": -math.inf}.get(value, value)
    return float(value) if isinstance(value, (int, float)) and not isinstance(value, bool) else value
