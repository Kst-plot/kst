"""Conditions over time, worked out from a data vector's frames.

kst says when there is new data (:meth:`pykst.Client.watch`); these helpers
read the frames that came in since they last looked (:class:`pykst.FrameReader`)
and keep their state between reads, so the answer does not depend on how
often the script checks::

    over = pykst.conditions.sustained(lambda i: i > 15, i_rw, seconds=2.0, time=t)
    for ev in k.watch():
        for episode in over.update():
            k.notify(f"i_rw above 15 A for {episode.duration:.1f} s", level="error")
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import TYPE_CHECKING, Callable, List, Optional

import numpy as np

from . import errors
from ._live import FrameReader

if TYPE_CHECKING:   # pragma: no cover
    from .client import KstObject


@dataclass
class Episode:
    """A time during which a condition held.

    ``start`` and ``end`` are times (with ``time=``), else sample numbers counted
    from the reader's first frame; ``end`` is the latest sample seen so far.
    """

    start: float
    end: float

    @property
    def duration(self) -> float:
        return self.end - self.start


class Sustained:
    """A condition that has held for at least a given time (see :func:`sustained`)."""

    def __init__(self, cond: Callable[[np.ndarray], np.ndarray], data: "KstObject", *,
                 seconds: Optional[float] = None, samples: Optional[int] = None,
                 time: Optional["KstObject"] = None, new_only: bool = True):
        if (seconds is None) == (samples is None):
            raise errors.PykstError("sustained: give either seconds (with time=) or samples")
        if seconds is not None and time is None:
            raise errors.PykstError("sustained: seconds needs time=, a vector of the times of the samples")
        self.cond = cond
        self.min_length = float(seconds if seconds is not None else samples)
        # With samples, a run from sample a to sample b holds b - a + 1 samples.
        self._extra = 0.0 if seconds is not None else 1.0
        self._data = data.reader(new_only=new_only)
        self._time = time.reader(new_only=new_only) if time is not None else None
        self._count = 0            # samples seen, for sample numbers
        self._start: Optional[float] = None   # start of the current run of True
        self._reported = False
        #: Frames lost because the vector moved past them before they were read; the run in
        #: progress, if any, is forgotten then.
        self.missed = 0
        #: Whether the condition holds at the latest sample.
        self.active = False

    def update(self) -> List[Episode]:
        """Reads the new frames; returns the episodes that reached the minimum length in them
        (each episode is returned once, when it does)."""
        values = np.asarray(self._data.read())
        if self._time is not None:
            times = np.asarray(self._time.read(), dtype=np.float64)
            if len(times) != len(values):
                raise errors.PykstError("sustained: the time vector must have one sample per data sample")
        else:
            times = np.arange(self._count, self._count + len(values), dtype=np.float64)
        self._count += len(values)
        self.missed = self._data.missed
        if self.missed:
            self._start = None
            self._reported = False
        found: List[Episode] = []
        if len(values) == 0:
            return found
        truth = np.asarray(self.cond(values), dtype=bool)
        if truth.shape != values.shape:
            truth = np.array([bool(self.cond(v)) for v in values])
        for ok, t in zip(truth, times):
            if ok:
                if self._start is None:
                    self._start = float(t)
                    self._reported = False
                if not self._reported and float(t) - self._start + self._extra >= self.min_length:
                    found.append(Episode(self._start, float(t)))
                    self._reported = True
            else:
                self._start = None
                self._reported = False
        self.active = bool(truth[-1])
        return found


def sustained(cond: Callable, data: "KstObject", *, seconds: Optional[float] = None,
              samples: Optional[int] = None, time: Optional["KstObject"] = None,
              new_only: bool = True) -> Sustained:
    """Watches for ``cond`` holding for at least ``seconds`` (measured with the vector
    ``time``, read over the same frames as ``data``) or ``samples`` samples in a row.

    Args:
        cond: takes a NumPy array of values, returns an array of booleans (``lambda v: v > 15``).
        data: a data vector.
        seconds: minimum duration, with ``time``.
        samples: minimum number of samples, instead of seconds.
        time: a data vector of the same data source giving each sample's time.
        new_only: look only at frames that arrive from now on (default); else start with
            what the vector holds now.

    Call :meth:`Sustained.update` when there is new data (on each ``data`` event, or on a timer).
    """
    return Sustained(cond, data, seconds=seconds, samples=samples, time=time, new_only=new_only)
