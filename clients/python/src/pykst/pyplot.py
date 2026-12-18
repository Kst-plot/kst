"""A matplotlib-like interface to kst (ipc_protocol.md, section 13.8.5).

    import numpy as np
    import pykst.pyplot as plt

    x = np.linspace(0, 10, 1000)
    plt.subplot(2, 1, 1)
    plt.plot(x, np.sin(x), "r-", label="sin")
    plt.plot(x, np.cos(x), "b--", label="cos")
    plt.legend(); plt.grid(True); plt.title("waves")
    plt.subplot(2, 1, 2)
    plt.semilogy(x, np.exp(x), "k.")
    plt.xlabel("time (s)"); plt.ylim(1, 1e4)
    plt.savefig("waves.png")
    plt.show()

A thin layer over the full API: one implicit client (:func:`client`), a
current figure (a kst tab) and current axes (a :class:`pykst.Plot`). Anything
it does not cover is reached through :func:`gca` and the plot's properties.
NumPy data become editable vectors and matrices in kst; pykst vectors and
matrices are used as they are.
"""

from __future__ import annotations

from typing import Any, Dict, List, Optional, Sequence, Tuple, Union

import numpy as np

import pykst
from .client import KstObject

__all__ = ["client", "use", "figure", "subplot", "gca", "gcf", "plot", "semilogx", "semilogy", "loglog",
           "errorbar", "hist", "imshow", "text", "xlabel", "ylabel", "title", "xlim", "ylim", "xscale",
           "yscale", "grid", "legend", "clf", "savefig", "show"]

_client: Optional["pykst.Client"] = None
_axes: Dict[Tuple[int, int, int, int], "pykst.Plot"] = {}   # (tab, nrows, ncols, index) -> plot
_current: Dict[int, "pykst.Plot"] = {}                         # tab -> current plot

_COLORS = {"b": "blue", "g": "green", "r": "red", "c": "cyan", "m": "magenta", "y": "yellow",
           "k": "black", "w": "white"}
# marker -> (kst point_type, point_size), as the old pykstplot had them
_MARKERS = {".": (3, 3), ",": (13, 12), "o": (3, 10), "v": (9, 10), "^": (10, 10), "s": (6, 7),
            "*": (8, 9), "+": (7, 10), "x": (0, 9), "D": (12, 10), "d": (11, 10)}
_LINES = {"-": "solid", "--": "dash", ":": "dot", "-.": "dash_dot",
          "solid": "solid", "dashed": "dash", "dotted": "dot", "dashdot": "dash_dot"}
_CMAPS = {"gray": "grayscale", "grey": "grayscale", "Greys": "grayscale", "binary": "grayscale",
          "hot": "red_temperature", "jet": "spectrum", "rainbow": "spectrum", "nipy_spectral": "spectrum",
          "hsv": "spectrum_cyclical", "twilight": "spectrum_cyclical", "coolwarm": "hot_cold",
          "bwr": "hot_cold", "seismic": "hot_cold", "RdBu_r": "hot_cold"}


# the client, figures and axes -----------------------------------------------------------

def client() -> "pykst.Client":
    """The client pyplot uses: set by :func:`use`, else a connection to the kst running (the
    most recently used, if several are), else a kst started for it."""
    global _client
    if _client is None or not _client.connected:
        _client = pykst.connect(most_recent=True, start=True)
    return _client


def use(k: "pykst.Client") -> None:
    """Makes pyplot draw in this client's kst."""
    global _client
    _client = k
    _axes.clear()
    _current.clear()


def gcf() -> int:
    """The current figure: the index of kst's current tab."""
    return int(client().current_tab)


def figure() -> int:
    """A new figure: a new tab, made current. Returns its index."""
    return client().add_tab()


def subplot(*args: int) -> "pykst.Plot":
    """The plot at a place of a grid on the current tab, ``subplot(nrows, ncols, index)`` or
    ``subplot(211)`` (index counts from 1, along rows), created if needed; it becomes current."""
    if len(args) == 1:
        n = int(args[0])
        nrows, ncols, index = n // 100, (n // 10) % 10, n % 10
    elif len(args) == 3:
        nrows, ncols, index = (int(a) for a in args)
    else:
        raise TypeError("subplot(nrows, ncols, index) or subplot(NCI)")
    if not (nrows >= 1 and ncols >= 1 and 1 <= index <= nrows * ncols):
        raise ValueError(f"subplot: no place {index} in a {nrows} x {ncols} grid")
    tab = gcf()
    key = (tab, nrows, ncols, index)
    p = _axes.get(key)
    if p is None or not _exists(p):
        row, col = divmod(index - 1, ncols)
        # A blank title, not kst's automatic one (made from the curves' names): title() sets one.
        p = client().plot(tab=tab, pos=((col + 0.5) / ncols, (row + 0.5) / nrows), size=(1.0 / ncols, 1.0 / nrows),
                          title=" ")
        _axes[key] = p
    _current[tab] = p
    return p


def gca() -> "pykst.Plot":
    """The current plot of the current tab: the last one :func:`subplot` gave, else one filling
    the tab, made now."""
    tab = gcf()
    p = _current.get(tab)
    if p is None or not _exists(p):
        p = subplot(1, 1, 1)
    return p


def _exists(obj: KstObject) -> bool:
    try:
        obj.get("handle")
        return True
    except pykst.NoSuchObject:
        return False


# data -----------------------------------------------------------------------------------

def _vector(data: Any, name: str = "") -> KstObject:
    if isinstance(data, KstObject):
        return data
    values = np.asarray(data, dtype=np.float64).ravel()
    if name:
        return client().editable_vector(values=values, name=name)
    return client().editable_vector(values=values)


def _parse_fmt(fmt: str) -> Dict[str, Any]:
    style: Dict[str, Any] = {}
    rest = fmt
    for ls in ("--", "-.", "-", ":"):
        if ls in rest:
            style["linestyle"] = ls
            rest = rest.replace(ls, "", 1)
            break
    for ch in rest:
        if ch in _COLORS:
            style["color"] = _COLORS[ch]
        elif ch in _MARKERS:
            style["marker"] = ch
        else:
            raise ValueError(f"plot: cannot read the format {fmt!r} (at {ch!r})")
    return style


def _curve_props(style: Dict[str, Any]) -> Dict[str, Any]:
    """Curve properties for matplotlib-style arguments."""
    props: Dict[str, Any] = {}
    color = style.get("color", style.get("c"))
    if color is not None:
        props["color"] = _COLORS.get(color, color)
    lw = style.get("linewidth", style.get("lw"))
    if lw is not None:
        props["line_width"] = float(lw)
    marker = style.get("marker")
    ls = style.get("linestyle", style.get("ls"))
    if marker not in (None, "", "None"):
        if marker not in _MARKERS:
            raise ValueError(f"marker: one of {''.join(_MARKERS)}, not {marker!r}")
        props["has_points"] = True
        props["point_type"], props["point_size"] = _MARKERS[marker]
        props["has_lines"] = ls is not None and ls not in ("", " ", "None", "none")
    elif ls in ("", " ", "None", "none"):
        props["has_lines"] = False
    if ls not in (None, "", " ", "None", "none"):
        if ls not in _LINES:
            raise ValueError(f"linestyle: one of {', '.join(_LINES)}, not {ls!r}")
        props["line_style"] = _LINES[ls]
    ms = style.get("markersize", style.get("ms"))
    if ms is not None:
        props["point_size"] = float(ms)
    if style.get("label") is not None:
        props["name"] = str(style["label"])
    return props


def _split_args(args: Sequence[Any]) -> List[Tuple[Any, Any, str]]:
    """plot's positional arguments as (x, y, fmt) groups: ``y``, ``x, y``, ``x, y, fmt``, ..."""
    groups = []
    rest = list(args)
    while rest:
        first = rest.pop(0)
        if rest and not isinstance(rest[0], str):
            x, y = first, rest.pop(0)
        else:
            x, y = None, first
        fmt = rest.pop(0) if rest and isinstance(rest[0], str) else ""
        groups.append((x, y, fmt))
    return groups


def plot(*args: Any, **kwargs: Any) -> Union["pykst.Curve", List["pykst.Curve"]]:
    """Curves in the current plot: ``plot(y)``, ``plot(x, y)``, ``plot(x, y, fmt)``, and several
    groups at once. ``fmt`` as in matplotlib: a colour (``bgrcmykw``), a marker (``.,ov^s*+xDd``)
    and a line style (``-``, ``--``, ``:``, ``-.``); a marker alone draws points without lines.
    Keywords: ``color``, ``linewidth``/``lw``, ``marker``, ``markersize``/``ms``,
    ``linestyle``/``ls``, ``label`` (the name the legend shows). Returns the curve (a list for
    several groups)."""
    if not args:
        raise TypeError("plot needs data")
    k = client()
    p = gca()
    curves = []
    for x, y, fmt in _split_args(args):
        style = _parse_fmt(fmt)
        style.update(kwargs)
        yv = _vector(y, str(style.get("label") or "y"))
        if x is None:
            n = int(yv.length) if isinstance(y, KstObject) else int(np.asarray(y).size)
            xv = _vector(np.arange(n, dtype=np.float64), "index")
        else:
            xv = _vector(x, "x")
        c = k.curve(x=xv, y=yv, **_curve_props(style))
        p.add(object=c)
        curves.append(c)
    return curves[0] if len(curves) == 1 else curves


def semilogx(*args: Any, **kwargs: Any) -> Any:
    """:func:`plot` with a log x axis."""
    out = plot(*args, **kwargs)
    gca().x_log = True
    return out


def semilogy(*args: Any, **kwargs: Any) -> Any:
    """:func:`plot` with a log y axis."""
    out = plot(*args, **kwargs)
    gca().y_log = True
    return out


def loglog(*args: Any, **kwargs: Any) -> Any:
    """:func:`plot` with log axes."""
    out = plot(*args, **kwargs)
    p = gca()
    p.x_log = True
    p.y_log = True
    return out


def errorbar(x: Any, y: Any, yerr: Any = None, xerr: Any = None, fmt: str = "", **kwargs: Any) -> "pykst.Curve":
    """A curve with error bars; ``yerr``, ``xerr``: one value for all points, or one per point."""
    k = client()
    xv, yv = _vector(x, "x"), _vector(y, str(kwargs.get("label") or "y"))
    n = int(np.asarray(y).size) if not isinstance(y, KstObject) else int(yv.length)
    props = _curve_props({**_parse_fmt(fmt), **kwargs})

    def err(e: Any) -> KstObject:
        if isinstance(e, KstObject):
            return e
        return _vector(np.broadcast_to(np.asarray(e, dtype=np.float64), (n,)))
    # kst draws only the + side unless the - side is set; the same vector both ways is symmetric.
    if yerr is not None:
        props["y_error"] = props["y_minus_error"] = err(yerr)
    if xerr is not None:
        props["x_error"] = props["x_minus_error"] = err(xerr)
    c = k.curve(x=xv, y=yv, **props)
    gca().add(object=c)
    return c


def hist(data: Any, bins: int = 10, range: Optional[Tuple[float, float]] = None,
         **kwargs: Any) -> Tuple["pykst.Histogram", "pykst.Curve"]:
    """A histogram of the data in ``bins`` bins (over ``range``, default the data's), drawn as
    bars in the current plot. Returns the histogram and its curve."""
    k = client()
    args: Dict[str, Any] = {"vector": _vector(data), "num_bins": int(bins)}
    if range is not None:
        args["range"] = (float(range[0]), float(range[1]))
    h = k.histogram(**args)
    style = {"color": kwargs.pop("color", None) or "blue", **kwargs}
    props = _curve_props(style)
    props.update(has_bars=True, has_lines=False, has_points=False)
    c = k.curve(x=h.bins, y=h.counts, **props)
    gca().add(object=c)
    return h, c


def imshow(array: Any, cmap: Optional[str] = None, vmin: Optional[float] = None, vmax: Optional[float] = None,
           origin: str = "upper") -> "pykst.Image":
    """An image of a 2-D array (an editable matrix in kst) in the current plot. As in
    matplotlib, row 0 is at the top (``origin="upper"``); ``origin="lower"`` puts it at the
    bottom, as kst does. ``cmap``: a kst palette name (``grayscale``, ``spectrum``, ...; some
    matplotlib names are understood); ``vmin``, ``vmax``: the colour range."""
    k = client()
    if isinstance(array, KstObject):
        if origin != "lower":
            raise ValueError("a kst matrix is shown as kst stores it: pass origin='lower'")
        m = array
    else:
        a = np.asarray(array, dtype=np.float64)
        if a.ndim != 2:
            raise ValueError(f"imshow takes a 2-D array, not {a.ndim}-D")
        if origin not in ("upper", "lower"):
            raise ValueError("origin is 'upper' or 'lower'")
        m = k.editable_matrix(values=a[::-1] if origin == "upper" else a)
    props: Dict[str, Any] = {}
    if cmap is not None:
        props["palette"] = _CMAPS.get(cmap, cmap)
    if vmin is not None or vmax is not None:
        if vmin is None or vmax is None:
            raise ValueError("give both vmin and vmax")
        props["z_range"] = (float(vmin), float(vmax))
        props["z_auto"] = False
    im = k.image(matrix=m, **props)
    gca().add(object=im)
    return im


def text(x: float, y: float, s: str, **kwargs: Any) -> "pykst.Label":
    """A label in the current plot whose text starts at data coordinates ``(x, y)``, and stays
    there when the plot zooms. Keywords are label properties (``font_size``, ``font_color``, ...)."""
    k = client()
    k.wait_for_data()   # the plot's range follows its data at the next update
    return k.label(text=s, parent=gca(), data_pos=(float(x), float(y)), **kwargs)


# labels, ranges, decorations ---------------------------------------------------------------

def xlabel(s: str) -> None:
    """The current plot's x axis label."""
    gca().x_label = s


def ylabel(s: str) -> None:
    """The current plot's y axis label."""
    gca().y_label = s


def title(s: str) -> None:
    """The current plot's title."""
    gca().title = s or " "


def _lim(axis: str, args: Tuple[Any, ...]) -> Tuple[float, float]:
    p = gca()
    if not args:
        client().wait_for_data()
        return getattr(p, f"{axis}_range")
    lo, hi = args[0] if len(args) == 1 else args
    setattr(p, f"{axis}_range", (float(lo), float(hi)))
    return (float(lo), float(hi))


def xlim(*args: Any) -> Tuple[float, float]:
    """Fixes the x range (``xlim(lo, hi)`` or ``xlim((lo, hi))``); without arguments, the range shown."""
    return _lim("x", args)


def ylim(*args: Any) -> Tuple[float, float]:
    """Fixes the y range (``ylim(lo, hi)`` or ``ylim((lo, hi))``); without arguments, the range shown."""
    return _lim("y", args)


def _scale(axis: str, value: str) -> None:
    if value not in ("linear", "log"):
        raise ValueError(f"{axis}scale: 'linear' or 'log', not {value!r}")
    setattr(gca(), f"{axis}_log", value == "log")


def xscale(value: str) -> None:
    """``"linear"`` or ``"log"`` x axis."""
    _scale("x", value)


def yscale(value: str) -> None:
    """``"linear"`` or ``"log"`` y axis."""
    _scale("y", value)


def grid(on: bool = True) -> None:
    """Major grid lines on or off."""
    p = gca()
    p.x_major_grid = bool(on)
    p.y_major_grid = bool(on)


def legend() -> "pykst.Legend":
    """Shows the current plot's legend."""
    return client().legend(plot=gca())


def clf() -> None:
    """Deletes the current tab's plots and other view items."""
    k = client()
    tab = gcf()
    for item in k.objects(type="view_item", tab=tab):
        try:
            if item.parent is None:
                item.delete()
        except pykst.NoSuchObject:
            pass   # went with its parent
    for key in [key for key in _axes if key[0] == tab]:
        del _axes[key]
    _current.pop(tab, None)


def savefig(fname: Any, size: Optional[Sequence[float]] = None, format: Optional[str] = None) -> None:
    """Exports the current tab to a file (on kst's machine; format from the suffix).
    ``size``: ``(width, height)`` in pixels (points for pdf and svg)."""
    k = client()
    k.wait_for_data()
    k.export(fname, tabs=gcf(), size=size, format=format)


def show() -> None:
    """In Jupyter, shows the current figure inline (a picture drawn by kst); elsewhere nothing:
    kst's window already shows it."""
    try:
        from IPython import get_ipython
        from IPython.display import display
    except ImportError:
        return
    shell = get_ipython()
    if shell is None or not hasattr(shell, "kernel"):
        return
    k = client()
    k.wait_for_data()
    display(k.snapshot(tab=gcf()))
