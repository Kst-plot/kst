"""Pictures of kst's view for Jupyter (ipc_protocol.md, 13.8.4).

A notebook cell that ends in a plot (or any view item) shows a PNG of it,
drawn by kst: ``_repr_png_`` exports the item. ``Client.snapshot`` does the
same for a whole tab. These are still pictures: re-run the cell to refresh;
kst's own window stays the live view.
"""

from __future__ import annotations

import os
from typing import TYPE_CHECKING, Optional, Sequence

if TYPE_CHECKING:   # pragma: no cover
    from .client import Client, KstObject


def display_size() -> tuple:
    from . import display_size as size
    return (float(size[0]), float(size[1]))


def view_item_png(item: "KstObject") -> Optional[bytes]:
    """``_repr_png_`` of view items: the item drawn by kst at :data:`pykst.display_size`."""
    try:
        data = item._client.export(format="png", item=item, size=display_size())
    except Exception:   # a picture is a nicety: never break the notebook's repr
        return None
    return data if isinstance(data, bytes) else None


class Snapshot:
    """A picture of a tab, drawn by kst (:meth:`pykst.Client.snapshot`).

    Shown inline when a notebook cell ends in it.
    """

    def __init__(self, png: bytes, tab: Optional[int]):
        #: The PNG file's bytes.
        self.png = png
        #: The tab it shows (``None``: the current one).
        self.tab = tab

    def save(self, path: "str | os.PathLike") -> None:
        """Writes the PNG to a file."""
        with open(path, "wb") as f:
            f.write(self.png)

    def _repr_png_(self) -> bytes:
        return self.png

    def __repr__(self) -> str:
        return f"<pykst.Snapshot of tab {self.tab if self.tab is not None else '(current)'}, {len(self.png)} bytes>"


def snapshot(client: "Client", tab: Optional[int] = None, size: Optional[Sequence[float]] = None) -> Snapshot:
    png = client.export(format="png", tabs=tab, size=size if size is not None else display_size())
    if isinstance(png, list):
        png = png[0]
    return Snapshot(png, tab)
