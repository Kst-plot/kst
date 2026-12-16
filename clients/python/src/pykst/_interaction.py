"""Interaction (protocol section 12): actions in kst's menus and toolbar, and the user's
clicks and zooms as events.

kst sends these to the client as they happen:

- ``action.triggered``: the user chose one of the client's actions;
- ``view.clicked``: a left click in a plot (once :meth:`Client.watch` or ``@k.on("click")``
  asked for clicks);
- ``view.range_changed``: plots were zoomed (by the user, a script or a tied plot;
  not autoscaling that follows new data).

Unlike the ``data``/``ui`` notifications, action and click events are queued, never
merged: each one is delivered. Range events are merged per plot (the latest ranges win).
"""

from __future__ import annotations

import os
import re
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any, Callable, Dict, List, Optional, Tuple

import numpy as np

from . import errors
from ._transport import decode_float

if TYPE_CHECKING:   # pragma: no cover
    from .client import Client, KstObject

#: Where an action can be offered.
WHERE = ("plot", "curve", "image", "toolbar", "menu")


def _range(value: Any) -> Optional[Tuple[float, float]]:
    if value is None:
        return None
    return (decode_float(value[0]), decode_float(value[1]))


@dataclass
class ActionEvent:
    """The user chose one of this client's actions.

    Attributes:
        action: the :class:`Action` (``None`` if it was removed since).
        id: the action's id.
        plot: the plot it acts on: the one whose context menu it was chosen from; for the
            toolbar and the Scripts menu, the plot under the mouse, else the plot last clicked
            or zoomed on the current tab, else ``None``.
        curve: for ``where="curve"``, the curve it acts on.
        image: for ``where="image"``, the image it acts on.
        x_range, y_range: what the plot shows, ``(min, max)``.
        point: where the menu was opened, in data coordinates (context menus only).
        checked: for a checkable action, its new state; else ``None``.
        tab: the tab's index.
        stale: the session was replaced (New Session, a .kst file opened) since the event was
            sent; its objects are ``None``.
        dropped: events kst dropped before this one, because the script did not read them.
    """

    action: Optional["Action"]
    id: str
    plot: Optional["KstObject"] = None
    curve: Optional["KstObject"] = None
    image: Optional["KstObject"] = None
    x_range: Optional[Tuple[float, float]] = None
    y_range: Optional[Tuple[float, float]] = None
    point: Optional[Tuple[float, float]] = None
    checked: Optional[bool] = None
    tab: Optional[int] = None
    generation: int = 0
    stale: bool = False
    dropped: int = 0
    kind: str = field(default="action", init=False)


@dataclass
class ImageHit:
    """The element of an image a click hit."""

    image: Optional["KstObject"]
    matrix: Optional["KstObject"]
    index: Tuple[int, int]   # (column, row) in the matrix
    value: float


@dataclass
class ClickEvent:
    """A left click (without a drag) in a plot.

    Attributes:
        plot: the plot.
        point: where, in data coordinates ``(x, y)``.
        pixel: where, in pixels from the top left of the plot's data area.
        modifiers: the keys held: some of ``"shift"``, ``"ctrl"``, ``"alt"``, ``"meta"``.
        curve: the curve nearest the click, if one is within a few pixels; else ``None``.
        image: an :class:`ImageHit` if the click was on an image; else ``None``.
        tab, generation, stale, dropped: as for :class:`ActionEvent`.
    """

    plot: Optional["KstObject"]
    point: Tuple[float, float]
    pixel: Tuple[int, int]
    modifiers: List[str]
    curve: Optional["KstObject"] = None
    image: Optional[ImageHit] = None
    tab: Optional[int] = None
    generation: int = 0
    stale: bool = False
    dropped: int = 0
    kind: str = field(default="click", init=False)


@dataclass
class RangeEvent:
    """A plot was zoomed: what it shows now.

    One event per plot; zooms close together are merged (the latest ranges win).

    Attributes:
        plot: the plot.
        x_range, y_range: what it shows, ``(min, max)``.
        x_zoom_mode, y_zoom_mode: e.g. ``"fixed"`` or ``"auto"``.
        tab, generation, stale: as for :class:`ActionEvent`.
    """

    plot: Optional["KstObject"]
    x_range: Tuple[float, float]
    y_range: Tuple[float, float]
    x_zoom_mode: str = ""
    y_zoom_mode: str = ""
    tab: Optional[int] = None
    generation: int = 0
    stale: bool = False
    dropped: int = 0
    kind: str = field(default="range", init=False)


class Action:
    """An entry this client added to kst's menus or toolbar (:meth:`Client.action`).

    Use it as a decorator to run a function when the user chooses it::

        @k.action("Fit Lorentzian", where="curve")
        def fit(ev): ...

        run = k.action("Start run", where="toolbar", checkable=True)
        @run.triggered
        def toggle(ev): ...

    Setting :attr:`text`, :attr:`tooltip`, :attr:`enabled`, :attr:`checked` or :attr:`icon`
    changes it in kst. It goes away with :meth:`remove`, or when the client disconnects.
    """

    def __init__(self, client: "Client", id: str, text: str, where: str, tooltip: Optional[str],
                 checkable: bool, checked: bool, enabled: bool, icon: Any):
        self._client = client
        self.id = id
        self.where = where
        self.checkable = checkable
        self._text = text
        self._tooltip = tooltip
        self._checked = checked
        self._enabled = enabled
        self._icon = icon
        self._handlers: List[Callable[[ActionEvent], None]] = []
        self.removed = False

    def __repr__(self) -> str:
        return f"<Action {self.id!r} {self._text!r} ({self.where})>"

    def __call__(self, fn: Callable[[ActionEvent], None]) -> Callable[[ActionEvent], None]:
        return self.triggered(fn)

    def triggered(self, fn: Callable[[ActionEvent], None]) -> Callable[[ActionEvent], None]:
        """Decorator: calls ``fn(event)`` (an :class:`ActionEvent`) each time the user chooses
        the action, in pykst's callback thread (see :meth:`Client.on`); an ``async def`` one on
        the event loop running when it was registered."""
        from ._live import add_action_handler, as_callback
        self._handlers.append(as_callback(fn))
        add_action_handler(self._client)
        return fn

    def _set(self, **props: Any) -> None:
        if self.removed:
            raise errors.PykstError(f"the action {self.id!r} was removed")
        params: Dict[str, Any] = {"id": self.id}
        params.update(props)
        self._client._conn.request("action.set", params)

    @property
    def text(self) -> str:
        return self._text

    @text.setter
    def text(self, value: str) -> None:
        self._set(text=value)
        self._text = value

    @property
    def tooltip(self) -> Optional[str]:
        return self._tooltip

    @tooltip.setter
    def tooltip(self, value: Optional[str]) -> None:
        self._set(tooltip=value or "")
        self._tooltip = value

    @property
    def enabled(self) -> bool:
        return self._enabled

    @enabled.setter
    def enabled(self, value: bool) -> None:
        self._set(enabled=bool(value))
        self._enabled = bool(value)

    @property
    def checked(self) -> bool:
        """For a checkable action, whether it is checked (also when the user changed it)."""
        return self._checked

    @checked.setter
    def checked(self, value: bool) -> None:
        self._set(checked=bool(value))
        self._checked = bool(value)

    @property
    def icon(self) -> Any:
        return self._icon

    @icon.setter
    def icon(self, value: Any) -> None:
        self._set(icon=_encode_icon(value))
        self._icon = value

    def remove(self) -> None:
        """Takes the action out of kst's menus and toolbar."""
        if self.removed:
            return
        self.removed = True
        self._client._actions.pop(self.id, None)
        if not self._client._conn.closed:
            self._client._conn.request("action.remove", {"id": self.id})


MaxIconBytes = 1 << 20


def _encode_icon(icon: Any) -> Any:
    """A theme icon name (str), or an image: a path (``os.PathLike``) or its bytes."""
    if icon is None:
        return None
    if isinstance(icon, os.PathLike):
        with open(icon, "rb") as f:
            icon = f.read()
    if isinstance(icon, (bytes, bytearray, memoryview)):
        data = bytes(icon)
        if len(data) > MaxIconBytes:
            raise errors.PykstError(f"an icon image may have at most {MaxIconBytes} bytes, not {len(data)}")
        return np.frombuffer(data, dtype=np.uint8)
    if isinstance(icon, str):
        return icon
    raise errors.PykstError("icon: a theme icon name (str), a path (pathlib.Path) or image bytes")


def _make_id(client: "Client", text: str) -> str:
    base = re.sub(r"[^a-z0-9]+", "_", text.replace("&", "").lower()).strip("_") or "action"
    id_ = base
    n = 2
    while id_ in client._actions:
        id_ = f"{base}_{n}"
        n += 1
    return id_


def add_action(client: "Client", text: str, where: str = "plot", *, id: Optional[str] = None,
               tooltip: Optional[str] = None, checkable: bool = False, checked: bool = False,
               enabled: bool = True, icon: Any = None) -> Action:
    if where not in WHERE:
        raise errors.PykstError(f"where: one of {', '.join(WHERE)}, not {where!r}")
    if id is None:
        id = _make_id(client, text)
    params: Dict[str, Any] = {"id": id, "text": text, "where": where}
    if tooltip:
        params["tooltip"] = tooltip
    if checkable:
        params["checkable"] = True
        params["checked"] = bool(checked)
    if not enabled:
        params["enabled"] = False
    if icon is not None:
        params["icon"] = _encode_icon(icon)
    # Registered before kst can send an event for it; the live state follows checked.
    client._live_state()
    action = Action(client, id, text, where, tooltip, checkable, bool(checked), enabled, icon)
    old = client._actions.get(id)
    client._actions[id] = action
    try:
        client._conn.request("action.add", params)
    except BaseException:
        if old is None:
            client._actions.pop(id, None)
        else:
            client._actions[id] = old
        raise
    return action


def list_actions(client: "Client") -> List[dict]:
    """The client's actions as kst has them (``action.list``)."""
    return client._conn.request("action.list")["actions"]


# events ---------------------------------------------------------------------------------

def make_events(client: "Client", method: str, params: dict, current_generation: Optional[int]) -> list:
    """The events of one message from kst, with handles turned into objects.

    Runs in the thread that hands them to the script (it may ask kst for object types).
    """
    generation = int(params.get("generation", 0))
    stale = current_generation is not None and generation != current_generation
    dropped = int(params.get("dropped", 0))

    def obj(handle: Any) -> Optional["KstObject"]:
        if stale or not handle:
            return None
        try:
            return client._wrap(handle)
        except errors.NoSuchObject:
            return None

    if method == "action.triggered":
        id_ = params.get("id", "")
        checked = params.get("checked")
        action = client._actions.get(id_)
        if action is not None and checked is not None:
            action._checked = bool(checked)
        return [ActionEvent(action=action, id=id_, plot=obj(params.get("plot")), curve=obj(params.get("curve")),
                            image=obj(params.get("image")), x_range=_range(params.get("x_range")),
                            y_range=_range(params.get("y_range")), point=_range(params.get("point")),
                            checked=checked, tab=params.get("tab"), generation=generation, stale=stale,
                            dropped=dropped)]
    if method == "view.clicked":
        hit = None
        im = params.get("image")
        if im:
            idx = im.get("index") or (0, 0)
            hit = ImageHit(image=obj(im.get("handle")), matrix=obj(im.get("matrix")),
                           index=(int(idx[0]), int(idx[1])), value=decode_float(im.get("value")))
        pixel = params.get("pixel") or (0, 0)
        return [ClickEvent(plot=obj(params.get("plot")), point=_range(params.get("point")) or (0.0, 0.0),
                           pixel=(int(pixel[0]), int(pixel[1])), modifiers=list(params.get("modifiers") or []),
                           curve=obj(params.get("curve")), image=hit, tab=params.get("tab"),
                           generation=generation, stale=stale, dropped=dropped)]
    if method == "view.range_changed":
        out = []
        for p in params.get("plots") or []:
            out.append(RangeEvent(plot=obj(p.get("plot")), x_range=_range(p.get("x_range")),
                                  y_range=_range(p.get("y_range")), x_zoom_mode=p.get("x_zoom_mode", ""),
                                  y_zoom_mode=p.get("y_zoom_mode", ""), tab=p.get("tab"),
                                  generation=generation, stale=stale, dropped=dropped))
            dropped = 0
        return out
    return []
