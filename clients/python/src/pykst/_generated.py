"""The typed layer of pykst, generated from kst's ``describe``. Do not edit.

Regenerate with clients/python/tools/generate.py.
"""

# flake8: noqa
from __future__ import annotations

import os
from typing import Any, Dict, List, Literal, Optional, Tuple, Union

import numpy as np
from numpy.typing import ArrayLike

from . import client as _client
from .client import UNSET, KstObject

PROTOCOL_VERSION = "0.7"


class Object(KstObject):
    """Base of every kst object.

    Abstract: objects of its subtypes have it.
    """
    _type = "object"
    _schema = {"handle": {"kind": "string"}, "type": {"kind": "string"}, "name": {"kind": "string"}, "temporary": {"kind": "bool"}}

    @property
    def type(self) -> str:
        """The object's type, e.g. "data_vector". Read-only."""
        return self._get("type")

    @property
    def name(self) -> str:
        """Descriptive name. Setting it turns automatic naming off; setting "" turns it back on."""
        return self._get("name")

    @name.setter
    def name(self, value: str) -> None:
        self._set("name", value)

    @property
    def temporary(self) -> bool:
        """Made with temporary=True by a client that is still connected, and not used by anything
        permanent: deleted when that client disconnects, never saved. Read-only.
        """
        return self._get("temporary")

class DataObject(Object):
    """Anything that computes outputs from inputs.

    Abstract: objects of its subtypes have it.
    """
    _type = "data_object"
    _schema = {"outputs": {"kind": "object"}}

    @property
    def outputs(self) -> Dict[str, "KstObject"]:
        """Output name -> handle. Read-only."""
        return self._get("outputs")

class Plugin(DataObject):
    """A data-object plugin: a fit, a filter or another computation kst loads as a plugin. Each
    plugin is a type of its own.

    Abstract: objects of its subtypes have it.
    """
    _type = "plugin"
    _schema = {"plugin": {"kind": "string"}, "inputs": {"kind": "object"}, "error": {"kind": "string"}}

    @property
    def plugin(self) -> str:
        """kst's name of the plugin, as in the Plugins menu, e.g. "Gaussian Fit". Read-only."""
        return self._get("plugin")

    @property
    def inputs(self) -> Dict[str, "KstObject"]:
        """kst's input name -> handle, for every input that is set. Read-only."""
        return self._get("inputs")

    @property
    def error(self) -> str:
        """The plugin's error message from its last computation; "" if it succeeded or has not run
        yet. On an error the outputs keep their previous values. Read-only.
        """
        return self._get("error")

class ActivityLevel(Plugin):
    """Computes the activity level of a signal as the product of standard deviation and number of
    reversals over a sliding window.
    """
    _type = "activity_level"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "sampling": {"kind": "handle", "of": "scalar", "or_value": True}, "window_width": {"kind": "handle", "of": "scalar", "or_value": True}, "threshold": {"kind": "handle", "of": "scalar", "or_value": True}, "activity": {"kind": "handle", "of": "vector"}, "reversals": {"kind": "handle", "of": "vector"}, "standard_deviation": {"kind": "handle", "of": "vector"}, "denoised": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def sampling(self) -> "Scalar":
        """Sampling time, in seconds. Default: 0.025."""
        return self._get("sampling")

    @sampling.setter
    def sampling(self, value: Union["Scalar", float]) -> None:
        self._set("sampling", value)

    @property
    def window_width(self) -> "Scalar":
        """Window width, in seconds. Default: 3."""
        return self._get("window_width")

    @window_width.setter
    def window_width(self, value: Union["Scalar", float]) -> None:
        self._set("window_width", value)

    @property
    def threshold(self) -> "Scalar":
        """Noise threshold. Default: 0.2."""
        return self._get("threshold")

    @threshold.setter
    def threshold(self, value: Union["Scalar", float]) -> None:
        self._set("threshold", value)

    @property
    def activity(self) -> "Vector":
        """Output. Read-only."""
        return self._get("activity")

    @property
    def reversals(self) -> "Vector":
        """Output. Read-only."""
        return self._get("reversals")

    @property
    def standard_deviation(self) -> "Vector":
        """Output. Read-only."""
        return self._get("standard_deviation")

    @property
    def denoised(self) -> "Vector":
        """Output. Read-only."""
        return self._get("denoised")

class ViewItem(Object):
    """Anything drawn on a tab: plots, labels, legends, boxes, ...

    Abstract: objects of its subtypes have it.
    """
    _type = "view_item"
    _schema = {"tab": {"kind": "int"}, "parent": {"kind": "handle", "nullable": True, "of": "view_item"}, "pos": {"kind": "point"}, "size": {"kind": "size"}, "rotation": {"kind": "float"}, "fixed_aspect": {"kind": "bool"}, "lock_to_data": {"kind": "bool"}, "data_pos": {"kind": "point"}}

    @property
    def tab(self) -> int:
        """The tab (index) it is on. Default at creation: the current tab. Set at creation only."""
        return self._get("tab")

    @property
    def parent(self) -> Optional["ViewItem"]:
        """The item it is inside (it moves and is deleted with it), or None: directly on the tab.
        Setting it keeps the item's place on the tab. Inside a plot, lock_to_data and data_pos
        are available. Default: None.
        """
        return self._get("parent")

    @parent.setter
    def parent(self, value: Optional["ViewItem"]) -> None:
        self._set("parent", value)

    @property
    def pos(self) -> Tuple[float, float]:
        """Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also inside
        another item).
        """
        return self._get("pos")

    @pos.setter
    def pos(self, value: Tuple[float, float]) -> None:
        self._set("pos", value)

    @property
    def size(self) -> Tuple[float, float]:
        """Width and height, as fractions of the tab (before rotation). Read-only for labels and
        legends (it follows the text), circles (diameter), lines and arrows (start, end).
        """
        return self._get("size")

    @size.setter
    def size(self, value: Tuple[float, float]) -> None:
        self._set("size", value)

    @property
    def rotation(self) -> float:
        """Degrees, clockwise, about the item's centre. Default: 0."""
        return self._get("rotation")

    @rotation.setter
    def rotation(self, value: float) -> None:
        self._set("rotation", value)

    @property
    def fixed_aspect(self) -> bool:
        """Keep the width/height ratio when the item is resized with the mouse."""
        return self._get("fixed_aspect")

    @fixed_aspect.setter
    def fixed_aspect(self, value: bool) -> None:
        self._set("fixed_aspect", value)

    @property
    def lock_to_data(self) -> bool:
        """Inside a plot only: stay at the same data coordinates when the plot zooms (the GUI's
        Lock Position to Data). Default: False.
        """
        return self._get("lock_to_data")

    @lock_to_data.setter
    def lock_to_data(self, value: bool) -> None:
        self._set("lock_to_data", value)

    @property
    def data_pos(self) -> Tuple[float, float]:
        """Inside a plot only: where the item is pinned, in the plot's data coordinates (None
        elsewhere): its centre; a label's bottom-left corner (bottom-right without fix_left).
        Setting it moves the item there and turns lock_to_data on.
        """
        return self._get("data_pos")

    @data_pos.setter
    def data_pos(self, value: Tuple[float, float]) -> None:
        self._set("data_pos", value)

class Line(ViewItem):
    """A straight line from start to end, drawn with the stroke_* properties. pos moves it whole."""
    _type = "line"
    _schema = {"stroke_width": {"kind": "float"}, "stroke_color": {"kind": "color"}, "stroke_style": {"kind": "enum", "values": ["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "stroke_join": {"kind": "enum", "values": ["miter", "bevel", "round"]}, "stroke_cap": {"kind": "enum", "values": ["flat", "square", "round"]}, "start": {"kind": "point"}, "end": {"kind": "point"}}

    @property
    def stroke_width(self) -> float:
        """Width of the outline (or of the line), in the dialog's units."""
        return self._get("stroke_width")

    @stroke_width.setter
    def stroke_width(self, value: float) -> None:
        self._set("stroke_width", value)

    @property
    def stroke_color(self) -> str:
        """Colour of the outline (or of the line)."""
        return self._get("stroke_color")

    @stroke_color.setter
    def stroke_color(self, value: str) -> None:
        self._set("stroke_color", value)

    @property
    def stroke_style(self) -> Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]:
        """Outline (or line) style; none draws no outline."""
        return self._get("stroke_style")

    @stroke_style.setter
    def stroke_style(self, value: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]) -> None:
        self._set("stroke_style", value)

    @property
    def stroke_join(self) -> Literal["miter", "bevel", "round"]:
        """How outline corners are joined."""
        return self._get("stroke_join")

    @stroke_join.setter
    def stroke_join(self, value: Literal["miter", "bevel", "round"]) -> None:
        self._set("stroke_join", value)

    @property
    def stroke_cap(self) -> Literal["flat", "square", "round"]:
        """How line ends are drawn."""
        return self._get("stroke_cap")

    @stroke_cap.setter
    def stroke_cap(self, value: Literal["flat", "square", "round"]) -> None:
        self._set("stroke_cap", value)

    @property
    def start(self) -> Tuple[float, float]:
        """One end, as fractions of the tab."""
        return self._get("start")

    @start.setter
    def start(self, value: Tuple[float, float]) -> None:
        self._set("start", value)

    @property
    def end(self) -> Tuple[float, float]:
        """The other end, as fractions of the tab."""
        return self._get("end")

    @end.setter
    def end(self, value: Tuple[float, float]) -> None:
        self._set("end", value)

class Arrow(Line):
    """A line with arrow heads."""
    _type = "arrow"
    _schema = {"start_head": {"kind": "bool"}, "end_head": {"kind": "bool"}, "start_head_size": {"kind": "float"}, "end_head_size": {"kind": "float"}}

    @property
    def start_head(self) -> bool:
        """A head at start. Default: False."""
        return self._get("start_head")

    @start_head.setter
    def start_head(self, value: bool) -> None:
        self._set("start_head", value)

    @property
    def end_head(self) -> bool:
        """A head at end. Default: True."""
        return self._get("end_head")

    @end_head.setter
    def end_head(self, value: bool) -> None:
        self._set("end_head", value)

    @property
    def start_head_size(self) -> float:
        """Size of the head, in the dialog's units. Default: 12."""
        return self._get("start_head_size")

    @start_head_size.setter
    def start_head_size(self, value: float) -> None:
        self._set("start_head_size", value)

    @property
    def end_head_size(self) -> float:
        """Size of the head, in the dialog's units. Default: 12."""
        return self._get("end_head_size")

    @end_head_size.setter
    def end_head_size(self, value: float) -> None:
        self._set("end_head_size", value)

class DataSource(Object):
    """A data file (or other source) opened by one of kst's data source plugins, with its default
    configuration. kst keeps one per file.
    """
    _type = "data_source"
    _schema = {"file": {"kind": "path"}, "source_type": {"kind": "string"}, "fields": {"items": {"kind": "string"}, "kind": "list"}, "scalars": {"items": {"kind": "string"}, "kind": "list"}, "strings": {"items": {"kind": "string"}, "kind": "list"}, "matrices": {"items": {"kind": "string"}, "kind": "list"}, "frame_count": {"kind": "int"}}

    @property
    def file(self) -> str:
        """The file, on kst's machine. Set at creation only."""
        return self._get("file")

    @property
    def source_type(self) -> str:
        """The data source plugin that reads it. Read-only."""
        return self._get("source_type")

    @property
    def fields(self) -> List[str]:
        """Vector fields. Read-only."""
        return self._get("fields")

    @property
    def scalars(self) -> List[str]:
        """Scalar fields. Read-only."""
        return self._get("scalars")

    @property
    def strings(self) -> List[str]:
        """String fields. Read-only."""
        return self._get("strings")

    @property
    def matrices(self) -> List[str]:
        """Matrix fields. Read-only."""
        return self._get("matrices")

    @property
    def frame_count(self) -> int:
        """Frames in the source (of its INDEX field, or else its first field). Read-only."""
        return self._get("frame_count")

    def field_info(self, *, field: str) -> Any:
        """Frame count and samples per frame of a vector field."""
        return self._call_method("field_info", {"field": field})

class AsciiSource(DataSource):
    """A data file read by the ASCII plugin, with the options of its configuration dialog. Setting
    options is the dialog's OK: the file is read again, and kst keeps them for the file (in the
    session and in kst's settings). Line numbers count from 1.
    """
    _type = "ascii_source"
    _schema = {"comment_delimiters": {"kind": "string"}, "data_line": {"kind": "int"}, "read_field_names": {"kind": "bool"}, "field_names_line": {"kind": "int"}, "read_units": {"kind": "bool"}, "units_line": {"kind": "int"}, "column_type": {"kind": "enum", "values": ["whitespace", "fixed", "custom"]}, "column_delimiter": {"kind": "string"}, "column_width": {"kind": "int"}, "column_width_is_const": {"kind": "bool"}, "decimal_separator": {"kind": "enum", "values": ["dot", "comma"]}, "nan_value": {"kind": "enum", "values": ["zero", "nan", "previous"]}, "index_field": {"kind": "string"}, "index_interpretation": {"kind": "enum", "values": ["none", "ctime", "seconds", "formatted_time", "fixed_rate"]}, "time_format": {"kind": "string"}, "data_rate": {"kind": "float"}, "time_offset": {"kind": "enum", "values": ["date_time", "file_date", "relative"]}, "date_time_offset": {"kind": "string"}, "relative_offset": {"kind": "float"}, "update_type": {"kind": "enum", "values": ["timer", "file", "none"]}, "limit_file_buffer": {"kind": "bool"}, "file_buffer_mb": {"kind": "int"}, "use_threads": {"kind": "bool"}}

    @property
    def comment_delimiters(self) -> str:
        """Characters that start a comment."""
        return self._get("comment_delimiters")

    @comment_delimiters.setter
    def comment_delimiters(self, value: str) -> None:
        self._set("comment_delimiters", value)

    @property
    def data_line(self) -> int:
        """The line the data starts on."""
        return self._get("data_line")

    @data_line.setter
    def data_line(self, value: int) -> None:
        self._set("data_line", value)

    @property
    def read_field_names(self) -> bool:
        """Read field names from field_names_line."""
        return self._get("read_field_names")

    @read_field_names.setter
    def read_field_names(self, value: bool) -> None:
        self._set("read_field_names", value)

    @property
    def field_names_line(self) -> int:
        """The line holding the field names."""
        return self._get("field_names_line")

    @field_names_line.setter
    def field_names_line(self, value: int) -> None:
        self._set("field_names_line", value)

    @property
    def read_units(self) -> bool:
        """Read units from units_line."""
        return self._get("read_units")

    @read_units.setter
    def read_units(self, value: bool) -> None:
        self._set("read_units", value)

    @property
    def units_line(self) -> int:
        """The line holding the units."""
        return self._get("units_line")

    @units_line.setter
    def units_line(self, value: int) -> None:
        self._set("units_line", value)

    @property
    def column_type(self) -> Literal["whitespace", "fixed", "custom"]:
        """How columns are separated: whitespace, fixed width (column_width) or a delimiter
        (column_delimiter).
        """
        return self._get("column_type")

    @column_type.setter
    def column_type(self, value: Literal["whitespace", "fixed", "custom"]) -> None:
        self._set("column_type", value)

    @property
    def column_delimiter(self) -> str:
        """The delimiter, for column_type custom."""
        return self._get("column_delimiter")

    @column_delimiter.setter
    def column_delimiter(self, value: str) -> None:
        self._set("column_delimiter", value)

    @property
    def column_width(self) -> int:
        """Characters per column, for column_type fixed."""
        return self._get("column_width")

    @column_width.setter
    def column_width(self, value: int) -> None:
        self._set("column_width", value)

    @property
    def column_width_is_const(self) -> bool:
        """Each column has its own constant width."""
        return self._get("column_width_is_const")

    @column_width_is_const.setter
    def column_width_is_const(self, value: bool) -> None:
        self._set("column_width_is_const", value)

    @property
    def decimal_separator(self) -> Literal["dot", "comma"]:
        return self._get("decimal_separator")

    @decimal_separator.setter
    def decimal_separator(self, value: Literal["dot", "comma"]) -> None:
        self._set("decimal_separator", value)

    @property
    def nan_value(self) -> Literal["zero", "nan", "previous"]:
        """What an empty value reads as."""
        return self._get("nan_value")

    @nan_value.setter
    def nan_value(self, value: Literal["zero", "nan", "previous"]) -> None:
        self._set("nan_value", value)

    @property
    def index_field(self) -> str:
        """The field used as the X axis (INDEX)."""
        return self._get("index_field")

    @index_field.setter
    def index_field(self, value: str) -> None:
        self._set("index_field", value)

    @property
    def index_interpretation(self) -> Literal["none", "ctime", "seconds", "formatted_time", "fixed_rate"]:
        """How index_field is read as time."""
        return self._get("index_interpretation")

    @index_interpretation.setter
    def index_interpretation(self, value: Literal["none", "ctime", "seconds", "formatted_time", "fixed_rate"]) -> None:
        self._set("index_interpretation", value)

    @property
    def time_format(self) -> str:
        """The time format, for formatted_time."""
        return self._get("time_format")

    @time_format.setter
    def time_format(self, value: str) -> None:
        self._set("time_format", value)

    @property
    def data_rate(self) -> float:
        """Samples per second, for fixed_rate."""
        return self._get("data_rate")

    @data_rate.setter
    def data_rate(self, value: float) -> None:
        self._set("data_rate", value)

    @property
    def time_offset(self) -> Literal["date_time", "file_date", "relative"]:
        """Where time starts, for seconds and fixed_rate."""
        return self._get("time_offset")

    @time_offset.setter
    def time_offset(self, value: Literal["date_time", "file_date", "relative"]) -> None:
        self._set("time_offset", value)

    @property
    def date_time_offset(self) -> str:
        """The start, for time_offset date_time: ISO 8601, UTC."""
        return self._get("date_time_offset")

    @date_time_offset.setter
    def date_time_offset(self, value: str) -> None:
        self._set("date_time_offset", value)

    @property
    def relative_offset(self) -> float:
        """Seconds, for time_offset relative."""
        return self._get("relative_offset")

    @relative_offset.setter
    def relative_offset(self, value: float) -> None:
        self._set("relative_offset", value)

    @property
    def update_type(self) -> Literal["timer", "file", "none"]:
        """How kst notices the file growing: on change (file), by timer, or not at all."""
        return self._get("update_type")

    @update_type.setter
    def update_type(self, value: Literal["timer", "file", "none"]) -> None:
        self._set("update_type", value)

    @property
    def limit_file_buffer(self) -> bool:
        """Limit the read buffer to file_buffer_mb."""
        return self._get("limit_file_buffer")

    @limit_file_buffer.setter
    def limit_file_buffer(self, value: bool) -> None:
        self._set("limit_file_buffer", value)

    @property
    def file_buffer_mb(self) -> int:
        """The read buffer's size, MB."""
        return self._get("file_buffer_mb")

    @file_buffer_mb.setter
    def file_buffer_mb(self, value: int) -> None:
        self._set("file_buffer_mb", value)

    @property
    def use_threads(self) -> bool:
        """Parse with several threads."""
        return self._get("use_threads")

    @use_threads.setter
    def use_threads(self, value: bool) -> None:
        self._set("use_threads", value)

class AutoCorrelation(Plugin):
    """Generates the auto-correlation of a vector."""
    _type = "auto_correlation"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "correlation": {"kind": "handle", "of": "vector"}, "lag": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def correlation(self) -> "Vector":
        """Output. Read-only."""
        return self._get("correlation")

    @property
    def lag(self) -> "Vector":
        """Output: the lag of each sample of correlation. Read-only."""
        return self._get("lag")

class Filter(Plugin):
    """A filter: an output vector computed sample by sample from an input vector.

    Abstract: objects of its subtypes have it.
    """
    _type = "filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def output(self) -> "Vector":
        """Output: the filtered vector. Read-only."""
        return self._get("output")

class BandPassFilter(Filter):
    """Filters a vector with a zero phase band pass filter with a butterworth amplitude response."""
    _type = "band_pass_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "order": {"kind": "handle", "of": "scalar", "or_value": True}, "central_frequency": {"kind": "handle", "of": "scalar", "or_value": True}, "bandwidth": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def order(self) -> "Scalar":
        """Order of the Butterworth filter. Default: 4."""
        return self._get("order")

    @order.setter
    def order(self, value: Union["Scalar", float]) -> None:
        self._set("order", value)

    @property
    def central_frequency(self) -> "Scalar":
        """Central frequency as a fraction of the sample rate. Default: 0.052."""
        return self._get("central_frequency")

    @central_frequency.setter
    def central_frequency(self, value: Union["Scalar", float]) -> None:
        self._set("central_frequency", value)

    @property
    def bandwidth(self) -> "Scalar":
        """Width of the band as a fraction of the sample rate. Default: 0.096."""
        return self._get("bandwidth")

    @bandwidth.setter
    def bandwidth(self, value: Union["Scalar", float]) -> None:
        self._set("bandwidth", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class BandStopFilter(Filter):
    """Filters a vector with a zero phase band stop filter with a butterworth amplitude response."""
    _type = "band_stop_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "order": {"kind": "handle", "of": "scalar", "or_value": True}, "central_frequency": {"kind": "handle", "of": "scalar", "or_value": True}, "bandwidth": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def order(self) -> "Scalar":
        """Order of the Butterworth filter. Default: 4."""
        return self._get("order")

    @order.setter
    def order(self, value: Union["Scalar", float]) -> None:
        self._set("order", value)

    @property
    def central_frequency(self) -> "Scalar":
        """Central frequency as a fraction of the sample rate. Default: 0.2."""
        return self._get("central_frequency")

    @central_frequency.setter
    def central_frequency(self, value: Union["Scalar", float]) -> None:
        self._set("central_frequency", value)

    @property
    def bandwidth(self) -> "Scalar":
        """Width of the band as a fraction of the sample rate. Default: 0.02."""
        return self._get("bandwidth")

    @bandwidth.setter
    def bandwidth(self, value: Union["Scalar", float]) -> None:
        self._set("bandwidth", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class Bin(Plugin):
    """Bins data into the given size bins.  Each bin contains the mean of the elements belonging to
    the bin.
    """
    _type = "bin"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "bin_size": {"kind": "handle", "of": "scalar", "or_value": True}, "bins": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def bin_size(self) -> "Scalar":
        """Number of samples averaged into each bin. Default: 10."""
        return self._get("bin_size")

    @bin_size.setter
    def bin_size(self, value: Union["Scalar", float]) -> None:
        self._set("bin_size", value)

    @property
    def bins(self) -> "Vector":
        """Output. Read-only."""
        return self._get("bins")

class Box(ViewItem):
    """A rectangle. Default: 0.2 by 0.2 of the tab, centred."""
    _type = "box"
    _schema = {"fill_color": {"kind": "color"}, "fill_style": {"kind": "enum", "values": ["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]}, "stroke_width": {"kind": "float"}, "stroke_color": {"kind": "color"}, "stroke_style": {"kind": "enum", "values": ["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "stroke_join": {"kind": "enum", "values": ["miter", "bevel", "round"]}, "stroke_cap": {"kind": "enum", "values": ["flat", "square", "round"]}}

    @property
    def fill_color(self) -> str:
        """Fill colour. Default: kst's default for this kind of item."""
        return self._get("fill_color")

    @fill_color.setter
    def fill_color(self, value: str) -> None:
        self._set("fill_color", value)

    @property
    def fill_style(self) -> Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]:
        """Fill pattern: none, solid, or one of Qt's patterns. Default: kst's default for this kind
        of item.
        """
        return self._get("fill_style")

    @fill_style.setter
    def fill_style(self, value: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]) -> None:
        self._set("fill_style", value)

    @property
    def stroke_width(self) -> float:
        """Width of the outline (or of the line), in the dialog's units."""
        return self._get("stroke_width")

    @stroke_width.setter
    def stroke_width(self, value: float) -> None:
        self._set("stroke_width", value)

    @property
    def stroke_color(self) -> str:
        """Colour of the outline (or of the line)."""
        return self._get("stroke_color")

    @stroke_color.setter
    def stroke_color(self, value: str) -> None:
        self._set("stroke_color", value)

    @property
    def stroke_style(self) -> Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]:
        """Outline (or line) style; none draws no outline."""
        return self._get("stroke_style")

    @stroke_style.setter
    def stroke_style(self, value: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]) -> None:
        self._set("stroke_style", value)

    @property
    def stroke_join(self) -> Literal["miter", "bevel", "round"]:
        """How outline corners are joined."""
        return self._get("stroke_join")

    @stroke_join.setter
    def stroke_join(self, value: Literal["miter", "bevel", "round"]) -> None:
        self._set("stroke_join", value)

    @property
    def stroke_cap(self) -> Literal["flat", "square", "round"]:
        """How line ends are drawn."""
        return self._get("stroke_cap")

    @stroke_cap.setter
    def stroke_cap(self, value: Literal["flat", "square", "round"]) -> None:
        self._set("stroke_cap", value)

class BoxcarHighPassFilter(Filter):
    """Computes the boxcar highpass of the input vector."""
    _type = "boxcar_high_pass_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "samples": {"kind": "handle", "of": "scalar", "or_value": True}, "stages": {"kind": "int"}, "sample_rate": {"kind": "float"}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def samples(self) -> "Scalar":
        """Width of the boxcar, in samples."""
        return self._get("samples")

    @samples.setter
    def samples(self, value: Union["Scalar", float]) -> None:
        self._set("samples", value)

    @property
    def stages(self) -> int:
        """Number of boxcar stages applied one after the other. Default: 1."""
        return self._get("stages")

    @stages.setter
    def stages(self, value: int) -> None:
        self._set("stages", value)

    @property
    def sample_rate(self) -> float:
        """Sample rate; used only to show the cutoff frequency in the dialog. Default: 1."""
        return self._get("sample_rate")

    @sample_rate.setter
    def sample_rate(self, value: float) -> None:
        self._set("sample_rate", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class BoxcarLowPassFilter(Filter):
    """Computes the boxcar lowpass of the input vector."""
    _type = "boxcar_low_pass_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "samples": {"kind": "handle", "of": "scalar", "or_value": True}, "stages": {"kind": "int"}, "sample_rate": {"kind": "float"}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def samples(self) -> "Scalar":
        """Width of the boxcar, in samples."""
        return self._get("samples")

    @samples.setter
    def samples(self, value: Union["Scalar", float]) -> None:
        self._set("samples", value)

    @property
    def stages(self) -> int:
        """Number of boxcar stages applied one after the other. Default: 1."""
        return self._get("stages")

    @stages.setter
    def stages(self, value: int) -> None:
        self._set("stages", value)

    @property
    def sample_rate(self) -> float:
        """Sample rate; used only to show the cutoff frequency in the dialog. Default: 1."""
        return self._get("sample_rate")

    @sample_rate.setter
    def sample_rate(self, value: float) -> None:
        self._set("sample_rate", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class Chop(Plugin):
    """Chops a given data set into odd, even, difference, and Index data sets."""
    _type = "chop"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "odd": {"kind": "handle", "of": "vector"}, "even": {"kind": "handle", "of": "vector"}, "difference": {"kind": "handle", "of": "vector"}, "index": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def odd(self) -> "Vector":
        """Output. Read-only."""
        return self._get("odd")

    @property
    def even(self) -> "Vector":
        """Output. Read-only."""
        return self._get("even")

    @property
    def difference(self) -> "Vector":
        """Output. Read-only."""
        return self._get("difference")

    @property
    def index(self) -> "Vector":
        """Output. Read-only."""
        return self._get("index")

class Circle(ViewItem):
    """A circle (round on screen whatever the tab's shape). Default: diameter 0.1, centred on the
    tab.
    """
    _type = "circle"
    _schema = {"fill_color": {"kind": "color"}, "fill_style": {"kind": "enum", "values": ["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]}, "stroke_width": {"kind": "float"}, "stroke_color": {"kind": "color"}, "stroke_style": {"kind": "enum", "values": ["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "stroke_join": {"kind": "enum", "values": ["miter", "bevel", "round"]}, "stroke_cap": {"kind": "enum", "values": ["flat", "square", "round"]}, "diameter": {"kind": "float"}}

    @property
    def fill_color(self) -> str:
        """Fill colour. Default: kst's default for this kind of item."""
        return self._get("fill_color")

    @fill_color.setter
    def fill_color(self, value: str) -> None:
        self._set("fill_color", value)

    @property
    def fill_style(self) -> Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]:
        """Fill pattern: none, solid, or one of Qt's patterns. Default: kst's default for this kind
        of item.
        """
        return self._get("fill_style")

    @fill_style.setter
    def fill_style(self, value: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]) -> None:
        self._set("fill_style", value)

    @property
    def stroke_width(self) -> float:
        """Width of the outline (or of the line), in the dialog's units."""
        return self._get("stroke_width")

    @stroke_width.setter
    def stroke_width(self, value: float) -> None:
        self._set("stroke_width", value)

    @property
    def stroke_color(self) -> str:
        """Colour of the outline (or of the line)."""
        return self._get("stroke_color")

    @stroke_color.setter
    def stroke_color(self, value: str) -> None:
        self._set("stroke_color", value)

    @property
    def stroke_style(self) -> Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]:
        """Outline (or line) style; none draws no outline."""
        return self._get("stroke_style")

    @stroke_style.setter
    def stroke_style(self, value: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]) -> None:
        self._set("stroke_style", value)

    @property
    def stroke_join(self) -> Literal["miter", "bevel", "round"]:
        """How outline corners are joined."""
        return self._get("stroke_join")

    @stroke_join.setter
    def stroke_join(self, value: Literal["miter", "bevel", "round"]) -> None:
        self._set("stroke_join", value)

    @property
    def stroke_cap(self) -> Literal["flat", "square", "round"]:
        """How line ends are drawn."""
        return self._get("stroke_cap")

    @stroke_cap.setter
    def stroke_cap(self, value: Literal["flat", "square", "round"]) -> None:
        self._set("stroke_cap", value)

    @property
    def diameter(self) -> float:
        """As a fraction of the tab's width. Default: 0.1."""
        return self._get("diameter")

    @diameter.setter
    def diameter(self, value: float) -> None:
        self._set("diameter", value)

class Convolve(Plugin):
    """Generates the convolution of one vector with another."""
    _type = "convolve"
    _schema = {"vector_one": {"kind": "handle", "of": "vector"}, "vector_two": {"kind": "handle", "of": "vector"}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector_one(self) -> "Vector":
        """The first input vector."""
        return self._get("vector_one")

    @vector_one.setter
    def vector_one(self, value: "Vector") -> None:
        self._set("vector_one", value)

    @property
    def vector_two(self) -> "Vector":
        """The second input vector."""
        return self._get("vector_two")

    @vector_two.setter
    def vector_two(self, value: "Vector") -> None:
        self._set("vector_two", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class CrossCorrelation(Plugin):
    """Generates the correlation of one vector with another."""
    _type = "cross_correlation"
    _schema = {"vector_one": {"kind": "handle", "of": "vector"}, "vector_two": {"kind": "handle", "of": "vector"}, "correlation": {"kind": "handle", "of": "vector"}, "lag": {"kind": "handle", "of": "vector"}}

    @property
    def vector_one(self) -> "Vector":
        """The first input vector."""
        return self._get("vector_one")

    @vector_one.setter
    def vector_one(self, value: "Vector") -> None:
        self._set("vector_one", value)

    @property
    def vector_two(self) -> "Vector":
        """The second input vector."""
        return self._get("vector_two")

    @vector_two.setter
    def vector_two(self, value: "Vector") -> None:
        self._set("vector_two", value)

    @property
    def correlation(self) -> "Vector":
        """Output. Read-only."""
        return self._get("correlation")

    @property
    def lag(self) -> "Vector":
        """Output: the lag of each sample of correlation. Read-only."""
        return self._get("lag")

class CrossSpectrum(Plugin):
    """Generates the cross power spectrum of one vector with another."""
    _type = "cross_spectrum"
    _schema = {"vector_one": {"kind": "handle", "of": "vector"}, "vector_two": {"kind": "handle", "of": "vector"}, "fft_length_exponent": {"kind": "handle", "of": "scalar", "or_value": True}, "sample_rate": {"kind": "handle", "of": "scalar", "or_value": True}, "frequency": {"kind": "handle", "of": "vector"}, "imaginary": {"kind": "handle", "of": "vector"}, "real": {"kind": "handle", "of": "vector"}}

    @property
    def vector_one(self) -> "Vector":
        """The first input vector."""
        return self._get("vector_one")

    @vector_one.setter
    def vector_one(self, value: "Vector") -> None:
        self._set("vector_one", value)

    @property
    def vector_two(self) -> "Vector":
        """The second input vector."""
        return self._get("vector_two")

    @vector_two.setter
    def vector_two(self, value: "Vector") -> None:
        self._set("vector_two", value)

    @property
    def fft_length_exponent(self) -> "Scalar":
        """The FFT length is 2 to this power. Default: 10."""
        return self._get("fft_length_exponent")

    @fft_length_exponent.setter
    def fft_length_exponent(self, value: Union["Scalar", float]) -> None:
        self._set("fft_length_exponent", value)

    @property
    def sample_rate(self) -> "Scalar":
        """Sample rate of the vectors. Default: 100."""
        return self._get("sample_rate")

    @sample_rate.setter
    def sample_rate(self, value: Union["Scalar", float]) -> None:
        self._set("sample_rate", value)

    @property
    def frequency(self) -> "Vector":
        """Output: the frequencies. Read-only."""
        return self._get("frequency")

    @property
    def imaginary(self) -> "Vector":
        """Output: imaginary part of the cross spectrum. Read-only."""
        return self._get("imaginary")

    @property
    def real(self) -> "Vector":
        """Output: real part of the cross spectrum. Read-only."""
        return self._get("real")

class CumulativeAverage(Filter):
    """Computes the cumulative average of the input vector."""
    _type = "cumulative_average"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class CumulativeSum(Filter):
    """Computes the cumulative sum (integral) of the input vector."""
    _type = "cumulative_sum"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "scale": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def scale(self) -> "Scalar":
        """dX: each sample is multiplied by it."""
        return self._get("scale")

    @scale.setter
    def scale(self, value: Union["Scalar", float]) -> None:
        self._set("scale", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class Relation(Object):
    """Something a plot shows: a curve or an image.

    Abstract: objects of its subtypes have it.
    """
    _type = "relation"
    _schema = {"ignore_in_auto_scale": {"kind": "bool"}}

    @property
    def ignore_in_auto_scale(self) -> bool:
        """Leave it out when the plot scales its axes automatically. Default: False."""
        return self._get("ignore_in_auto_scale")

    @ignore_in_auto_scale.setter
    def ignore_in_auto_scale(self, value: bool) -> None:
        self._set("ignore_in_auto_scale", value)

class Curve(Relation):
    """y against x, with optional error bars."""
    _type = "curve"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_error": {"kind": "handle", "nullable": True, "of": "vector"}, "y_error": {"kind": "handle", "nullable": True, "of": "vector"}, "x_minus_error": {"kind": "handle", "nullable": True, "of": "vector"}, "y_minus_error": {"kind": "handle", "nullable": True, "of": "vector"}, "color": {"kind": "color"}, "line_width": {"kind": "float"}, "line_style": {"kind": "enum", "values": ["solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "has_lines": {"kind": "bool"}, "has_points": {"kind": "bool"}, "point_type": {"kind": "int"}, "point_size": {"kind": "float"}, "point_density": {"kind": "int"}, "has_bars": {"kind": "bool"}, "bar_fill_color": {"kind": "color"}, "has_head": {"kind": "bool"}, "head_color": {"kind": "color"}, "head_type": {"kind": "int"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def x_error(self) -> Optional["Vector"]:
        """The + side of error bars in x; None for none. For symmetric error bars set x_minus_error
        to the same vector. Default: None.
        """
        return self._get("x_error")

    @x_error.setter
    def x_error(self, value: Optional["Vector"]) -> None:
        self._set("x_error", value)

    @property
    def y_error(self) -> Optional["Vector"]:
        """The + side of error bars in y; None for none. For symmetric error bars set y_minus_error
        to the same vector. Default: None.
        """
        return self._get("y_error")

    @y_error.setter
    def y_error(self, value: Optional["Vector"]) -> None:
        self._set("y_error", value)

    @property
    def x_minus_error(self) -> Optional["Vector"]:
        """The - side of error bars in x; None for none (only the + side is drawn). The same vector
        as x_error: symmetric error bars. Default: None.
        """
        return self._get("x_minus_error")

    @x_minus_error.setter
    def x_minus_error(self, value: Optional["Vector"]) -> None:
        self._set("x_minus_error", value)

    @property
    def y_minus_error(self) -> Optional["Vector"]:
        """The - side of error bars in y; None for none (only the + side is drawn). The same vector
        as y_error: symmetric error bars. Default: None.
        """
        return self._get("y_minus_error")

    @y_minus_error.setter
    def y_minus_error(self, value: Optional["Vector"]) -> None:
        self._set("y_minus_error", value)

    @property
    def color(self) -> str:
        """Colour of lines and points: a name ("red") or "#rrggbb". Default: the next colour of
        kst's sequence.
        """
        return self._get("color")

    @color.setter
    def color(self, value: str) -> None:
        self._set("color", value)

    @property
    def line_width(self) -> float:
        """Line width, in points. Default: 1."""
        return self._get("line_width")

    @line_width.setter
    def line_width(self, value: float) -> None:
        self._set("line_width", value)

    @property
    def line_style(self) -> Literal["solid", "dash", "dot", "dash_dot", "dash_dot_dot"]:
        """Line style. Default: "solid"."""
        return self._get("line_style")

    @line_style.setter
    def line_style(self, value: Literal["solid", "dash", "dot", "dash_dot", "dash_dot_dot"]) -> None:
        self._set("line_style", value)

    @property
    def has_lines(self) -> bool:
        """Draw lines between samples. Default: True."""
        return self._get("has_lines")

    @has_lines.setter
    def has_lines(self, value: bool) -> None:
        self._set("has_lines", value)

    @property
    def has_points(self) -> bool:
        """Draw a symbol at each sample. Default: False."""
        return self._get("has_points")

    @has_points.setter
    def has_points(self, value: bool) -> None:
        self._set("has_points", value)

    @property
    def point_type(self) -> int:
        """The point symbol: 0 to 13, in the order of the curve dialog's list. Default: 0."""
        return self._get("point_type")

    @point_type.setter
    def point_type(self, value: int) -> None:
        self._set("point_type", value)

    @property
    def point_size(self) -> float:
        """Point size, relative to the plot (the curve dialog's units)."""
        return self._get("point_size")

    @point_size.setter
    def point_size(self, value: float) -> None:
        self._set("point_size", value)

    @property
    def point_density(self) -> int:
        """With lines and points: 0 draws a point at every sample; 1 to 4 draw progressively fewer.
        Default: 0.
        """
        return self._get("point_density")

    @point_density.setter
    def point_density(self, value: int) -> None:
        self._set("point_density", value)

    @property
    def has_bars(self) -> bool:
        """Draw a bar from 0 to each sample (a bar chart). Default: False."""
        return self._get("has_bars")

    @has_bars.setter
    def has_bars(self, value: bool) -> None:
        self._set("has_bars", value)

    @property
    def bar_fill_color(self) -> str:
        """Fill colour of the bars."""
        return self._get("bar_fill_color")

    @bar_fill_color.setter
    def bar_fill_color(self, value: str) -> None:
        self._set("bar_fill_color", value)

    @property
    def has_head(self) -> bool:
        """Mark the last sample. Default: False."""
        return self._get("has_head")

    @has_head.setter
    def has_head(self, value: bool) -> None:
        self._set("has_head", value)

    @property
    def head_color(self) -> str:
        """Colour of the head mark."""
        return self._get("head_color")

    @head_color.setter
    def head_color(self, value: str) -> None:
        self._set("head_color", value)

    @property
    def head_type(self) -> int:
        """The head mark's symbol: as point_type."""
        return self._get("head_type")

    @head_type.setter
    def head_type(self, value: int) -> None:
        self._set("head_type", value)

    def data(self, *, errors: bool = UNSET, x_range: Tuple[float, float] = UNSET, y_range: Tuple[float, float] = UNSET) -> Any:
        """The curve's samples inside x_range and/or y_range (all without either), in their order:
        {x, y, index}, and with errors=True the error vectors it has. index is each sample's
        position in the curve. Selected in kst, so only those samples are sent.
        """
        return self._call_method("data", {"errors": errors, "x_range": x_range, "y_range": y_range})

class Matrix(Object):
    """Any matrix.

    Abstract: objects of its subtypes have it.
    """
    _type = "matrix"
    _schema = {"width": {"kind": "int"}, "height": {"kind": "int"}, "min": {"kind": "float"}, "max": {"kind": "float"}, "x_min": {"kind": "float"}, "y_min": {"kind": "float"}, "x_step": {"kind": "float"}, "y_step": {"kind": "float"}, "values": {"kind": "array", "ndim": 2}}

    @property
    def width(self) -> int:
        """Number of columns. Read-only."""
        return self._get("width")

    @property
    def height(self) -> int:
        """Number of rows. Read-only."""
        return self._get("height")

    @property
    def min(self) -> float:
        """Smallest value. Read-only."""
        return self._get("min")

    @property
    def max(self) -> float:
        """Largest value. Read-only."""
        return self._get("max")

    @property
    def x_min(self) -> float:
        """Read-only."""
        return self._get("x_min")

    @property
    def y_min(self) -> float:
        """Read-only."""
        return self._get("y_min")

    @property
    def x_step(self) -> float:
        """Read-only."""
        return self._get("x_step")

    @property
    def y_step(self) -> float:
        """Read-only."""
        return self._get("y_step")

    @property
    def values(self) -> np.ndarray:
        """All the values as float64, shape [height, width]: values[j][i] is at x index i, y index
        j; row 0 is at y_min (the bottom). Read-only.
        """
        return self._get("values")

class DataMatrix(Matrix):
    """A matrix read from a matrix field of a data source."""
    _type = "data_matrix"
    _schema = {"data_source": {"kind": "handle", "of": "data_source"}, "field": {"kind": "string"}, "x_start": {"kind": "int"}, "y_start": {"kind": "int"}, "x_count": {"kind": "int"}, "y_count": {"kind": "int"}, "skip": {"kind": "int"}, "skip_average": {"kind": "bool"}, "frame": {"kind": "int"}}

    @property
    def data_source(self) -> "DataSource":
        """The data source it reads from."""
        return self._get("data_source")

    @data_source.setter
    def data_source(self, value: "DataSource") -> None:
        self._set("data_source", value)

    @property
    def field(self) -> str:
        """The field of the data source it reads."""
        return self._get("field")

    @field.setter
    def field(self, value: str) -> None:
        self._set("field", value)

    @property
    def x_start(self) -> int:
        """First column; -1 counts from the end. Default: 0."""
        return self._get("x_start")

    @x_start.setter
    def x_start(self, value: int) -> None:
        self._set("x_start", value)

    @property
    def y_start(self) -> int:
        """First row; -1 counts from the end. Default: 0."""
        return self._get("y_start")

    @y_start.setter
    def y_start(self, value: int) -> None:
        self._set("y_start", value)

    @property
    def x_count(self) -> int:
        """Columns; -1 reads to the end. Default: -1."""
        return self._get("x_count")

    @x_count.setter
    def x_count(self, value: int) -> None:
        self._set("x_count", value)

    @property
    def y_count(self) -> int:
        """Rows; -1 reads to the end. Default: -1."""
        return self._get("y_count")

    @y_count.setter
    def y_count(self, value: int) -> None:
        self._set("y_count", value)

    @property
    def skip(self) -> int:
        """Read one element in every skip; 0 reads every element. Default: 0."""
        return self._get("skip")

    @skip.setter
    def skip(self, value: int) -> None:
        self._set("skip", value)

    @property
    def skip_average(self) -> bool:
        """With skip, average the skipped elements instead of dropping them. Default: False."""
        return self._get("skip_average")

    @skip_average.setter
    def skip_average(self, value: bool) -> None:
        self._set("skip_average", value)

    @property
    def frame(self) -> int:
        """For image streams: the frame; -1 is the last. Default: -1."""
        return self._get("frame")

    @frame.setter
    def frame(self, value: int) -> None:
        self._set("frame", value)

class Scalar(Object):
    """A scalar. Created ones are editable; others (data object outputs, vector statistics, data
    source scalars) are read-only.
    """
    _type = "scalar"
    _schema = {"value": {"kind": "float"}, "editable": {"kind": "bool"}}

    @property
    def value(self) -> float:
        """The value. Only editable scalars can be set. Default: 0."""
        return self._get("value")

    @value.setter
    def value(self, value: float) -> None:
        self._set("value", value)

    @property
    def editable(self) -> bool:
        """Whether value can be set: True for scalars and strings created by a client, False for
        those kst computes or reads. Read-only.
        """
        return self._get("editable")

class DataScalar(Scalar):
    """A scalar field of a data source."""
    _type = "data_scalar"
    _schema = {"data_source": {"kind": "handle", "of": "data_source"}, "field": {"kind": "string"}}

    @property
    def data_source(self) -> "DataSource":
        """The data source it reads from."""
        return self._get("data_source")

    @data_source.setter
    def data_source(self, value: "DataSource") -> None:
        self._set("data_source", value)

    @property
    def field(self) -> str:
        """The field of the data source it reads."""
        return self._get("field")

    @field.setter
    def field(self, value: str) -> None:
        self._set("field", value)

class String(Object):
    """A string. Created ones are editable; others are read-only."""
    _type = "string"
    _schema = {"value": {"kind": "string"}, "editable": {"kind": "bool"}}

    @property
    def value(self) -> str:
        """The value. Only editable strings can be set. Default: ""."""
        return self._get("value")

    @value.setter
    def value(self, value: str) -> None:
        self._set("value", value)

    @property
    def editable(self) -> bool:
        """Whether value can be set: True for scalars and strings created by a client, False for
        those kst computes or reads. Read-only.
        """
        return self._get("editable")

class DataString(String):
    """A string field of a data source."""
    _type = "data_string"
    _schema = {"data_source": {"kind": "handle", "of": "data_source"}, "field": {"kind": "string"}}

    @property
    def data_source(self) -> "DataSource":
        """The data source it reads from."""
        return self._get("data_source")

    @data_source.setter
    def data_source(self, value: "DataSource") -> None:
        self._set("data_source", value)

    @property
    def field(self) -> str:
        """The field of the data source it reads."""
        return self._get("field")

    @field.setter
    def field(self, value: str) -> None:
        self._set("field", value)

class Vector(Object):
    """Any vector.

    Abstract: objects of its subtypes have it.
    """
    _type = "vector"
    _schema = {"length": {"kind": "int"}, "min": {"kind": "float"}, "max": {"kind": "float"}, "mean": {"kind": "float"}, "values": {"kind": "array", "ndim": 1}}

    @property
    def length(self) -> int:
        """Number of samples. A new vector holds a placeholder (length 1 or 2) until kst has read
        or computed it; wait_for_data waits for that. Read-only.
        """
        return self._get("length")

    @property
    def min(self) -> float:
        """Smallest value (NaN samples are ignored). Read-only."""
        return self._get("min")

    @property
    def max(self) -> float:
        """Largest value (NaN samples are ignored). Read-only."""
        return self._get("max")

    @property
    def mean(self) -> float:
        """Mean of the values (NaN samples are ignored). Read-only."""
        return self._get("mean")

    @property
    def values(self) -> np.ndarray:
        """All the values, as plotted (after skip or averaging), as float64. NaN marks a missing
        sample. Read-only.
        """
        return self._get("values")

class DataVector(Vector):
    """A vector read from a field of a data source."""
    _type = "data_vector"
    _schema = {"data_source": {"kind": "handle", "of": "data_source"}, "field": {"kind": "string"}, "start": {"kind": "int"}, "num_frames": {"kind": "int"}, "count_from_end": {"kind": "bool"}, "skip": {"kind": "int"}, "skip_average": {"kind": "bool"}, "samples_per_frame": {"kind": "int"}, "frame_start": {"kind": "int"}, "frame_end": {"kind": "int"}}

    @property
    def data_source(self) -> "DataSource":
        """The data source it reads from."""
        return self._get("data_source")

    @data_source.setter
    def data_source(self, value: "DataSource") -> None:
        self._set("data_source", value)

    @property
    def field(self) -> str:
        """The field of the data source it reads."""
        return self._get("field")

    @field.setter
    def field(self, value: str) -> None:
        self._set("field", value)

    @property
    def start(self) -> int:
        """First frame. Ignored if count_from_end. Default: 0."""
        return self._get("start")

    @start.setter
    def start(self, value: int) -> None:
        self._set("start", value)

    @property
    def num_frames(self) -> int:
        """Number of frames; -1 reads to the end. Default: -1."""
        return self._get("num_frames")

    @num_frames.setter
    def num_frames(self, value: int) -> None:
        self._set("num_frames", value)

    @property
    def count_from_end(self) -> bool:
        """Read the last num_frames frames (num_frames must not be -1). Default: False."""
        return self._get("count_from_end")

    @count_from_end.setter
    def count_from_end(self, value: bool) -> None:
        self._set("count_from_end", value)

    @property
    def skip(self) -> int:
        """Read one frame in every skip; 0 reads every frame. Default: 0."""
        return self._get("skip")

    @skip.setter
    def skip(self, value: int) -> None:
        self._set("skip", value)

    @property
    def skip_average(self) -> bool:
        """With skip, average the skipped frames instead of dropping them. Default: False."""
        return self._get("skip_average")

    @skip_average.setter
    def skip_average(self, value: bool) -> None:
        self._set("skip_average", value)

    @property
    def samples_per_frame(self) -> int:
        """Samples per frame of the field; each frame read adds this many samples. Read-only."""
        return self._get("samples_per_frame")

    @property
    def frame_start(self) -> int:
        """First frame of the data source the vector holds now (after the last update). Read-only."""
        return self._get("frame_start")

    @property
    def frame_end(self) -> int:
        """One past the last frame the vector holds now. Read-only."""
        return self._get("frame_end")

    def read(self, *, from_frame: int = UNSET, to_frame: int = UNSET) -> Any:
        """The vector's samples for frames from_frame <= f < to_frame: what a client has not read
        yet, if it passes the to_frame it got last time as from_frame. Returns {from_frame,
        to_frame, values}; from_frame is moved up to frame_start if that data is no longer in
        the vector.
        """
        return self._call_method("read", {"from_frame": from_frame, "to_frame": to_frame})

class Deconvolve(Plugin):
    """Generates the deconvolution of one vector with another."""
    _type = "deconvolve"
    _schema = {"vector_one": {"kind": "handle", "of": "vector"}, "vector_two": {"kind": "handle", "of": "vector"}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector_one(self) -> "Vector":
        """The first input vector."""
        return self._get("vector_one")

    @vector_one.setter
    def vector_one(self, value: "Vector") -> None:
        self._set("vector_one", value)

    @property
    def vector_two(self) -> "Vector":
        """The second input vector."""
        return self._get("vector_two")

    @vector_two.setter
    def vector_two(self, value: "Vector") -> None:
        self._set("vector_two", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class DespikeFilter(Filter):
    """Finds and removes spikes using a 3 point difference."""
    _type = "despike_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "n_sigma": {"kind": "handle", "of": "scalar", "or_value": True}, "spacing": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def n_sigma(self) -> "Scalar":
        """Samples further than this many sigma from their neighbours are spikes. Default: 5."""
        return self._get("n_sigma")

    @n_sigma.setter
    def n_sigma(self, value: Union["Scalar", float]) -> None:
        self._set("n_sigma", value)

    @property
    def spacing(self) -> "Scalar":
        """Distance, in samples, to the neighbours compared with. Default: 1."""
        return self._get("spacing")

    @spacing.setter
    def spacing(self, value: Union["Scalar", float]) -> None:
        self._set("spacing", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class Differentiation(Filter):
    """Computes the discrete derivative of an input vector"""
    _type = "differentiation"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "scale": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def scale(self) -> "Scalar":
        """dX: the step between samples. Default: 1."""
        return self._get("scale")

    @scale.setter
    def scale(self, value: Union["Scalar", float]) -> None:
        self._set("scale", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class EditableMatrix(Matrix):
    """A matrix whose values the client sets. Setting values replaces them, size included; images
    using the matrix follow.
    """
    _type = "editable_matrix"
    _schema = {"values": {"kind": "array", "ndim": 2}, "x_min": {"kind": "float"}, "y_min": {"kind": "float"}, "x_step": {"kind": "float"}, "y_step": {"kind": "float"}}

    @property
    def values(self) -> np.ndarray:
        """The values (2-D, [height, width]; row 0 at y_min). Any dtype is converted to float64;
        the size may change.
        """
        return self._get("values")

    @values.setter
    def values(self, value: ArrayLike) -> None:
        self._set("values", value)

    @property
    def x_min(self) -> float:
        """x of the left edge of column 0. Default: 0."""
        return self._get("x_min")

    @x_min.setter
    def x_min(self, value: float) -> None:
        self._set("x_min", value)

    @property
    def y_min(self) -> float:
        """y of the bottom edge of row 0. Default: 0."""
        return self._get("y_min")

    @y_min.setter
    def y_min(self, value: float) -> None:
        self._set("y_min", value)

    @property
    def x_step(self) -> float:
        """Width of a pixel in x. Default: 1."""
        return self._get("x_step")

    @x_step.setter
    def x_step(self, value: float) -> None:
        self._set("x_step", value)

    @property
    def y_step(self) -> float:
        """Height of a pixel in y. Default: 1."""
        return self._get("y_step")

    @y_step.setter
    def y_step(self, value: float) -> None:
        self._set("y_step", value)

class EditableVector(Vector):
    """A vector whose values the client sets. Setting values replaces them, length included; curves
    using the vector follow.
    """
    _type = "editable_vector"
    _schema = {"values": {"kind": "array", "ndim": 1}}

    @property
    def values(self) -> np.ndarray:
        """The values (1-D). Any dtype is converted to float64; the length may change."""
        return self._get("values")

    @values.setter
    def values(self, value: ArrayLike) -> None:
        self._set("values", value)

class EffectiveBandwidth(Plugin):
    """Calculates effective bandwidth from an amplitude spectrum."""
    _type = "effective_bandwidth"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "min_white_noise_frequency": {"kind": "handle", "of": "scalar", "or_value": True}, "sample_rate": {"kind": "handle", "of": "scalar", "or_value": True}, "k": {"kind": "handle", "of": "scalar", "or_value": True}, "white_noise_limit": {"kind": "handle", "of": "scalar"}, "white_noise_sigma": {"kind": "handle", "of": "scalar"}, "effective_bandwidth": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """Frequencies of the spectrum."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The spectrum."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def min_white_noise_frequency(self) -> "Scalar":
        """Lowest frequency of the white-noise part."""
        return self._get("min_white_noise_frequency")

    @min_white_noise_frequency.setter
    def min_white_noise_frequency(self, value: Union["Scalar", float]) -> None:
        self._set("min_white_noise_frequency", value)

    @property
    def sample_rate(self) -> "Scalar":
        """Sample rate of the data, in Hz."""
        return self._get("sample_rate")

    @sample_rate.setter
    def sample_rate(self, value: Union["Scalar", float]) -> None:
        self._set("sample_rate", value)

    @property
    def k(self) -> "Scalar":
        """Gain of the instrument."""
        return self._get("k")

    @k.setter
    def k(self, value: Union["Scalar", float]) -> None:
        self._set("k", value)

    @property
    def white_noise_limit(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("white_noise_limit")

    @property
    def white_noise_sigma(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("white_noise_sigma")

    @property
    def effective_bandwidth(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("effective_bandwidth")

class Ellipse(ViewItem):
    """An ellipse. Default: 0.2 by 0.2 of the tab, centred."""
    _type = "ellipse"
    _schema = {"fill_color": {"kind": "color"}, "fill_style": {"kind": "enum", "values": ["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]}, "stroke_width": {"kind": "float"}, "stroke_color": {"kind": "color"}, "stroke_style": {"kind": "enum", "values": ["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "stroke_join": {"kind": "enum", "values": ["miter", "bevel", "round"]}, "stroke_cap": {"kind": "enum", "values": ["flat", "square", "round"]}}

    @property
    def fill_color(self) -> str:
        """Fill colour. Default: kst's default for this kind of item."""
        return self._get("fill_color")

    @fill_color.setter
    def fill_color(self, value: str) -> None:
        self._set("fill_color", value)

    @property
    def fill_style(self) -> Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]:
        """Fill pattern: none, solid, or one of Qt's patterns. Default: kst's default for this kind
        of item.
        """
        return self._get("fill_style")

    @fill_style.setter
    def fill_style(self, value: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]) -> None:
        self._set("fill_style", value)

    @property
    def stroke_width(self) -> float:
        """Width of the outline (or of the line), in the dialog's units."""
        return self._get("stroke_width")

    @stroke_width.setter
    def stroke_width(self, value: float) -> None:
        self._set("stroke_width", value)

    @property
    def stroke_color(self) -> str:
        """Colour of the outline (or of the line)."""
        return self._get("stroke_color")

    @stroke_color.setter
    def stroke_color(self, value: str) -> None:
        self._set("stroke_color", value)

    @property
    def stroke_style(self) -> Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]:
        """Outline (or line) style; none draws no outline."""
        return self._get("stroke_style")

    @stroke_style.setter
    def stroke_style(self, value: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]) -> None:
        self._set("stroke_style", value)

    @property
    def stroke_join(self) -> Literal["miter", "bevel", "round"]:
        """How outline corners are joined."""
        return self._get("stroke_join")

    @stroke_join.setter
    def stroke_join(self, value: Literal["miter", "bevel", "round"]) -> None:
        self._set("stroke_join", value)

    @property
    def stroke_cap(self) -> Literal["flat", "square", "round"]:
        """How line ends are drawn."""
        return self._get("stroke_cap")

    @stroke_cap.setter
    def stroke_cap(self, value: Literal["flat", "square", "round"]) -> None:
        self._set("stroke_cap", value)

class Equation(DataObject):
    """y = f(x), evaluated at each sample of x. Vectors and scalars are referred to by name in
    brackets, e.g. "sin([V1]) * [X2]".
    """
    _type = "equation"
    _schema = {"equation": {"kind": "string"}, "x": {"kind": "handle", "of": "vector"}, "interpolate": {"kind": "bool"}, "x_out": {"kind": "handle", "of": "vector"}, "y_out": {"kind": "handle", "of": "vector"}}

    @property
    def equation(self) -> str:
        """The expression, e.g. "sin(x) * [X2]". x is the x vector; other vectors and scalars are
        referred to by handle or name in brackets.
        """
        return self._get("equation")

    @equation.setter
    def equation(self, value: str) -> None:
        self._set("equation", value)

    @property
    def x(self) -> "Vector":
        """The vector the equation is evaluated at."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def interpolate(self) -> bool:
        """Interpolate vectors of other lengths to x's length. Default: True."""
        return self._get("interpolate")

    @interpolate.setter
    def interpolate(self, value: bool) -> None:
        self._set("interpolate", value)

    @property
    def x_out(self) -> "Vector":
        """Output: the x values (a copy of x, or x interpolated). Read-only."""
        return self._get("x_out")

    @property
    def y_out(self) -> "Vector":
        """Output: the equation's values. Read-only."""
        return self._get("y_out")

class EventMonitor(DataObject):
    """Evaluates an expression at every new sample and logs the samples where it is True (non-
    zero), at full data rate. A client polls matches to learn how many were found.
    """
    _type = "event_monitor"
    _schema = {"expression": {"kind": "string"}, "description": {"kind": "string"}, "level": {"kind": "enum", "values": ["notice", "warning", "error"]}, "log": {"kind": "bool"}, "matches": {"kind": "int"}, "last_match": {"kind": "int"}, "index": {"kind": "handle", "of": "vector"}, "triggered": {"kind": "handle", "of": "vector"}}

    @property
    def expression(self) -> str:
        """An equation in kst's syntax, True where non-zero, e.g. "[TEMP_BATT] > 45"."""
        return self._get("expression")

    @expression.setter
    def expression(self, value: str) -> None:
        self._set("expression", value)

    @property
    def description(self) -> str:
        """Text of the log message (the expression if empty). Default: ""."""
        return self._get("description")

    @description.setter
    def description(self, value: str) -> None:
        self._set("description", value)

    @property
    def level(self) -> Literal["notice", "warning", "error"]:
        """Log level of its messages. Default: "warning"."""
        return self._get("level")

    @level.setter
    def level(self, value: Literal["notice", "warning", "error"]) -> None:
        self._set("level", value)

    @property
    def log(self) -> bool:
        """Write a message to kst's log when it finds matches. Default: True."""
        return self._get("log")

    @log.setter
    def log(self, value: bool) -> None:
        self._set("log", value)

    @property
    def matches(self) -> int:
        """Matching samples found since it was created. Only grows: compare with the value read
        last time to know how many are new. Read-only.
        """
        return self._get("matches")

    @property
    def last_match(self) -> int:
        """Sample index of the latest match; -1 if none. Read-only."""
        return self._get("last_match")

    @property
    def index(self) -> "Vector":
        """Read-only."""
        return self._get("index")

    @property
    def triggered(self) -> "Vector":
        """Read-only."""
        return self._get("triggered")

class ExponentialFilter(Filter):
    """Computes the exponential of an input vector."""
    _type = "exponential_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "alpha": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def alpha(self) -> "Scalar":
        """Smoothing factor, 0 to 1."""
        return self._get("alpha")

    @alpha.setter
    def alpha(self, value: Union["Scalar", float]) -> None:
        self._set("alpha", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class Fit(Plugin):
    """A fit of a function to y(x). Besides the outputs listed, 'outputs' has one scalar per fitted
    parameter, named as in parameter_names.

    Abstract: objects of its subtypes have it.
    """
    _type = "fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "parameter_names": {"items": {"kind": "string"}, "kind": "list"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def parameter_names(self) -> List[str]:
        """kst's names of the fitted parameters, in the order of the parameters vector, e.g. ["A",
        "\\\\sigma", "x_o", "C"]. Empty until the fit has been computed. Read-only.
        """
        return self._get("parameter_names")

class ExponentialFit(Fit):
    """Generates an exponential fit for a set of data."""
    _type = "exponential_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class ExponentialWeightedFit(Fit):
    """Generates an exponential weighted fit for a set of data."""
    _type = "exponential_weighted_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "weights": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def weights(self) -> "Vector":
        """The weight of each sample of y."""
        return self._get("weights")

    @weights.setter
    def weights(self, value: "Vector") -> None:
        self._set("weights", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class FlagFilter(Filter):
    """Outputs the input vector flagged NaN when flag is non-zero."""
    _type = "flag_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "flag": {"kind": "handle", "of": "vector"}, "mask": {"kind": "int"}, "valid_is_zero": {"kind": "bool"}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def flag(self) -> "Vector":
        """The flags: the output is NaN where a flag is set."""
        return self._get("flag")

    @flag.setter
    def flag(self, value: "Vector") -> None:
        self._set("flag", value)

    @property
    def mask(self) -> int:
        """Bits of the flag that count. Default: 65535."""
        return self._get("mask")

    @mask.setter
    def mask(self, value: int) -> None:
        self._set("mask", value)

    @property
    def valid_is_zero(self) -> bool:
        """A sample is valid where the masked flag is 0 (otherwise where it is not 0). Default:
        True.
        """
        return self._get("valid_is_zero")

    @valid_is_zero.setter
    def valid_is_zero(self, value: bool) -> None:
        self._set("valid_is_zero", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class GaussianFit(Fit):
    """Generates a gaussian fit for a set of data."""
    _type = "gaussian_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "offset": {"kind": "handle", "of": "scalar", "or_value": True}, "force_offset": {"kind": "bool"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def offset(self) -> "Scalar":
        """The offset used when force_offset is set. Default: 0."""
        return self._get("offset")

    @offset.setter
    def offset(self, value: Union["Scalar", float]) -> None:
        self._set("offset", value)

    @property
    def force_offset(self) -> bool:
        """Fix the offset at offset instead of fitting it. Default: False."""
        return self._get("force_offset")

    @force_offset.setter
    def force_offset(self, value: bool) -> None:
        self._set("force_offset", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class GaussianWeightedFit(Fit):
    """Generates a gaussian weighted fit for a set of data."""
    _type = "gaussian_weighted_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "weights": {"kind": "handle", "of": "vector"}, "offset": {"kind": "handle", "of": "scalar", "or_value": True}, "force_offset": {"kind": "bool"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def weights(self) -> "Vector":
        """The weight of each sample of y."""
        return self._get("weights")

    @weights.setter
    def weights(self, value: "Vector") -> None:
        self._set("weights", value)

    @property
    def offset(self) -> "Scalar":
        """The offset used when force_offset is set. Default: 0."""
        return self._get("offset")

    @offset.setter
    def offset(self, value: Union["Scalar", float]) -> None:
        self._set("offset", value)

    @property
    def force_offset(self) -> bool:
        """Fix the offset at offset instead of fitting it. Default: False."""
        return self._get("force_offset")

    @force_offset.setter
    def force_offset(self, value: bool) -> None:
        self._set("force_offset", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class GeneratedVector(Vector):
    """Evenly spaced values from 'from' to 'to'."""
    _type = "generated_vector"
    _schema = {"from": {"kind": "float"}, "to": {"kind": "float"}, "num_samples": {"kind": "int"}}

    @property
    def from_(self) -> float:
        """First value. Default: 0."""
        return self._get("from")

    @from_.setter
    def from_(self, value: float) -> None:
        self._set("from", value)

    @property
    def to(self) -> float:
        """Last value. Default: 1."""
        return self._get("to")

    @to.setter
    def to(self, value: float) -> None:
        self._set("to", value)

    @property
    def num_samples(self) -> int:
        """Number of values, at least 2. Default: 100."""
        return self._get("num_samples")

    @num_samples.setter
    def num_samples(self, value: int) -> None:
        self._set("num_samples", value)

class GenericFilter(Plugin):
    """Generates a discrete filter from a continuous-time definition."""
    _type = "generic_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "sample_time": {"kind": "handle", "of": "scalar", "or_value": True}, "numerator": {"kind": "handle", "of": "string", "or_value": True}, "denominator": {"kind": "handle", "of": "string", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def sample_time(self) -> "Scalar":
        """Sampling interval. Default: 0."""
        return self._get("sample_time")

    @sample_time.setter
    def sample_time(self, value: Union["Scalar", float]) -> None:
        self._set("sample_time", value)

    @property
    def numerator(self) -> "String":
        """Numerator of the transfer function: polynomial coefficients in s, separated by '"""
        return self._get("numerator")

    @numerator.setter
    def numerator(self, value: Union["String", str]) -> None:
        self._set("numerator", value)

    @property
    def denominator(self) -> "String":
        """Denominator of the transfer function: polynomial coefficients in s, separated by '"""
        return self._get("denominator")

    @denominator.setter
    def denominator(self, value: Union["String", str]) -> None:
        self._set("denominator", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class GradientFit(Fit):
    """Generates a gradient fit for a set of data."""
    _type = "gradient_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "lo": {"kind": "handle", "of": "vector"}, "hi": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the variance of the gradient, in the first element. Read-only."""
        return self._get("covariance")

    @property
    def lo(self) -> "Vector":
        """Output: the fit minus one standard deviation, at each sample of x. Read-only."""
        return self._get("lo")

    @property
    def hi(self) -> "Vector":
        """Output: the fit plus one standard deviation, at each sample of x. Read-only."""
        return self._get("hi")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class GradientWeightedFit(Fit):
    """Generates a gradient weighted fit for a set of data."""
    _type = "gradient_weighted_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "weights": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "lo": {"kind": "handle", "of": "vector"}, "hi": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def weights(self) -> "Vector":
        """The weight of each sample of y."""
        return self._get("weights")

    @weights.setter
    def weights(self, value: "Vector") -> None:
        self._set("weights", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the variance of the gradient, in the first element. Read-only."""
        return self._get("covariance")

    @property
    def lo(self) -> "Vector":
        """Output: the fit minus one standard deviation, at each sample of x. Read-only."""
        return self._get("lo")

    @property
    def hi(self) -> "Vector":
        """Output: the fit plus one standard deviation, at each sample of x. Read-only."""
        return self._get("hi")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class HighPassFilter(Filter):
    """Filters a vector with a zero phase high pass filter with a butterworth amplitude response."""
    _type = "high_pass_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "cutoff": {"kind": "handle", "of": "scalar", "or_value": True}, "order": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def cutoff(self) -> "Scalar":
        """Cutoff frequency as a fraction of the sample rate. Default: 0.02."""
        return self._get("cutoff")

    @cutoff.setter
    def cutoff(self, value: Union["Scalar", float]) -> None:
        self._set("cutoff", value)

    @property
    def order(self) -> "Scalar":
        """Order of the Butterworth filter. Default: 4."""
        return self._get("order")

    @order.setter
    def order(self, value: Union["Scalar", float]) -> None:
        self._set("order", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class Histogram(DataObject):
    """A histogram of a vector."""
    _type = "histogram"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "num_bins": {"kind": "int"}, "range": {"kind": "range"}, "auto_range": {"kind": "bool"}, "normalization": {"kind": "enum", "values": ["number", "percent", "fraction", "peak_one"]}, "bins": {"kind": "handle", "of": "vector"}, "counts": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The vector to histogram."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def num_bins(self) -> int:
        """Default: chosen from the vector."""
        return self._get("num_bins")

    @num_bins.setter
    def num_bins(self, value: int) -> None:
        self._set("num_bins", value)

    @property
    def range(self) -> Tuple[float, float]:
        """Default: the vector's range."""
        return self._get("range")

    @range.setter
    def range(self, value: Tuple[float, float]) -> None:
        self._set("range", value)

    @property
    def auto_range(self) -> bool:
        """Recompute bins and range whenever the vector changes. Default: False."""
        return self._get("auto_range")

    @auto_range.setter
    def auto_range(self, value: bool) -> None:
        self._set("auto_range", value)

    @property
    def normalization(self) -> Literal["number", "percent", "fraction", "peak_one"]:
        """How counts are scaled: number (the count in each bin), percent, fraction, or peak_one
        (the largest bin is 1). Default: "number".
        """
        return self._get("normalization")

    @normalization.setter
    def normalization(self, value: Literal["number", "percent", "fraction", "peak_one"]) -> None:
        self._set("normalization", value)

    @property
    def bins(self) -> "Vector":
        """Output: the bin centres. Read-only."""
        return self._get("bins")

    @property
    def counts(self) -> "Vector":
        """Output: the (normalized) counts. Read-only."""
        return self._get("counts")

class Image(Relation):
    """A matrix shown as a colour map, contours, or both. Add it to a plot with plot.add."""
    _type = "image"
    _schema = {"matrix": {"kind": "handle", "of": "matrix"}, "has_color_map": {"kind": "bool"}, "palette": {"kind": "enum", "values": ["grayscale", "red_temperature", "spectrum", "eos_a", "eos_b", "kst_colors", "spectrum_cyclical", "hot_cold"]}, "z_range": {"kind": "range"}, "z_auto": {"kind": "bool"}, "has_contours": {"kind": "bool"}, "num_contours": {"kind": "int"}, "contour_color": {"kind": "color"}, "contour_width": {"kind": "int"}}

    @property
    def matrix(self) -> "Matrix":
        """The matrix shown."""
        return self._get("matrix")

    @matrix.setter
    def matrix(self, value: "Matrix") -> None:
        self._set("matrix", value)

    @property
    def has_color_map(self) -> bool:
        """Show the values as colours (with palette). Default: True."""
        return self._get("has_color_map")

    @has_color_map.setter
    def has_color_map(self, value: bool) -> None:
        self._set("has_color_map", value)

    @property
    def palette(self) -> Literal["grayscale", "red_temperature", "spectrum", "eos_a", "eos_b", "kst_colors", "spectrum_cyclical", "hot_cold"]:
        """The colour palette. Default: "grayscale"."""
        return self._get("palette")

    @palette.setter
    def palette(self, value: Literal["grayscale", "red_temperature", "spectrum", "eos_a", "eos_b", "kst_colors", "spectrum_cyclical", "hot_cold"]) -> None:
        self._set("palette", value)

    @property
    def z_range(self) -> Tuple[float, float]:
        """Values mapped to the ends of the palette. Setting it turns z_auto off."""
        return self._get("z_range")

    @z_range.setter
    def z_range(self, value: Tuple[float, float]) -> None:
        self._set("z_range", value)

    @property
    def z_auto(self) -> bool:
        """The colour scale follows the data's minimum and maximum at every update. Default: True."""
        return self._get("z_auto")

    @z_auto.setter
    def z_auto(self, value: bool) -> None:
        self._set("z_auto", value)

    @property
    def has_contours(self) -> bool:
        """Draw contour lines. Default: False."""
        return self._get("has_contours")

    @has_contours.setter
    def has_contours(self, value: bool) -> None:
        self._set("has_contours", value)

    @property
    def num_contours(self) -> int:
        """Number of contour levels, evenly spaced. Default: 10."""
        return self._get("num_contours")

    @num_contours.setter
    def num_contours(self, value: int) -> None:
        self._set("num_contours", value)

    @property
    def contour_color(self) -> str:
        """Colour of the contour lines. Default: "#ff0000"."""
        return self._get("contour_color")

    @contour_color.setter
    def contour_color(self, value: str) -> None:
        self._set("contour_color", value)

    @property
    def contour_width(self) -> int:
        """Width of the contour lines; -1 makes it vary with the level. Default: 0."""
        return self._get("contour_width")

    @contour_width.setter
    def contour_width(self, value: int) -> None:
        self._set("contour_width", value)

    def z_range_spike_insensitive(self, *, fraction: float = UNSET) -> None:
        """Sets z_range once from the data, ignoring the given fraction of outliers at each end
        (the dialog's Smart button). Turns z_auto off.
        """
        self._call_method("z_range_spike_insensitive", {"fraction": fraction})

class InterpolationAkima(Plugin):
    """Generates a non-rounded Akima interpolation for a set of data."""
    _type = "interpolation_akima"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_new": {"kind": "handle", "of": "vector"}, "y_interpolated": {"kind": "handle", "of": "vector"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def x_new(self) -> "Vector":
        """The x values to interpolate at."""
        return self._get("x_new")

    @x_new.setter
    def x_new(self, value: "Vector") -> None:
        self._set("x_new", value)

    @property
    def y_interpolated(self) -> "Vector":
        """Output. Read-only."""
        return self._get("y_interpolated")

class InterpolationAkimaPeriodic(Plugin):
    """Generates a non-rounded periodic Akima interpolation for a set of data."""
    _type = "interpolation_akima_periodic"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_new": {"kind": "handle", "of": "vector"}, "y_interpolated": {"kind": "handle", "of": "vector"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def x_new(self) -> "Vector":
        """The x values to interpolate at."""
        return self._get("x_new")

    @x_new.setter
    def x_new(self, value: "Vector") -> None:
        self._set("x_new", value)

    @property
    def y_interpolated(self) -> "Vector":
        """Output. Read-only."""
        return self._get("y_interpolated")

class InterpolationCubicSpline(Plugin):
    """Generates a spline interpolation for a set of data."""
    _type = "interpolation_cubic_spline"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_new": {"kind": "handle", "of": "vector"}, "y_interpolated": {"kind": "handle", "of": "vector"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def x_new(self) -> "Vector":
        """The x values to interpolate at."""
        return self._get("x_new")

    @x_new.setter
    def x_new(self, value: "Vector") -> None:
        self._set("x_new", value)

    @property
    def y_interpolated(self) -> "Vector":
        """Output. Read-only."""
        return self._get("y_interpolated")

class InterpolationCubicSplinePeriodic(Plugin):
    """Generates a cubic spline interpolation for a set of data."""
    _type = "interpolation_cubic_spline_periodic"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_new": {"kind": "handle", "of": "vector"}, "y_interpolated": {"kind": "handle", "of": "vector"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def x_new(self) -> "Vector":
        """The x values to interpolate at."""
        return self._get("x_new")

    @x_new.setter
    def x_new(self, value: "Vector") -> None:
        self._set("x_new", value)

    @property
    def y_interpolated(self) -> "Vector":
        """Output. Read-only."""
        return self._get("y_interpolated")

class InterpolationLinear(Plugin):
    """Generates a linear interpolation for a set of data."""
    _type = "interpolation_linear"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_new": {"kind": "handle", "of": "vector"}, "y_interpolated": {"kind": "handle", "of": "vector"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def x_new(self) -> "Vector":
        """The x values to interpolate at."""
        return self._get("x_new")

    @x_new.setter
    def x_new(self, value: "Vector") -> None:
        self._set("x_new", value)

    @property
    def y_interpolated(self) -> "Vector":
        """Output. Read-only."""
        return self._get("y_interpolated")

class InterpolationPolynomial(Plugin):
    """Generates a polynomial interpolation for a set of data."""
    _type = "interpolation_polynomial"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_new": {"kind": "handle", "of": "vector"}, "y_interpolated": {"kind": "handle", "of": "vector"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def x_new(self) -> "Vector":
        """The x values to interpolate at."""
        return self._get("x_new")

    @x_new.setter
    def x_new(self, value: "Vector") -> None:
        self._set("x_new", value)

    @property
    def y_interpolated(self) -> "Vector":
        """Output. Read-only."""
        return self._get("y_interpolated")

class IpcSource(DataSource):
    """An IPC data source, IPC:<name>: data a client streams into kst (stream.open, stream.append).
    file is "IPC:<name>"; it can be made before any producer has opened the source, and fills in
    when one does. Its producer sets everything else.
    """
    _type = "ipc_source"
    _schema = {"stream_name": {"kind": "string"}, "initialized": {"kind": "bool"}, "producer": {"kind": "bool"}, "run": {"kind": "int"}, "first_frame": {"kind": "int"}, "buffer": {"kind": "object"}, "buffer_used": {"kind": "int"}}

    @property
    def stream_name(self) -> str:
        """<name> of IPC:<name>. Read-only."""
        return self._get("stream_name")

    @property
    def initialized(self) -> bool:
        """A producer has opened it (False for a source a session refers to before any producer
        made it). Read-only.
        """
        return self._get("initialized")

    @property
    def producer(self) -> bool:
        """A producer is connected. Read-only."""
        return self._get("producer")

    @property
    def run(self) -> int:
        """Grows each time the producer (re)initializes it; frames then start again at 0. Read-
        only.
        """
        return self._get("run")

    @property
    def first_frame(self) -> int:
        """Oldest frame held; earlier frames were dropped from the buffer and read as NaN. Read-
        only.
        """
        return self._get("first_frame")

    @property
    def buffer(self) -> Dict[str, Any]:
        """The buffer size the producer chose: {"frames": n, "bytes": None} or {"frames": None,
        "bytes": n}. Read-only.
        """
        return self._get("buffer")

    @property
    def buffer_used(self) -> int:
        """Bytes of samples held now. Read-only."""
        return self._get("buffer_used")

class KneeFrequencyFit(Fit):
    """Generates a knee frequency fit for a set of data."""
    _type = "knee_frequency_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "max_red_noise_frequency": {"kind": "handle", "of": "scalar", "or_value": True}, "min_white_noise_frequency": {"kind": "handle", "of": "scalar", "or_value": True}, "white_noise_c": {"kind": "handle", "of": "scalar", "or_value": True}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def max_red_noise_frequency(self) -> "Scalar":
        """Highest frequency of the 1/f^a part."""
        return self._get("max_red_noise_frequency")

    @max_red_noise_frequency.setter
    def max_red_noise_frequency(self, value: Union["Scalar", float]) -> None:
        self._set("max_red_noise_frequency", value)

    @property
    def min_white_noise_frequency(self) -> "Scalar":
        """Lowest frequency of the white-noise part."""
        return self._get("min_white_noise_frequency")

    @min_white_noise_frequency.setter
    def min_white_noise_frequency(self, value: Union["Scalar", float]) -> None:
        self._set("min_white_noise_frequency", value)

    @property
    def white_noise_c(self) -> "Scalar":
        """Initial guess of the white-noise level."""
        return self._get("white_noise_c")

    @white_noise_c.setter
    def white_noise_c(self, value: Union["Scalar", float]) -> None:
        self._set("white_noise_c", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

class Label(ViewItem):
    """Text on a tab, in kst's label syntax. Its size follows the text and the font."""
    _type = "label"
    _schema = {"fill_color": {"kind": "color"}, "fill_style": {"kind": "enum", "values": ["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]}, "stroke_width": {"kind": "float"}, "stroke_color": {"kind": "color"}, "stroke_style": {"kind": "enum", "values": ["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "stroke_join": {"kind": "enum", "values": ["miter", "bevel", "round"]}, "stroke_cap": {"kind": "enum", "values": ["flat", "square", "round"]}, "text": {"kind": "string"}, "font_family": {"kind": "string"}, "font_size": {"kind": "float"}, "font_color": {"kind": "color"}, "bold": {"kind": "bool"}, "italic": {"kind": "bool"}, "fix_left": {"kind": "bool"}}

    @property
    def fill_color(self) -> str:
        """Fill colour. Default: kst's default for this kind of item."""
        return self._get("fill_color")

    @fill_color.setter
    def fill_color(self, value: str) -> None:
        self._set("fill_color", value)

    @property
    def fill_style(self) -> Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]:
        """Fill pattern: none, solid, or one of Qt's patterns. Default: kst's default for this kind
        of item.
        """
        return self._get("fill_style")

    @fill_style.setter
    def fill_style(self, value: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]) -> None:
        self._set("fill_style", value)

    @property
    def stroke_width(self) -> float:
        """Width of the outline (or of the line), in the dialog's units."""
        return self._get("stroke_width")

    @stroke_width.setter
    def stroke_width(self, value: float) -> None:
        self._set("stroke_width", value)

    @property
    def stroke_color(self) -> str:
        """Colour of the outline (or of the line)."""
        return self._get("stroke_color")

    @stroke_color.setter
    def stroke_color(self, value: str) -> None:
        self._set("stroke_color", value)

    @property
    def stroke_style(self) -> Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]:
        """Outline (or line) style; none draws no outline."""
        return self._get("stroke_style")

    @stroke_style.setter
    def stroke_style(self, value: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]) -> None:
        self._set("stroke_style", value)

    @property
    def stroke_join(self) -> Literal["miter", "bevel", "round"]:
        """How outline corners are joined."""
        return self._get("stroke_join")

    @stroke_join.setter
    def stroke_join(self, value: Literal["miter", "bevel", "round"]) -> None:
        self._set("stroke_join", value)

    @property
    def stroke_cap(self) -> Literal["flat", "square", "round"]:
        """How line ends are drawn."""
        return self._get("stroke_cap")

    @stroke_cap.setter
    def stroke_cap(self, value: Literal["flat", "square", "round"]) -> None:
        self._set("stroke_cap", value)

    @property
    def text(self) -> str:
        """The text, as typed in the label dialog: x^2, \\alpha, \\textbf{...}, and references such
        as [V1:Max] to scalars, strings and vector statistics, which update with the data.
        """
        return self._get("text")

    @text.setter
    def text(self, value: str) -> None:
        self._set("text", value)

    @property
    def font_family(self) -> str:
        """Font family of the text; "" = kst's default font."""
        return self._get("font_family")

    @font_family.setter
    def font_family(self, value: str) -> None:
        self._set("font_family", value)

    @property
    def font_size(self) -> float:
        """Font size of the text, in points as in the dialog (kst scales fonts with the window
        size).
        """
        return self._get("font_size")

    @font_size.setter
    def font_size(self, value: float) -> None:
        self._set("font_size", value)

    @property
    def font_color(self) -> str:
        """Text colour of the text."""
        return self._get("font_color")

    @font_color.setter
    def font_color(self, value: str) -> None:
        self._set("font_color", value)

    @property
    def bold(self) -> bool:
        """Bold text."""
        return self._get("bold")

    @bold.setter
    def bold(self, value: bool) -> None:
        self._set("bold", value)

    @property
    def italic(self) -> bool:
        """Italic text."""
        return self._get("italic")

    @italic.setter
    def italic(self, value: bool) -> None:
        self._set("italic", value)

    @property
    def fix_left(self) -> bool:
        """When the text changes, keep the left edge in place (otherwise the right edge)."""
        return self._get("fix_left")

    @fix_left.setter
    def fix_left(self, value: bool) -> None:
        self._set("fix_left", value)

class Legend(ViewItem):
    """A plot's legend; a plot has at most one (creating it on a plot that has one returns that
    one). Deleting it hides it.
    """
    _type = "legend"
    _schema = {"plot": {"kind": "handle", "of": "plot"}, "fill_color": {"kind": "color"}, "fill_style": {"kind": "enum", "values": ["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]}, "stroke_width": {"kind": "float"}, "stroke_color": {"kind": "color"}, "stroke_style": {"kind": "enum", "values": ["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "stroke_join": {"kind": "enum", "values": ["miter", "bevel", "round"]}, "stroke_cap": {"kind": "enum", "values": ["flat", "square", "round"]}, "title": {"kind": "string"}, "vertical": {"kind": "bool"}, "auto_contents": {"kind": "bool"}, "relations": {"items": {"kind": "handle", "of": "relation"}, "kind": "list"}, "font_family": {"kind": "string"}, "font_size": {"kind": "float"}, "font_color": {"kind": "color"}, "bold": {"kind": "bool"}, "italic": {"kind": "bool"}}

    @property
    def plot(self) -> "Plot":
        """The plot whose legend it is. Set at creation only."""
        return self._get("plot")

    @property
    def fill_color(self) -> str:
        """Fill colour. Default: kst's default for this kind of item."""
        return self._get("fill_color")

    @fill_color.setter
    def fill_color(self, value: str) -> None:
        self._set("fill_color", value)

    @property
    def fill_style(self) -> Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]:
        """Fill pattern: none, solid, or one of Qt's patterns. Default: kst's default for this kind
        of item.
        """
        return self._get("fill_style")

    @fill_style.setter
    def fill_style(self, value: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]) -> None:
        self._set("fill_style", value)

    @property
    def stroke_width(self) -> float:
        """Width of the outline (or of the line), in the dialog's units."""
        return self._get("stroke_width")

    @stroke_width.setter
    def stroke_width(self, value: float) -> None:
        self._set("stroke_width", value)

    @property
    def stroke_color(self) -> str:
        """Colour of the outline (or of the line)."""
        return self._get("stroke_color")

    @stroke_color.setter
    def stroke_color(self, value: str) -> None:
        self._set("stroke_color", value)

    @property
    def stroke_style(self) -> Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]:
        """Outline (or line) style; none draws no outline."""
        return self._get("stroke_style")

    @stroke_style.setter
    def stroke_style(self, value: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]) -> None:
        self._set("stroke_style", value)

    @property
    def stroke_join(self) -> Literal["miter", "bevel", "round"]:
        """How outline corners are joined."""
        return self._get("stroke_join")

    @stroke_join.setter
    def stroke_join(self, value: Literal["miter", "bevel", "round"]) -> None:
        self._set("stroke_join", value)

    @property
    def stroke_cap(self) -> Literal["flat", "square", "round"]:
        """How line ends are drawn."""
        return self._get("stroke_cap")

    @stroke_cap.setter
    def stroke_cap(self, value: Literal["flat", "square", "round"]) -> None:
        self._set("stroke_cap", value)

    @property
    def title(self) -> str:
        """A title above the entries; "" = none. Default: ""."""
        return self._get("title")

    @title.setter
    def title(self, value: str) -> None:
        self._set("title", value)

    @property
    def vertical(self) -> bool:
        """Entries one under another (otherwise side by side). Default: True."""
        return self._get("vertical")

    @vertical.setter
    def vertical(self, value: bool) -> None:
        self._set("vertical", value)

    @property
    def auto_contents(self) -> bool:
        """List every curve and image in the plot. Setting relations turns it off. Default: True."""
        return self._get("auto_contents")

    @auto_contents.setter
    def auto_contents(self, value: bool) -> None:
        self._set("auto_contents", value)

    @property
    def relations(self) -> List["Relation"]:
        """The curves and images listed, in order (with auto_contents, the plot's)."""
        return self._get("relations")

    @relations.setter
    def relations(self, value: List["Relation"]) -> None:
        self._set("relations", value)

    @property
    def font_family(self) -> str:
        """Font family of the entries; "" = kst's default font."""
        return self._get("font_family")

    @font_family.setter
    def font_family(self, value: str) -> None:
        self._set("font_family", value)

    @property
    def font_size(self) -> float:
        """Font size of the entries, in points as in the dialog (kst scales fonts with the window
        size).
        """
        return self._get("font_size")

    @font_size.setter
    def font_size(self, value: float) -> None:
        self._set("font_size", value)

    @property
    def font_color(self) -> str:
        """Text colour of the entries."""
        return self._get("font_color")

    @font_color.setter
    def font_color(self, value: str) -> None:
        self._set("font_color", value)

    @property
    def bold(self) -> bool:
        """Bold text."""
        return self._get("bold")

    @bold.setter
    def bold(self, value: bool) -> None:
        self._set("bold", value)

    @property
    def italic(self) -> bool:
        """Italic text."""
        return self._get("italic")

    @italic.setter
    def italic(self, value: bool) -> None:
        self._set("italic", value)

class LineFit(Plugin):
    """Generates a line of best fit for a set of data."""
    _type = "line_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_interpolated": {"kind": "handle", "of": "vector"}, "y_interpolated": {"kind": "handle", "of": "vector"}, "a": {"kind": "handle", "of": "scalar"}, "b": {"kind": "handle", "of": "scalar"}, "chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def x_interpolated(self) -> "Vector":
        """Output. Read-only."""
        return self._get("x_interpolated")

    @property
    def y_interpolated(self) -> "Vector":
        """Output. Read-only."""
        return self._get("y_interpolated")

    @property
    def a(self) -> "Scalar":
        """Output: the intercept. Read-only."""
        return self._get("a")

    @property
    def b(self) -> "Scalar":
        """Output: the slope. Read-only."""
        return self._get("b")

    @property
    def chi2(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("chi2")

class LinearFit(Fit):
    """Generates a linear fit for a set of data."""
    _type = "linear_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "lo": {"kind": "handle", "of": "vector"}, "hi": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance of the intercept and gradient, as (c00, c01, c11). Read-only."""
        return self._get("covariance")

    @property
    def lo(self) -> "Vector":
        """Output: the fit minus one standard deviation, at each sample of x. Read-only."""
        return self._get("lo")

    @property
    def hi(self) -> "Vector":
        """Output: the fit plus one standard deviation, at each sample of x. Read-only."""
        return self._get("hi")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class LinearWeightedFit(Fit):
    """Generates a linear weighted fit for a set of data."""
    _type = "linear_weighted_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "weights": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "lo": {"kind": "handle", "of": "vector"}, "hi": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def weights(self) -> "Vector":
        """The weight of each sample of y."""
        return self._get("weights")

    @weights.setter
    def weights(self, value: "Vector") -> None:
        self._set("weights", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance of the intercept and gradient, as (c00, c01, c11). Read-only."""
        return self._get("covariance")

    @property
    def lo(self) -> "Vector":
        """Output: the fit minus one standard deviation, at each sample of x. Read-only."""
        return self._get("lo")

    @property
    def hi(self) -> "Vector":
        """Output: the fit plus one standard deviation, at each sample of x. Read-only."""
        return self._get("hi")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class LockIn(Plugin):
    """Lock-In amplifies Input using a Reference carrier wave"""
    _type = "lock_in"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "reference": {"kind": "handle", "of": "vector"}, "result": {"kind": "handle", "of": "vector"}, "normalized_reference": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def reference(self) -> "Vector":
        """Input."""
        return self._get("reference")

    @reference.setter
    def reference(self, value: "Vector") -> None:
        self._set("reference", value)

    @property
    def result(self) -> "Vector":
        """Output. Read-only."""
        return self._get("result")

    @property
    def normalized_reference(self) -> "Vector":
        """Output. Read-only."""
        return self._get("normalized_reference")

class LorentzianFit(Fit):
    """Generates a lorentzian fit for a set of data."""
    _type = "lorentzian_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class LorentzianWeightedFit(Fit):
    """Generates a lorentzian weighted fit for a set of data."""
    _type = "lorentzian_weighted_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "weights": {"kind": "handle", "of": "vector"}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def weights(self) -> "Vector":
        """The weight of each sample of y."""
        return self._get("weights")

    @weights.setter
    def weights(self, value: "Vector") -> None:
        self._set("weights", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class LowPassFilter(Filter):
    """Filters a vector with a zero phase low pass filter with a butterworth amplitude response."""
    _type = "low_pass_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "cutoff": {"kind": "handle", "of": "scalar", "or_value": True}, "order": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def cutoff(self) -> "Scalar":
        """Cutoff frequency as a fraction of the sample rate. Default: 0.1."""
        return self._get("cutoff")

    @cutoff.setter
    def cutoff(self, value: Union["Scalar", float]) -> None:
        self._set("cutoff", value)

    @property
    def order(self) -> "Scalar":
        """Order of the Butterworth filter. Default: 4."""
        return self._get("order")

    @order.setter
    def order(self, value: Union["Scalar", float]) -> None:
        self._set("order", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class MovingAverage(Filter):
    """Computes the moving average of the input vector."""
    _type = "moving_average"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "samples": {"kind": "handle", "of": "scalar", "or_value": True}, "weighted": {"kind": "bool"}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def samples(self) -> "Scalar":
        """Number of samples averaged."""
        return self._get("samples")

    @samples.setter
    def samples(self, value: Union["Scalar", float]) -> None:
        self._set("samples", value)

    @property
    def weighted(self) -> bool:
        """Weight the samples triangularly instead of equally. Default: False."""
        return self._get("weighted")

    @weighted.setter
    def weighted(self, value: bool) -> None:
        self._set("weighted", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class MovingMedian(Filter):
    """Computes the moving median of the input vector."""
    _type = "moving_median"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "samples": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def samples(self) -> "Scalar":
        """Number of samples of which the median is taken."""
        return self._get("samples")

    @samples.setter
    def samples(self, value: Union["Scalar", float]) -> None:
        self._set("samples", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class NoiseAddition(Plugin):
    """Adds Gaussian noise to a set of data, of a specified standard deviation."""
    _type = "noise_addition"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "sigma": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def sigma(self) -> "Scalar":
        """Standard deviation of the gaussian noise added."""
        return self._get("sigma")

    @sigma.setter
    def sigma(self, value: Union["Scalar", float]) -> None:
        self._set("sigma", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class Periodogram(Plugin):
    """Takes the outputVectorPeriodogram of a given inputVectorData set. The inputVectorData is not
    assumed to be sampled at equal inputVectorTime intervals.
    """
    _type = "periodogram"
    _schema = {"time": {"kind": "handle", "of": "vector"}, "data": {"kind": "handle", "of": "vector"}, "oversampling": {"kind": "handle", "of": "scalar", "or_value": True}, "nyquist_factor": {"kind": "handle", "of": "scalar", "or_value": True}, "frequency": {"kind": "handle", "of": "vector"}, "periodogram": {"kind": "handle", "of": "vector"}}

    @property
    def time(self) -> "Vector":
        """Input."""
        return self._get("time")

    @time.setter
    def time(self, value: "Vector") -> None:
        self._set("time", value)

    @property
    def data(self) -> "Vector":
        """Input."""
        return self._get("data")

    @data.setter
    def data(self, value: "Vector") -> None:
        self._set("data", value)

    @property
    def oversampling(self) -> "Scalar":
        """Oversampling factor of the frequencies."""
        return self._get("oversampling")

    @oversampling.setter
    def oversampling(self, value: Union["Scalar", float]) -> None:
        self._set("oversampling", value)

    @property
    def nyquist_factor(self) -> "Scalar":
        """Highest frequency, as a multiple of the average Nyquist frequency."""
        return self._get("nyquist_factor")

    @nyquist_factor.setter
    def nyquist_factor(self, value: Union["Scalar", float]) -> None:
        self._set("nyquist_factor", value)

    @property
    def frequency(self) -> "Vector":
        """Output: the frequencies. Read-only."""
        return self._get("frequency")

    @property
    def periodogram(self) -> "Vector":
        """Output. Read-only."""
        return self._get("periodogram")

class Phase(Plugin):
    """Phases a given data set to the specified period and zero outputVectorPhase."""
    _type = "phase"
    _schema = {"time": {"kind": "handle", "of": "vector"}, "data": {"kind": "handle", "of": "vector"}, "period": {"kind": "handle", "of": "scalar", "or_value": True}, "zero_phase": {"kind": "handle", "of": "scalar", "or_value": True}, "phase": {"kind": "handle", "of": "vector"}, "data_out": {"kind": "handle", "of": "vector"}}

    @property
    def time(self) -> "Vector":
        """Input."""
        return self._get("time")

    @time.setter
    def time(self, value: "Vector") -> None:
        self._set("time", value)

    @property
    def data(self) -> "Vector":
        """Input."""
        return self._get("data")

    @data.setter
    def data(self, value: "Vector") -> None:
        self._set("data", value)

    @property
    def period(self) -> "Scalar":
        """Period to fold with, in units of time."""
        return self._get("period")

    @period.setter
    def period(self, value: Union["Scalar", float]) -> None:
        self._set("period", value)

    @property
    def zero_phase(self) -> "Scalar":
        """Time at which the phase is 0."""
        return self._get("zero_phase")

    @zero_phase.setter
    def zero_phase(self, value: Union["Scalar", float]) -> None:
        self._set("zero_phase", value)

    @property
    def phase(self) -> "Vector":
        """Output. Read-only."""
        return self._get("phase")

    @property
    def data_out(self) -> "Vector":
        """Output: data, ordered by phase. Read-only."""
        return self._get("data_out")

class Picture(ViewItem):
    """A bitmap picture (PNG, JPEG, ...), stored in the session. Default: 0.2 of the tab wide,
    centred.
    """
    _type = "picture"
    _schema = {"image": {"kind": "image"}}

    @property
    def image(self) -> bytes:
        """The image: a path on kst's machine, or the file's bytes. Reading it gives PNG bytes."""
        return self._get("image")

    @image.setter
    def image(self, value: Union[str, os.PathLike, bytes]) -> None:
        self._set("image", value)

class Plot(ViewItem):
    """A plot. Without pos and size at creation it joins the tab's automatic layout."""
    _type = "plot"
    _schema = {"title": {"kind": "string"}, "x_label": {"kind": "string"}, "y_label": {"kind": "string"}, "x_log": {"kind": "bool"}, "y_log": {"kind": "bool"}, "x_range": {"kind": "range"}, "y_range": {"kind": "range"}, "x_zoom_mode": {"kind": "enum", "values": ["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"]}, "y_zoom_mode": {"kind": "enum", "values": ["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"]}, "show_legend": {"kind": "bool"}, "relations": {"items": {"kind": "handle", "of": "relation"}, "kind": "list"}, "right_label": {"kind": "string"}, "font_family": {"kind": "string"}, "font_size": {"kind": "float"}, "font_color": {"kind": "color"}, "bold": {"kind": "bool"}, "italic": {"kind": "bool"}, "fill_color": {"kind": "color"}, "fill_style": {"kind": "enum", "values": ["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]}, "stroke_width": {"kind": "float"}, "stroke_color": {"kind": "color"}, "stroke_style": {"kind": "enum", "values": ["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "stroke_join": {"kind": "enum", "values": ["miter", "bevel", "round"]}, "stroke_cap": {"kind": "enum", "values": ["flat", "square", "round"]}, "x_reversed": {"kind": "bool"}, "x_time": {"kind": "bool"}, "x_time_interpretation": {"kind": "enum", "values": ["year", "ctime", "jd", "mjd", "rjd", "ait", "excel"]}, "x_time_display": {"kind": "enum", "values": ["year", "yyyy_mm_dd_hh_mm_ss", "dd_mm_yyyy_hh_mm_ss", "text_date", "local_date", "jd", "mjd", "rjd", "custom"]}, "x_time_format": {"kind": "string"}, "x_timezone": {"kind": "string"}, "x_base_offset": {"kind": "enum", "values": ["auto", "on", "off"]}, "x_label_rotation": {"kind": "int"}, "x_major_ticks": {"kind": "enum", "values": ["coarse", "normal", "fine", "very_fine"]}, "x_minor_ticks": {"kind": "int"}, "x_major_grid": {"kind": "bool"}, "x_minor_grid": {"kind": "bool"}, "x_major_grid_color": {"kind": "color"}, "x_minor_grid_color": {"kind": "color"}, "y_reversed": {"kind": "bool"}, "y_time": {"kind": "bool"}, "y_time_interpretation": {"kind": "enum", "values": ["year", "ctime", "jd", "mjd", "rjd", "ait", "excel"]}, "y_time_display": {"kind": "enum", "values": ["year", "yyyy_mm_dd_hh_mm_ss", "dd_mm_yyyy_hh_mm_ss", "text_date", "local_date", "jd", "mjd", "rjd", "custom"]}, "y_time_format": {"kind": "string"}, "y_timezone": {"kind": "string"}, "y_base_offset": {"kind": "enum", "values": ["auto", "on", "off"]}, "y_label_rotation": {"kind": "int"}, "y_major_ticks": {"kind": "enum", "values": ["coarse", "normal", "fine", "very_fine"]}, "y_minor_ticks": {"kind": "int"}, "y_major_grid": {"kind": "bool"}, "y_minor_grid": {"kind": "bool"}, "y_major_grid_color": {"kind": "color"}, "y_minor_grid_color": {"kind": "color"}, "hide_top": {"kind": "bool"}, "hide_bottom": {"kind": "bool"}, "hide_left": {"kind": "bool"}, "hide_right": {"kind": "bool"}, "legend": {"kind": "handle", "nullable": True, "of": "legend"}, "shared_axis_box": {"kind": "handle", "nullable": True, "of": "shared_axis_box"}}

    @property
    def title(self) -> str:
        """"" = automatic. Default: ""."""
        return self._get("title")

    @title.setter
    def title(self, value: str) -> None:
        self._set("title", value)

    @property
    def x_label(self) -> str:
        """"" = automatic. Default: ""."""
        return self._get("x_label")

    @x_label.setter
    def x_label(self, value: str) -> None:
        self._set("x_label", value)

    @property
    def y_label(self) -> str:
        """"" = automatic. Default: ""."""
        return self._get("y_label")

    @y_label.setter
    def y_label(self, value: str) -> None:
        self._set("y_label", value)

    @property
    def x_log(self) -> bool:
        """Logarithmic x axis. Default: False."""
        return self._get("x_log")

    @x_log.setter
    def x_log(self, value: bool) -> None:
        self._set("x_log", value)

    @property
    def y_log(self) -> bool:
        """Logarithmic y axis. Default: False."""
        return self._get("y_log")

    @y_log.setter
    def y_log(self, value: bool) -> None:
        self._set("y_log", value)

    @property
    def x_range(self) -> Tuple[float, float]:
        """The range shown, also while kst autoscales. Setting it makes the x axis fixed."""
        return self._get("x_range")

    @x_range.setter
    def x_range(self, value: Tuple[float, float]) -> None:
        self._set("x_range", value)

    @property
    def y_range(self) -> Tuple[float, float]:
        """The range shown, also while kst autoscales. Setting it makes the y axis fixed."""
        return self._get("y_range")

    @y_range.setter
    def y_range(self, value: Tuple[float, float]) -> None:
        self._set("y_range", value)

    @property
    def x_zoom_mode(self) -> Literal["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"]:
        """How the x axis follows the data: auto, auto_border (auto with a margin), fixed
        (x_range), spike_insensitive, or mean_centered (fixed width, centred on the mean).
        """
        return self._get("x_zoom_mode")

    @x_zoom_mode.setter
    def x_zoom_mode(self, value: Literal["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"]) -> None:
        self._set("x_zoom_mode", value)

    @property
    def y_zoom_mode(self) -> Literal["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"]:
        """How the y axis follows the data: auto, auto_border (auto with a margin), fixed
        (y_range), spike_insensitive, or mean_centered (fixed width, centred on the mean).
        """
        return self._get("y_zoom_mode")

    @y_zoom_mode.setter
    def y_zoom_mode(self, value: Literal["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"]) -> None:
        self._set("y_zoom_mode", value)

    @property
    def show_legend(self) -> bool:
        """Show a legend of the plot's curves. Default: False."""
        return self._get("show_legend")

    @show_legend.setter
    def show_legend(self, value: bool) -> None:
        self._set("show_legend", value)

    @property
    def relations(self) -> List["Relation"]:
        """The curves and images it shows. Read-only."""
        return self._get("relations")

    @property
    def right_label(self) -> str:
        """The label on the right; "" = automatic. Default: ""."""
        return self._get("right_label")

    @right_label.setter
    def right_label(self, value: str) -> None:
        self._set("right_label", value)

    @property
    def font_family(self) -> str:
        """Font family of the plot's labels (those that use the plot's font); "" = kst's default
        font.
        """
        return self._get("font_family")

    @font_family.setter
    def font_family(self, value: str) -> None:
        self._set("font_family", value)

    @property
    def font_size(self) -> float:
        """Font size of the plot's labels (those that use the plot's font), in points as in the
        dialog (kst scales fonts with the window size).
        """
        return self._get("font_size")

    @font_size.setter
    def font_size(self, value: float) -> None:
        self._set("font_size", value)

    @property
    def font_color(self) -> str:
        """Text colour of the plot's labels (those that use the plot's font)."""
        return self._get("font_color")

    @font_color.setter
    def font_color(self, value: str) -> None:
        self._set("font_color", value)

    @property
    def bold(self) -> bool:
        """Bold text."""
        return self._get("bold")

    @bold.setter
    def bold(self, value: bool) -> None:
        self._set("bold", value)

    @property
    def italic(self) -> bool:
        """Italic text."""
        return self._get("italic")

    @italic.setter
    def italic(self, value: bool) -> None:
        self._set("italic", value)

    @property
    def fill_color(self) -> str:
        """Fill colour. Default: kst's default for this kind of item."""
        return self._get("fill_color")

    @fill_color.setter
    def fill_color(self, value: str) -> None:
        self._set("fill_color", value)

    @property
    def fill_style(self) -> Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]:
        """Fill pattern: none, solid, or one of Qt's patterns. Default: kst's default for this kind
        of item.
        """
        return self._get("fill_style")

    @fill_style.setter
    def fill_style(self, value: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"]) -> None:
        self._set("fill_style", value)

    @property
    def stroke_width(self) -> float:
        """Width of the outline (or of the line), in the dialog's units."""
        return self._get("stroke_width")

    @stroke_width.setter
    def stroke_width(self, value: float) -> None:
        self._set("stroke_width", value)

    @property
    def stroke_color(self) -> str:
        """Colour of the outline (or of the line)."""
        return self._get("stroke_color")

    @stroke_color.setter
    def stroke_color(self, value: str) -> None:
        self._set("stroke_color", value)

    @property
    def stroke_style(self) -> Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]:
        """Outline (or line) style; none draws no outline."""
        return self._get("stroke_style")

    @stroke_style.setter
    def stroke_style(self, value: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"]) -> None:
        self._set("stroke_style", value)

    @property
    def stroke_join(self) -> Literal["miter", "bevel", "round"]:
        """How outline corners are joined."""
        return self._get("stroke_join")

    @stroke_join.setter
    def stroke_join(self, value: Literal["miter", "bevel", "round"]) -> None:
        self._set("stroke_join", value)

    @property
    def stroke_cap(self) -> Literal["flat", "square", "round"]:
        """How line ends are drawn."""
        return self._get("stroke_cap")

    @stroke_cap.setter
    def stroke_cap(self, value: Literal["flat", "square", "round"]) -> None:
        self._set("stroke_cap", value)

    @property
    def x_reversed(self) -> bool:
        """The axis runs from high to low (Reversed). Default: False."""
        return self._get("x_reversed")

    @x_reversed.setter
    def x_reversed(self, value: bool) -> None:
        self._set("x_reversed", value)

    @property
    def x_time(self) -> bool:
        """Show the numbers as times (Interpret as), using x_time_interpretation and
        x_time_display. Default: False.
        """
        return self._get("x_time")

    @x_time.setter
    def x_time(self, value: bool) -> None:
        self._set("x_time", value)

    @property
    def x_time_interpretation(self) -> Literal["year", "ctime", "jd", "mjd", "rjd", "ait", "excel"]:
        """What the numbers are: year, ctime (seconds since 1970, UTC), jd, mjd, rjd (Julian
        dates), ait (TAI seconds), excel (days since 1900).
        """
        return self._get("x_time_interpretation")

    @x_time_interpretation.setter
    def x_time_interpretation(self, value: Literal["year", "ctime", "jd", "mjd", "rjd", "ait", "excel"]) -> None:
        self._set("x_time_interpretation", value)

    @property
    def x_time_display(self) -> Literal["year", "yyyy_mm_dd_hh_mm_ss", "dd_mm_yyyy_hh_mm_ss", "text_date", "local_date", "jd", "mjd", "rjd", "custom"]:
        """How times are shown; custom uses x_time_format."""
        return self._get("x_time_display")

    @x_time_display.setter
    def x_time_display(self, value: Literal["year", "yyyy_mm_dd_hh_mm_ss", "dd_mm_yyyy_hh_mm_ss", "text_date", "local_date", "jd", "mjd", "rjd", "custom"]) -> None:
        self._set("x_time_display", value)

    @property
    def x_time_format(self) -> str:
        """Qt date/time format (e.g. "hh:mm:ss"), for x_time_display custom."""
        return self._get("x_time_format")

    @x_time_format.setter
    def x_time_format(self, value: str) -> None:
        self._set("x_time_format", value)

    @property
    def x_timezone(self) -> str:
        """Time zone times are shown in: an IANA name ("Europe/Paris") or "UTC"."""
        return self._get("x_timezone")

    @x_timezone.setter
    def x_timezone(self, value: str) -> None:
        self._set("x_timezone", value)

    @property
    def x_base_offset(self) -> Literal["auto", "on", "off"]:
        """Base / offset mode of the tick labels: auto (when they would be too long), on, off."""
        return self._get("x_base_offset")

    @x_base_offset.setter
    def x_base_offset(self, value: Literal["auto", "on", "off"]) -> None:
        self._set("x_base_offset", value)

    @property
    def x_label_rotation(self) -> int:
        """Rotation of the tick labels, degrees."""
        return self._get("x_label_rotation")

    @x_label_rotation.setter
    def x_label_rotation(self, value: int) -> None:
        self._set("x_label_rotation", value)

    @property
    def x_major_ticks(self) -> Literal["coarse", "normal", "fine", "very_fine"]:
        """Spacing of the major ticks."""
        return self._get("x_major_ticks")

    @x_major_ticks.setter
    def x_major_ticks(self, value: Literal["coarse", "normal", "fine", "very_fine"]) -> None:
        self._set("x_major_ticks", value)

    @property
    def x_minor_ticks(self) -> int:
        """Minor ticks between major ones; -1 = automatic. Default: -1."""
        return self._get("x_minor_ticks")

    @x_minor_ticks.setter
    def x_minor_ticks(self, value: int) -> None:
        self._set("x_minor_ticks", value)

    @property
    def x_major_grid(self) -> bool:
        """Draw grid lines at the major ticks."""
        return self._get("x_major_grid")

    @x_major_grid.setter
    def x_major_grid(self, value: bool) -> None:
        self._set("x_major_grid", value)

    @property
    def x_minor_grid(self) -> bool:
        """Draw grid lines at the minor ticks."""
        return self._get("x_minor_grid")

    @x_minor_grid.setter
    def x_minor_grid(self, value: bool) -> None:
        self._set("x_minor_grid", value)

    @property
    def x_major_grid_color(self) -> str:
        """Colour of the major grid lines."""
        return self._get("x_major_grid_color")

    @x_major_grid_color.setter
    def x_major_grid_color(self, value: str) -> None:
        self._set("x_major_grid_color", value)

    @property
    def x_minor_grid_color(self) -> str:
        """Colour of the minor grid lines."""
        return self._get("x_minor_grid_color")

    @x_minor_grid_color.setter
    def x_minor_grid_color(self, value: str) -> None:
        self._set("x_minor_grid_color", value)

    @property
    def y_reversed(self) -> bool:
        """The axis runs from high to low (Reversed). Default: False."""
        return self._get("y_reversed")

    @y_reversed.setter
    def y_reversed(self, value: bool) -> None:
        self._set("y_reversed", value)

    @property
    def y_time(self) -> bool:
        """Show the numbers as times (Interpret as), using y_time_interpretation and
        y_time_display. Default: False.
        """
        return self._get("y_time")

    @y_time.setter
    def y_time(self, value: bool) -> None:
        self._set("y_time", value)

    @property
    def y_time_interpretation(self) -> Literal["year", "ctime", "jd", "mjd", "rjd", "ait", "excel"]:
        """What the numbers are: year, ctime (seconds since 1970, UTC), jd, mjd, rjd (Julian
        dates), ait (TAI seconds), excel (days since 1900).
        """
        return self._get("y_time_interpretation")

    @y_time_interpretation.setter
    def y_time_interpretation(self, value: Literal["year", "ctime", "jd", "mjd", "rjd", "ait", "excel"]) -> None:
        self._set("y_time_interpretation", value)

    @property
    def y_time_display(self) -> Literal["year", "yyyy_mm_dd_hh_mm_ss", "dd_mm_yyyy_hh_mm_ss", "text_date", "local_date", "jd", "mjd", "rjd", "custom"]:
        """How times are shown; custom uses y_time_format."""
        return self._get("y_time_display")

    @y_time_display.setter
    def y_time_display(self, value: Literal["year", "yyyy_mm_dd_hh_mm_ss", "dd_mm_yyyy_hh_mm_ss", "text_date", "local_date", "jd", "mjd", "rjd", "custom"]) -> None:
        self._set("y_time_display", value)

    @property
    def y_time_format(self) -> str:
        """Qt date/time format (e.g. "hh:mm:ss"), for y_time_display custom."""
        return self._get("y_time_format")

    @y_time_format.setter
    def y_time_format(self, value: str) -> None:
        self._set("y_time_format", value)

    @property
    def y_timezone(self) -> str:
        """Time zone times are shown in: an IANA name ("Europe/Paris") or "UTC"."""
        return self._get("y_timezone")

    @y_timezone.setter
    def y_timezone(self, value: str) -> None:
        self._set("y_timezone", value)

    @property
    def y_base_offset(self) -> Literal["auto", "on", "off"]:
        """Base / offset mode of the tick labels: auto (when they would be too long), on, off."""
        return self._get("y_base_offset")

    @y_base_offset.setter
    def y_base_offset(self, value: Literal["auto", "on", "off"]) -> None:
        self._set("y_base_offset", value)

    @property
    def y_label_rotation(self) -> int:
        """Rotation of the tick labels, degrees."""
        return self._get("y_label_rotation")

    @y_label_rotation.setter
    def y_label_rotation(self, value: int) -> None:
        self._set("y_label_rotation", value)

    @property
    def y_major_ticks(self) -> Literal["coarse", "normal", "fine", "very_fine"]:
        """Spacing of the major ticks."""
        return self._get("y_major_ticks")

    @y_major_ticks.setter
    def y_major_ticks(self, value: Literal["coarse", "normal", "fine", "very_fine"]) -> None:
        self._set("y_major_ticks", value)

    @property
    def y_minor_ticks(self) -> int:
        """Minor ticks between major ones; -1 = automatic. Default: -1."""
        return self._get("y_minor_ticks")

    @y_minor_ticks.setter
    def y_minor_ticks(self, value: int) -> None:
        self._set("y_minor_ticks", value)

    @property
    def y_major_grid(self) -> bool:
        """Draw grid lines at the major ticks."""
        return self._get("y_major_grid")

    @y_major_grid.setter
    def y_major_grid(self, value: bool) -> None:
        self._set("y_major_grid", value)

    @property
    def y_minor_grid(self) -> bool:
        """Draw grid lines at the minor ticks."""
        return self._get("y_minor_grid")

    @y_minor_grid.setter
    def y_minor_grid(self, value: bool) -> None:
        self._set("y_minor_grid", value)

    @property
    def y_major_grid_color(self) -> str:
        """Colour of the major grid lines."""
        return self._get("y_major_grid_color")

    @y_major_grid_color.setter
    def y_major_grid_color(self, value: str) -> None:
        self._set("y_major_grid_color", value)

    @property
    def y_minor_grid_color(self) -> str:
        """Colour of the minor grid lines."""
        return self._get("y_minor_grid_color")

    @y_minor_grid_color.setter
    def y_minor_grid_color(self, value: str) -> None:
        self._set("y_minor_grid_color", value)

    @property
    def hide_top(self) -> bool:
        """Hide the margin and labels on the top (Hide Margins and Labels). Default: False."""
        return self._get("hide_top")

    @hide_top.setter
    def hide_top(self, value: bool) -> None:
        self._set("hide_top", value)

    @property
    def hide_bottom(self) -> bool:
        """Hide the margin and labels on the bottom (Hide Margins and Labels). Default: False."""
        return self._get("hide_bottom")

    @hide_bottom.setter
    def hide_bottom(self, value: bool) -> None:
        self._set("hide_bottom", value)

    @property
    def hide_left(self) -> bool:
        """Hide the margin and labels on the left (Hide Margins and Labels). Default: False."""
        return self._get("hide_left")

    @hide_left.setter
    def hide_left(self, value: bool) -> None:
        self._set("hide_left", value)

    @property
    def hide_right(self) -> bool:
        """Hide the margin and labels on the right (Hide Margins and Labels). Default: False."""
        return self._get("hide_right")

    @hide_right.setter
    def hide_right(self, value: bool) -> None:
        self._set("hide_right", value)

    @property
    def legend(self) -> Optional["Legend"]:
        """Its legend, or None (create one with a legend object, or show_legend). Read-only."""
        return self._get("legend")

    @property
    def shared_axis_box(self) -> Optional["SharedAxisBox"]:
        """The shared-axis box holding it, or None. Read-only."""
        return self._get("shared_axis_box")

    def add(self, *, object: "Relation") -> None:
        """Show a curve or image in this plot."""
        self._call_method("add", {"object": object})

    def auto_zoom(self) -> None:
        """Zoom to show all the data (both axes become auto)."""
        self._call_method("auto_zoom", {})

    def normalize_x_to_y(self) -> None:
        """Zoom the x axis so that a unit on it is as long as on the y axis (Normalize X Axis to Y
        Axis).
        """
        self._call_method("normalize_x_to_y", {})

    def normalize_y_to_x(self) -> None:
        """Zoom the y axis so that a unit on it is as long as on the x axis (Normalize Y Axis to X
        Axis).
        """
        self._call_method("normalize_y_to_x", {})

    def remove(self, *, object: "Relation") -> None:
        """Stop showing a curve or image in this plot (it is not deleted)."""
        self._call_method("remove", {"object": object})

class PolynomialFit(Fit):
    """Generates a polynomial fit for a set of data."""
    _type = "polynomial_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "order": {"kind": "handle", "of": "scalar", "or_value": True}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def order(self) -> "Scalar":
        """Order of the polynomial. Default: 2."""
        return self._get("order")

    @order.setter
    def order(self, value: Union["Scalar", float]) -> None:
        self._set("order", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class PolynomialWeightedFit(Fit):
    """Generates a polynomial weighted fit for a set of data."""
    _type = "polynomial_weighted_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "weights": {"kind": "handle", "of": "vector"}, "order": {"kind": "handle", "of": "scalar", "or_value": True}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def weights(self) -> "Vector":
        """The weight of each sample of y."""
        return self._get("weights")

    @weights.setter
    def weights(self, value: "Vector") -> None:
        self._set("weights", value)

    @property
    def order(self) -> "Scalar":
        """Order of the polynomial. Default: 2."""
        return self._get("order")

    @order.setter
    def order(self, value: Union["Scalar", float]) -> None:
        self._set("order", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class SharedAxisBox(ViewItem):
    """Plots stacked so that they share their axes and zoom together (Create Shared Axis Box). It
    takes the rectangle around its plots. Deleting it breaks it: the plots stay.
    """
    _type = "shared_axis_box"
    _schema = {"plots": {"items": {"kind": "handle", "of": "plot"}, "kind": "list"}, "share_x": {"kind": "bool"}, "share_y": {"kind": "bool"}}

    @property
    def plots(self) -> List["Plot"]:
        """The plots it holds: at least one, all on the same tab and with the same parent, none in
        another shared-axis box. Set at creation only.
        """
        return self._get("plots")

    @property
    def share_x(self) -> bool:
        """The plots share their x axis. Not given at creation: as the plots' ranges suggest."""
        return self._get("share_x")

    @share_x.setter
    def share_x(self, value: bool) -> None:
        self._set("share_x", value)

    @property
    def share_y(self) -> bool:
        """The plots share their y axis. Not given at creation: as the plots' ranges suggest."""
        return self._get("share_y")

    @share_y.setter
    def share_y(self, value: bool) -> None:
        self._set("share_y", value)

class Shift(Filter):
    """Shifts (and truncates) a vector."""
    _type = "shift"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "dx": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def dx(self) -> "Scalar":
        """Shift, in samples. Default: 0."""
        return self._get("dx")

    @dx.setter
    def dx(self, value: Union["Scalar", float]) -> None:
        self._set("dx", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class SinusoidFit(Fit):
    """Generates a sinusoid fit for a set of data."""
    _type = "sinusoid_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "harmonics": {"kind": "handle", "of": "scalar", "or_value": True}, "period": {"kind": "handle", "of": "scalar", "or_value": True}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def harmonics(self) -> "Scalar":
        """Number of harmonics fitted besides the fundamental. Default: 0."""
        return self._get("harmonics")

    @harmonics.setter
    def harmonics(self, value: Union["Scalar", float]) -> None:
        self._set("harmonics", value)

    @property
    def period(self) -> "Scalar":
        """Period of the fundamental, in units of x. Default: 1."""
        return self._get("period")

    @period.setter
    def period(self, value: Union["Scalar", float]) -> None:
        self._set("period", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class SinusoidWeightedFit(Fit):
    """Generates a sinusoid weighted fit for a set of data."""
    _type = "sinusoid_weighted_fit"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "weights": {"kind": "handle", "of": "vector"}, "harmonics": {"kind": "handle", "of": "scalar", "or_value": True}, "period": {"kind": "handle", "of": "scalar", "or_value": True}, "fit": {"kind": "handle", "of": "vector"}, "residuals": {"kind": "handle", "of": "vector"}, "covariance": {"kind": "handle", "of": "vector"}, "parameters": {"kind": "handle", "of": "vector"}, "reduced_chi2": {"kind": "handle", "of": "scalar"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def weights(self) -> "Vector":
        """The weight of each sample of y."""
        return self._get("weights")

    @weights.setter
    def weights(self, value: "Vector") -> None:
        self._set("weights", value)

    @property
    def harmonics(self) -> "Scalar":
        """Number of harmonics fitted besides the fundamental. Default: 0."""
        return self._get("harmonics")

    @harmonics.setter
    def harmonics(self, value: Union["Scalar", float]) -> None:
        self._set("harmonics", value)

    @property
    def period(self) -> "Scalar":
        """Period of the fundamental, in units of x. Default: 1."""
        return self._get("period")

    @period.setter
    def period(self, value: Union["Scalar", float]) -> None:
        self._set("period", value)

    @property
    def fit(self) -> "Vector":
        """Output: the fitted function at each sample of x. Read-only."""
        return self._get("fit")

    @property
    def residuals(self) -> "Vector":
        """Output: y - fit. Read-only."""
        return self._get("residuals")

    @property
    def covariance(self) -> "Vector":
        """Output: the covariance matrix of the parameters, n x n flattened row by row. Read-only."""
        return self._get("covariance")

    @property
    def parameters(self) -> "Vector":
        """Output: the fitted parameters, in the order of parameter_names. Read-only."""
        return self._get("parameters")

    @property
    def reduced_chi2(self) -> "Scalar":
        """Output: chi squared per degree of freedom. Read-only."""
        return self._get("reduced_chi2")

class Spectrogram(DataObject):
    """A spectrogram: the spectrum of successive windows of a vector, as a matrix with one column
    per window (show it with an image).
    """
    _type = "spectrogram"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "sample_rate": {"kind": "float"}, "window_size": {"kind": "int"}, "average": {"kind": "bool"}, "fft_length_exponent": {"kind": "int"}, "apodize": {"kind": "bool"}, "apodize_function": {"kind": "enum", "values": ["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"]}, "gaussian_sigma": {"kind": "float"}, "remove_mean": {"kind": "bool"}, "output": {"kind": "enum", "values": ["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"]}, "vector_units": {"kind": "string"}, "rate_units": {"kind": "string"}, "matrix": {"kind": "handle", "of": "matrix"}}

    @property
    def vector(self) -> "Vector":
        """The vector to take the spectrogram of."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def sample_rate(self) -> float:
        """Samples per unit of rate_units (e.g. samples per second, for Hz). Default: 100."""
        return self._get("sample_rate")

    @sample_rate.setter
    def sample_rate(self, value: float) -> None:
        self._set("sample_rate", value)

    @property
    def window_size(self) -> int:
        """Samples per window, i.e. per column of the matrix. Default: 500."""
        return self._get("window_size")

    @window_size.setter
    def window_size(self, value: int) -> None:
        self._set("window_size", value)

    @property
    def average(self) -> bool:
        """Interleaved average of FFTs of length 2^fft_length_exponent within each window. Default:
        True.
        """
        return self._get("average")

    @average.setter
    def average(self, value: bool) -> None:
        self._set("average", value)

    @property
    def fft_length_exponent(self) -> int:
        """The FFT length is 2 to this power. Default: 12."""
        return self._get("fft_length_exponent")

    @fft_length_exponent.setter
    def fft_length_exponent(self, value: int) -> None:
        self._set("fft_length_exponent", value)

    @property
    def apodize(self) -> bool:
        """Apply the apodize_function window before the FFT. Default: True."""
        return self._get("apodize")

    @apodize.setter
    def apodize(self, value: bool) -> None:
        self._set("apodize", value)

    @property
    def apodize_function(self) -> Literal["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"]:
        """The window function, if apodize. Default: "original"."""
        return self._get("apodize_function")

    @apodize_function.setter
    def apodize_function(self, value: Literal["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"]) -> None:
        self._set("apodize_function", value)

    @property
    def gaussian_sigma(self) -> float:
        """Width of the gaussian window, if apodize_function is gaussian. Default: 1."""
        return self._get("gaussian_sigma")

    @gaussian_sigma.setter
    def gaussian_sigma(self, value: float) -> None:
        self._set("gaussian_sigma", value)

    @property
    def remove_mean(self) -> bool:
        """Subtract the mean before the FFT. Default: True."""
        return self._get("remove_mean")

    @remove_mean.setter
    def remove_mean(self, value: bool) -> None:
        self._set("remove_mean", value)

    @property
    def output(self) -> Literal["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"]:
        """What each column holds: amplitude or power, as a spectral density or a spectrum.
        Default: "power_spectral_density".
        """
        return self._get("output")

    @output.setter
    def output(self, value: Literal["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"]) -> None:
        self._set("output", value)

    @property
    def vector_units(self) -> str:
        """Units of the vector, e.g. "V"; used in the spectrum's units. Default: "V"."""
        return self._get("vector_units")

    @vector_units.setter
    def vector_units(self, value: str) -> None:
        self._set("vector_units", value)

    @property
    def rate_units(self) -> str:
        """Units of sample_rate and of the frequency output, e.g. "Hz". Default: "Hz"."""
        return self._get("rate_units")

    @rate_units.setter
    def rate_units(self, value: str) -> None:
        self._set("rate_units", value)

    @property
    def matrix(self) -> "Matrix":
        """Output: the spectrogram, x = time (window), y = frequency. Read-only."""
        return self._get("matrix")

class Spectrum(DataObject):
    """The spectrum of a vector."""
    _type = "spectrum"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "sample_rate": {"kind": "float"}, "average": {"kind": "bool"}, "fft_length_exponent": {"kind": "int"}, "apodize": {"kind": "bool"}, "apodize_function": {"kind": "enum", "values": ["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"]}, "gaussian_sigma": {"kind": "float"}, "remove_mean": {"kind": "bool"}, "output": {"kind": "enum", "values": ["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"]}, "vector_units": {"kind": "string"}, "rate_units": {"kind": "string"}, "frequency": {"kind": "handle", "of": "vector"}, "spectrum": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The vector to take the spectrum of."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def sample_rate(self) -> float:
        """Samples per unit of rate_units (e.g. samples per second, for Hz). Default: 100."""
        return self._get("sample_rate")

    @sample_rate.setter
    def sample_rate(self, value: float) -> None:
        self._set("sample_rate", value)

    @property
    def average(self) -> bool:
        """Interleaved average of FFTs of length 2^fft_length_exponent. Default: True."""
        return self._get("average")

    @average.setter
    def average(self, value: bool) -> None:
        self._set("average", value)

    @property
    def fft_length_exponent(self) -> int:
        """The FFT length is 2 to this power. Default: 12."""
        return self._get("fft_length_exponent")

    @fft_length_exponent.setter
    def fft_length_exponent(self, value: int) -> None:
        self._set("fft_length_exponent", value)

    @property
    def apodize(self) -> bool:
        """Apply the apodize_function window before the FFT. Default: True."""
        return self._get("apodize")

    @apodize.setter
    def apodize(self, value: bool) -> None:
        self._set("apodize", value)

    @property
    def apodize_function(self) -> Literal["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"]:
        """The window function, if apodize. Default: "original"."""
        return self._get("apodize_function")

    @apodize_function.setter
    def apodize_function(self, value: Literal["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"]) -> None:
        self._set("apodize_function", value)

    @property
    def gaussian_sigma(self) -> float:
        """Width of the gaussian window, if apodize_function is gaussian. Default: 1."""
        return self._get("gaussian_sigma")

    @gaussian_sigma.setter
    def gaussian_sigma(self, value: float) -> None:
        self._set("gaussian_sigma", value)

    @property
    def remove_mean(self) -> bool:
        """Subtract the mean before the FFT. Default: True."""
        return self._get("remove_mean")

    @remove_mean.setter
    def remove_mean(self, value: bool) -> None:
        self._set("remove_mean", value)

    @property
    def output(self) -> Literal["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"]:
        """What the spectrum output holds: amplitude or power, as a spectral density or a spectrum.
        Default: "power_spectral_density".
        """
        return self._get("output")

    @output.setter
    def output(self, value: Literal["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"]) -> None:
        self._set("output", value)

    @property
    def vector_units(self) -> str:
        """Units of the vector, e.g. "V"; used in the spectrum's units. Default: "V"."""
        return self._get("vector_units")

    @vector_units.setter
    def vector_units(self, value: str) -> None:
        self._set("vector_units", value)

    @property
    def rate_units(self) -> str:
        """Units of sample_rate and of the frequency output, e.g. "Hz". Default: "Hz"."""
        return self._get("rate_units")

    @rate_units.setter
    def rate_units(self, value: str) -> None:
        self._set("rate_units", value)

    @property
    def frequency(self) -> "Vector":
        """Output: the frequencies. Read-only."""
        return self._get("frequency")

    @property
    def spectrum(self) -> "Vector":
        """Output: the spectrum. Read-only."""
        return self._get("spectrum")

class SsdbSource(DataSource):
    """A telemetry server read by the ssdb plugin (file ssdb://host:port), with the options of its
    configuration dialog, kept for the server address.
    """
    _type = "ssdb_source"
    _schema = {"frame_rate": {"kind": "float"}, "cache_budget_mb": {"kind": "int"}}

    @property
    def frame_rate(self) -> float:
        """Frames per second, 0.001 to 1000000 (kept to 1 mHz). Changing it reloads the source."""
        return self._get("frame_rate")

    @frame_rate.setter
    def frame_rate(self, value: float) -> None:
        self._set("frame_rate", value)

    @property
    def cache_budget_mb(self) -> int:
        """16 to 1048576 MB. Setting it does not reload the source: it applies at the next reload."""
        return self._get("cache_budget_mb")

    @cache_budget_mb.setter
    def cache_budget_mb(self, value: int) -> None:
        self._set("cache_budget_mb", value)

class Statistics(Plugin):
    """Determines statistics for a given inputVector set."""
    _type = "statistics"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "mean": {"kind": "handle", "of": "scalar"}, "minimum": {"kind": "handle", "of": "scalar"}, "maximum": {"kind": "handle", "of": "scalar"}, "variance": {"kind": "handle", "of": "scalar"}, "standard_deviation": {"kind": "handle", "of": "scalar"}, "median": {"kind": "handle", "of": "scalar"}, "absolute_deviation": {"kind": "handle", "of": "scalar"}, "skewness": {"kind": "handle", "of": "scalar"}, "kurtosis": {"kind": "handle", "of": "scalar"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def mean(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("mean")

    @property
    def minimum(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("minimum")

    @property
    def maximum(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("maximum")

    @property
    def variance(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("variance")

    @property
    def standard_deviation(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("standard_deviation")

    @property
    def median(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("median")

    @property
    def absolute_deviation(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("absolute_deviation")

    @property
    def skewness(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("skewness")

    @property
    def kurtosis(self) -> "Scalar":
        """Output. Read-only."""
        return self._get("kurtosis")

class Svg(ViewItem):
    """An SVG picture, stored in the session. Default: 0.2 of the tab wide, centred."""
    _type = "svg"
    _schema = {"image": {"kind": "image"}}

    @property
    def image(self) -> bytes:
        """The SVG: a path on kst's machine, or the file's bytes. Reading it gives the SVG."""
        return self._get("image")

    @image.setter
    def image(self, value: Union[str, os.PathLike, bytes]) -> None:
        self._set("image", value)

class SyncBin(Plugin):
    """Synchronously coadd vector Y into inputScalarBins defined by vector X.  Like a 1D map."""
    _type = "sync_bin"
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "num_bins": {"kind": "handle", "of": "scalar", "or_value": True}, "x_min": {"kind": "handle", "of": "scalar", "or_value": True}, "x_max": {"kind": "handle", "of": "scalar", "or_value": True}, "x_out": {"kind": "handle", "of": "vector"}, "y_out": {"kind": "handle", "of": "vector"}, "y_error": {"kind": "handle", "of": "vector"}, "count": {"kind": "handle", "of": "vector"}}

    @property
    def x(self) -> "Vector":
        """The x vector."""
        return self._get("x")

    @x.setter
    def x(self, value: "Vector") -> None:
        self._set("x", value)

    @property
    def y(self) -> "Vector":
        """The y vector: the data."""
        return self._get("y")

    @y.setter
    def y(self, value: "Vector") -> None:
        self._set("y", value)

    @property
    def num_bins(self) -> "Scalar":
        """Input."""
        return self._get("num_bins")

    @num_bins.setter
    def num_bins(self, value: Union["Scalar", float]) -> None:
        self._set("num_bins", value)

    @property
    def x_min(self) -> "Scalar":
        """Input."""
        return self._get("x_min")

    @x_min.setter
    def x_min(self, value: Union["Scalar", float]) -> None:
        self._set("x_min", value)

    @property
    def x_max(self) -> "Scalar":
        """Input."""
        return self._get("x_max")

    @x_max.setter
    def x_max(self, value: Union["Scalar", float]) -> None:
        self._set("x_max", value)

    @property
    def x_out(self) -> "Vector":
        """Output: the bin centres. Read-only."""
        return self._get("x_out")

    @property
    def y_out(self) -> "Vector":
        """Output: the mean of y in each bin. Read-only."""
        return self._get("y_out")

    @property
    def y_error(self) -> "Vector":
        """Output: the error of y_out. Read-only."""
        return self._get("y_error")

    @property
    def count(self) -> "Vector":
        """Output: the number of samples in each bin. Read-only."""
        return self._get("count")

class UnwindFilter(Filter):
    """Unwinds data that have wrapped."""
    _type = "unwind_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "maximum": {"kind": "handle", "of": "scalar", "or_value": True}, "minimum": {"kind": "handle", "of": "scalar", "or_value": True}, "step": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def maximum(self) -> "Scalar":
        """Upper end of the wrapped range. Default: 360."""
        return self._get("maximum")

    @maximum.setter
    def maximum(self, value: Union["Scalar", float]) -> None:
        self._set("maximum", value)

    @property
    def minimum(self) -> "Scalar":
        """Lower end of the wrapped range. Default: 0."""
        return self._get("minimum")

    @minimum.setter
    def minimum(self, value: Union["Scalar", float]) -> None:
        self._set("minimum", value)

    @property
    def step(self) -> "Scalar":
        """A jump larger than this percentage of the range is a wrap. Default: 50."""
        return self._get("step")

    @step.setter
    def step(self, value: Union["Scalar", float]) -> None:
        self._set("step", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")

class VectorScalar(Scalar):
    """One frame of a vector field of a data source."""
    _type = "vector_scalar"
    _schema = {"data_source": {"kind": "handle", "of": "data_source"}, "field": {"kind": "string"}, "frame": {"kind": "int"}}

    @property
    def data_source(self) -> "DataSource":
        """The data source it reads from."""
        return self._get("data_source")

    @data_source.setter
    def data_source(self, value: "DataSource") -> None:
        self._set("data_source", value)

    @property
    def field(self) -> str:
        """The field of the data source it reads."""
        return self._get("field")

    @field.setter
    def field(self, value: str) -> None:
        self._set("field", value)

    @property
    def frame(self) -> int:
        """The frame; -1 is the last. Default: -1."""
        return self._get("frame")

    @frame.setter
    def frame(self, value: int) -> None:
        self._set("frame", value)

class WindowFilter(Filter):
    """Suppresses data outside of a given range."""
    _type = "window_filter"
    _schema = {"vector": {"kind": "handle", "of": "vector"}, "maximum": {"kind": "handle", "of": "scalar", "or_value": True}, "minimum": {"kind": "handle", "of": "scalar", "or_value": True}, "output": {"kind": "handle", "of": "vector"}}

    @property
    def vector(self) -> "Vector":
        """The input vector."""
        return self._get("vector")

    @vector.setter
    def vector(self, value: "Vector") -> None:
        self._set("vector", value)

    @property
    def maximum(self) -> "Scalar":
        """Samples above it become NaN. Default: 1."""
        return self._get("maximum")

    @maximum.setter
    def maximum(self, value: Union["Scalar", float]) -> None:
        self._set("maximum", value)

    @property
    def minimum(self) -> "Scalar":
        """Samples below it become NaN. Default: 0."""
        return self._get("minimum")

    @minimum.setter
    def minimum(self, value: Union["Scalar", float]) -> None:
        self._set("minimum", value)

    @property
    def output(self) -> "Vector":
        """Output: the result. Read-only."""
        return self._get("output")


class Client(_client.Client):
    """A connection to one kst session, with a method to create each kst type. Use pykst.connect()
    or pykst.start().
    """

    def activity_level(self, *, vector: "Vector", name: str = UNSET, sampling: Union["Scalar", float] = UNSET, window_width: Union["Scalar", float] = UNSET, threshold: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> ActivityLevel:
        """Computes the activity level of a signal as the product of standard deviation and number
        of reversals over a sliding window.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            sampling: Sampling time, in seconds. Default: 0.025.
            window_width: Window width, in seconds. Default: 3.
            threshold: Noise threshold. Default: 0.2.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("activity_level", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "sampling": sampling, "window_width": window_width, "threshold": threshold})  # type: ignore[return-value]

    def line(self, *, start: Tuple[float, float], end: Tuple[float, float], name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, stroke_width: float = UNSET, stroke_color: str = UNSET, stroke_style: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, stroke_join: Literal["miter", "bevel", "round"] = UNSET, stroke_cap: Literal["flat", "square", "round"] = UNSET, replace: bool = False) -> Line:
        """A straight line from start to end, drawn with the stroke_* properties. pos moves it
        whole.

        Args:
            start: Required. One end, as fractions of the tab.
            end: Required. The other end, as fractions of the tab.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            stroke_width: Width of the outline (or of the line), in the dialog's units.
            stroke_color: Colour of the outline (or of the line).
            stroke_style: Outline (or line) style; none draws no outline.
            stroke_join: How outline corners are joined.
            stroke_cap: How line ends are drawn.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("line", replace=replace, **{"start": start, "end": end, "name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "stroke_width": stroke_width, "stroke_color": stroke_color, "stroke_style": stroke_style, "stroke_join": stroke_join, "stroke_cap": stroke_cap})  # type: ignore[return-value]

    def arrow(self, *, start: Tuple[float, float], end: Tuple[float, float], name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, stroke_width: float = UNSET, stroke_color: str = UNSET, stroke_style: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, stroke_join: Literal["miter", "bevel", "round"] = UNSET, stroke_cap: Literal["flat", "square", "round"] = UNSET, start_head: bool = UNSET, end_head: bool = UNSET, start_head_size: float = UNSET, end_head_size: float = UNSET, replace: bool = False) -> Arrow:
        """A line with arrow heads.

        Args:
            start: Required. One end, as fractions of the tab.
            end: Required. The other end, as fractions of the tab.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            stroke_width: Width of the outline (or of the line), in the dialog's units.
            stroke_color: Colour of the outline (or of the line).
            stroke_style: Outline (or line) style; none draws no outline.
            stroke_join: How outline corners are joined.
            stroke_cap: How line ends are drawn.
            start_head: A head at start. Default: False.
            end_head: A head at end. Default: True.
            start_head_size: Size of the head, in the dialog's units. Default: 12.
            end_head_size: Size of the head, in the dialog's units. Default: 12.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("arrow", replace=replace, **{"start": start, "end": end, "name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "stroke_width": stroke_width, "stroke_color": stroke_color, "stroke_style": stroke_style, "stroke_join": stroke_join, "stroke_cap": stroke_cap, "start_head": start_head, "end_head": end_head, "start_head_size": start_head_size, "end_head_size": end_head_size})  # type: ignore[return-value]

    def data_source(self, *, file: Union[str, os.PathLike], name: str = UNSET, replace: bool = False) -> DataSource:
        """A data file (or other source) opened by one of kst's data source plugins, with its
        default configuration. kst keeps one per file.

        Args:
            file: Required. The file, on kst's machine. Set at creation only.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("data_source", replace=replace, **{"file": file, "name": name})  # type: ignore[return-value]

    def ascii_source(self, *, file: Union[str, os.PathLike], name: str = UNSET, comment_delimiters: str = UNSET, data_line: int = UNSET, read_field_names: bool = UNSET, field_names_line: int = UNSET, read_units: bool = UNSET, units_line: int = UNSET, column_type: Literal["whitespace", "fixed", "custom"] = UNSET, column_delimiter: str = UNSET, column_width: int = UNSET, column_width_is_const: bool = UNSET, decimal_separator: Literal["dot", "comma"] = UNSET, nan_value: Literal["zero", "nan", "previous"] = UNSET, index_field: str = UNSET, index_interpretation: Literal["none", "ctime", "seconds", "formatted_time", "fixed_rate"] = UNSET, time_format: str = UNSET, data_rate: float = UNSET, time_offset: Literal["date_time", "file_date", "relative"] = UNSET, date_time_offset: str = UNSET, relative_offset: float = UNSET, update_type: Literal["timer", "file", "none"] = UNSET, limit_file_buffer: bool = UNSET, file_buffer_mb: int = UNSET, use_threads: bool = UNSET, replace: bool = False) -> AsciiSource:
        """A data file read by the ASCII plugin, with the options of its configuration dialog.
        Setting options is the dialog's OK: the file is read again, and kst keeps them for the
        file (in the session and in kst's settings). Line numbers count from 1.

        Args:
            file: Required. The file, on kst's machine. Set at creation only.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            comment_delimiters: Characters that start a comment.
            data_line: The line the data starts on.
            read_field_names: Read field names from field_names_line.
            field_names_line: The line holding the field names.
            read_units: Read units from units_line.
            units_line: The line holding the units.
            column_type: How columns are separated: whitespace, fixed width (column_width) or a
                delimiter (column_delimiter).
            column_delimiter: The delimiter, for column_type custom.
            column_width: Characters per column, for column_type fixed.
            column_width_is_const: Each column has its own constant width.
            decimal_separator: Literal["dot", "comma"].
            nan_value: What an empty value reads as.
            index_field: The field used as the X axis (INDEX).
            index_interpretation: How index_field is read as time.
            time_format: The time format, for formatted_time.
            data_rate: Samples per second, for fixed_rate.
            time_offset: Where time starts, for seconds and fixed_rate.
            date_time_offset: The start, for time_offset date_time: ISO 8601, UTC.
            relative_offset: Seconds, for time_offset relative.
            update_type: How kst notices the file growing: on change (file), by timer, or not at
                all.
            limit_file_buffer: Limit the read buffer to file_buffer_mb.
            file_buffer_mb: The read buffer's size, MB.
            use_threads: Parse with several threads.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("ascii_source", replace=replace, **{"file": file, "name": name, "comment_delimiters": comment_delimiters, "data_line": data_line, "read_field_names": read_field_names, "field_names_line": field_names_line, "read_units": read_units, "units_line": units_line, "column_type": column_type, "column_delimiter": column_delimiter, "column_width": column_width, "column_width_is_const": column_width_is_const, "decimal_separator": decimal_separator, "nan_value": nan_value, "index_field": index_field, "index_interpretation": index_interpretation, "time_format": time_format, "data_rate": data_rate, "time_offset": time_offset, "date_time_offset": date_time_offset, "relative_offset": relative_offset, "update_type": update_type, "limit_file_buffer": limit_file_buffer, "file_buffer_mb": file_buffer_mb, "use_threads": use_threads})  # type: ignore[return-value]

    def auto_correlation(self, *, vector: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> AutoCorrelation:
        """Generates the auto-correlation of a vector.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("auto_correlation", temporary=temporary, replace=replace, **{"vector": vector, "name": name})  # type: ignore[return-value]

    def band_pass_filter(self, *, vector: "Vector", name: str = UNSET, order: Union["Scalar", float] = UNSET, central_frequency: Union["Scalar", float] = UNSET, bandwidth: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> BandPassFilter:
        """Filters a vector with a zero phase band pass filter with a butterworth amplitude
        response.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            order: Order of the Butterworth filter. Default: 4.
            central_frequency: Central frequency as a fraction of the sample rate. Default:
                0.052.
            bandwidth: Width of the band as a fraction of the sample rate. Default: 0.096.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("band_pass_filter", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "order": order, "central_frequency": central_frequency, "bandwidth": bandwidth})  # type: ignore[return-value]

    def band_stop_filter(self, *, vector: "Vector", name: str = UNSET, order: Union["Scalar", float] = UNSET, central_frequency: Union["Scalar", float] = UNSET, bandwidth: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> BandStopFilter:
        """Filters a vector with a zero phase band stop filter with a butterworth amplitude
        response.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            order: Order of the Butterworth filter. Default: 4.
            central_frequency: Central frequency as a fraction of the sample rate. Default: 0.2.
            bandwidth: Width of the band as a fraction of the sample rate. Default: 0.02.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("band_stop_filter", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "order": order, "central_frequency": central_frequency, "bandwidth": bandwidth})  # type: ignore[return-value]

    def bin(self, *, vector: "Vector", name: str = UNSET, bin_size: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> Bin:
        """Bins data into the given size bins.  Each bin contains the mean of the elements
        belonging to the bin.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            bin_size: Number of samples averaged into each bin. Default: 10.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("bin", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "bin_size": bin_size})  # type: ignore[return-value]

    def box(self, *, name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, fill_color: str = UNSET, fill_style: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"] = UNSET, stroke_width: float = UNSET, stroke_color: str = UNSET, stroke_style: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, stroke_join: Literal["miter", "bevel", "round"] = UNSET, stroke_cap: Literal["flat", "square", "round"] = UNSET, replace: bool = False) -> Box:
        """A rectangle. Default: 0.2 by 0.2 of the tab, centred.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            fill_color: Fill colour. Default: kst's default for this kind of item.
            fill_style: Fill pattern: none, solid, or one of Qt's patterns. Default: kst's
                default for this kind of item.
            stroke_width: Width of the outline (or of the line), in the dialog's units.
            stroke_color: Colour of the outline (or of the line).
            stroke_style: Outline (or line) style; none draws no outline.
            stroke_join: How outline corners are joined.
            stroke_cap: How line ends are drawn.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("box", replace=replace, **{"name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "fill_color": fill_color, "fill_style": fill_style, "stroke_width": stroke_width, "stroke_color": stroke_color, "stroke_style": stroke_style, "stroke_join": stroke_join, "stroke_cap": stroke_cap})  # type: ignore[return-value]

    def boxcar_high_pass_filter(self, *, vector: "Vector", samples: Union["Scalar", float], name: str = UNSET, stages: int = UNSET, sample_rate: float = UNSET, temporary: bool = False, replace: bool = False) -> BoxcarHighPassFilter:
        """Computes the boxcar highpass of the input vector.

        Args:
            vector: Required. The input vector.
            samples: Required. Width of the boxcar, in samples.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            stages: Number of boxcar stages applied one after the other. Default: 1.
            sample_rate: Sample rate; used only to show the cutoff frequency in the dialog.
                Default: 1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("boxcar_high_pass_filter", temporary=temporary, replace=replace, **{"vector": vector, "samples": samples, "name": name, "stages": stages, "sample_rate": sample_rate})  # type: ignore[return-value]

    def boxcar_low_pass_filter(self, *, vector: "Vector", samples: Union["Scalar", float], name: str = UNSET, stages: int = UNSET, sample_rate: float = UNSET, temporary: bool = False, replace: bool = False) -> BoxcarLowPassFilter:
        """Computes the boxcar lowpass of the input vector.

        Args:
            vector: Required. The input vector.
            samples: Required. Width of the boxcar, in samples.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            stages: Number of boxcar stages applied one after the other. Default: 1.
            sample_rate: Sample rate; used only to show the cutoff frequency in the dialog.
                Default: 1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("boxcar_low_pass_filter", temporary=temporary, replace=replace, **{"vector": vector, "samples": samples, "name": name, "stages": stages, "sample_rate": sample_rate})  # type: ignore[return-value]

    def chop(self, *, vector: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> Chop:
        """Chops a given data set into odd, even, difference, and Index data sets.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("chop", temporary=temporary, replace=replace, **{"vector": vector, "name": name})  # type: ignore[return-value]

    def circle(self, *, name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, fill_color: str = UNSET, fill_style: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"] = UNSET, stroke_width: float = UNSET, stroke_color: str = UNSET, stroke_style: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, stroke_join: Literal["miter", "bevel", "round"] = UNSET, stroke_cap: Literal["flat", "square", "round"] = UNSET, diameter: float = UNSET, replace: bool = False) -> Circle:
        """A circle (round on screen whatever the tab's shape). Default: diameter 0.1, centred on
        the tab.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            fill_color: Fill colour. Default: kst's default for this kind of item.
            fill_style: Fill pattern: none, solid, or one of Qt's patterns. Default: kst's
                default for this kind of item.
            stroke_width: Width of the outline (or of the line), in the dialog's units.
            stroke_color: Colour of the outline (or of the line).
            stroke_style: Outline (or line) style; none draws no outline.
            stroke_join: How outline corners are joined.
            stroke_cap: How line ends are drawn.
            diameter: As a fraction of the tab's width. Default: 0.1.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("circle", replace=replace, **{"name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "fill_color": fill_color, "fill_style": fill_style, "stroke_width": stroke_width, "stroke_color": stroke_color, "stroke_style": stroke_style, "stroke_join": stroke_join, "stroke_cap": stroke_cap, "diameter": diameter})  # type: ignore[return-value]

    def convolve(self, *, vector_one: "Vector", vector_two: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> Convolve:
        """Generates the convolution of one vector with another.

        Args:
            vector_one: Required. The first input vector.
            vector_two: Required. The second input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("convolve", temporary=temporary, replace=replace, **{"vector_one": vector_one, "vector_two": vector_two, "name": name})  # type: ignore[return-value]

    def cross_correlation(self, *, vector_one: "Vector", vector_two: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> CrossCorrelation:
        """Generates the correlation of one vector with another.

        Args:
            vector_one: Required. The first input vector.
            vector_two: Required. The second input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("cross_correlation", temporary=temporary, replace=replace, **{"vector_one": vector_one, "vector_two": vector_two, "name": name})  # type: ignore[return-value]

    def cross_spectrum(self, *, vector_one: "Vector", vector_two: "Vector", name: str = UNSET, fft_length_exponent: Union["Scalar", float] = UNSET, sample_rate: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> CrossSpectrum:
        """Generates the cross power spectrum of one vector with another.

        Args:
            vector_one: Required. The first input vector.
            vector_two: Required. The second input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            fft_length_exponent: The FFT length is 2 to this power. Default: 10.
            sample_rate: Sample rate of the vectors. Default: 100.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("cross_spectrum", temporary=temporary, replace=replace, **{"vector_one": vector_one, "vector_two": vector_two, "name": name, "fft_length_exponent": fft_length_exponent, "sample_rate": sample_rate})  # type: ignore[return-value]

    def cumulative_average(self, *, vector: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> CumulativeAverage:
        """Computes the cumulative average of the input vector.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("cumulative_average", temporary=temporary, replace=replace, **{"vector": vector, "name": name})  # type: ignore[return-value]

    def cumulative_sum(self, *, vector: "Vector", scale: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> CumulativeSum:
        """Computes the cumulative sum (integral) of the input vector.

        Args:
            vector: Required. The input vector.
            scale: Required. dX: each sample is multiplied by it.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("cumulative_sum", temporary=temporary, replace=replace, **{"vector": vector, "scale": scale, "name": name})  # type: ignore[return-value]

    def curve(self, *, x: "Vector", y: "Vector", name: str = UNSET, ignore_in_auto_scale: bool = UNSET, x_error: Optional["Vector"] = UNSET, y_error: Optional["Vector"] = UNSET, x_minus_error: Optional["Vector"] = UNSET, y_minus_error: Optional["Vector"] = UNSET, color: str = UNSET, line_width: float = UNSET, line_style: Literal["solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, has_lines: bool = UNSET, has_points: bool = UNSET, point_type: int = UNSET, point_size: float = UNSET, point_density: int = UNSET, has_bars: bool = UNSET, bar_fill_color: str = UNSET, has_head: bool = UNSET, head_color: str = UNSET, head_type: int = UNSET, temporary: bool = False, replace: bool = False) -> Curve:
        """y against x, with optional error bars.

        Args:
            x: Required. The x vector.
            y: Required. The y vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            ignore_in_auto_scale: Leave it out when the plot scales its axes automatically.
                Default: False.
            x_error: The + side of error bars in x; None for none. For symmetric error bars set
                x_minus_error to the same vector. Default: None.
            y_error: The + side of error bars in y; None for none. For symmetric error bars set
                y_minus_error to the same vector. Default: None.
            x_minus_error: The - side of error bars in x; None for none (only the + side is
                drawn). The same vector as x_error: symmetric error bars. Default: None.
            y_minus_error: The - side of error bars in y; None for none (only the + side is
                drawn). The same vector as y_error: symmetric error bars. Default: None.
            color: Colour of lines and points: a name ("red") or "#rrggbb". Default: the next
                colour of kst's sequence.
            line_width: Line width, in points. Default: 1.
            line_style: Line style. Default: "solid".
            has_lines: Draw lines between samples. Default: True.
            has_points: Draw a symbol at each sample. Default: False.
            point_type: The point symbol: 0 to 13, in the order of the curve dialog's list.
                Default: 0.
            point_size: Point size, relative to the plot (the curve dialog's units).
            point_density: With lines and points: 0 draws a point at every sample; 1 to 4 draw
                progressively fewer. Default: 0.
            has_bars: Draw a bar from 0 to each sample (a bar chart). Default: False.
            bar_fill_color: Fill colour of the bars.
            has_head: Mark the last sample. Default: False.
            head_color: Colour of the head mark.
            head_type: The head mark's symbol: as point_type.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("curve", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name, "ignore_in_auto_scale": ignore_in_auto_scale, "x_error": x_error, "y_error": y_error, "x_minus_error": x_minus_error, "y_minus_error": y_minus_error, "color": color, "line_width": line_width, "line_style": line_style, "has_lines": has_lines, "has_points": has_points, "point_type": point_type, "point_size": point_size, "point_density": point_density, "has_bars": has_bars, "bar_fill_color": bar_fill_color, "has_head": has_head, "head_color": head_color, "head_type": head_type})  # type: ignore[return-value]

    def data_matrix(self, *, data_source: "DataSource", field: str, name: str = UNSET, x_start: int = UNSET, y_start: int = UNSET, x_count: int = UNSET, y_count: int = UNSET, skip: int = UNSET, skip_average: bool = UNSET, frame: int = UNSET, temporary: bool = False, replace: bool = False) -> DataMatrix:
        """A matrix read from a matrix field of a data source.

        Args:
            data_source: Required. The data source it reads from.
            field: Required. The field of the data source it reads.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            x_start: First column; -1 counts from the end. Default: 0.
            y_start: First row; -1 counts from the end. Default: 0.
            x_count: Columns; -1 reads to the end. Default: -1.
            y_count: Rows; -1 reads to the end. Default: -1.
            skip: Read one element in every skip; 0 reads every element. Default: 0.
            skip_average: With skip, average the skipped elements instead of dropping them.
                Default: False.
            frame: For image streams: the frame; -1 is the last. Default: -1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("data_matrix", temporary=temporary, replace=replace, **{"data_source": data_source, "field": field, "name": name, "x_start": x_start, "y_start": y_start, "x_count": x_count, "y_count": y_count, "skip": skip, "skip_average": skip_average, "frame": frame})  # type: ignore[return-value]

    def scalar(self, *, name: str = UNSET, value: float = UNSET, temporary: bool = False, replace: bool = False) -> Scalar:
        """A scalar. Created ones are editable; others (data object outputs, vector statistics,
        data source scalars) are read-only.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable scalars can be set. Default: 0.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("scalar", temporary=temporary, replace=replace, **{"name": name, "value": value})  # type: ignore[return-value]

    def data_scalar(self, *, data_source: "DataSource", field: str, name: str = UNSET, value: float = UNSET, temporary: bool = False, replace: bool = False) -> DataScalar:
        """A scalar field of a data source.

        Args:
            data_source: Required. The data source it reads from.
            field: Required. The field of the data source it reads.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable scalars can be set. Default: 0.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("data_scalar", temporary=temporary, replace=replace, **{"data_source": data_source, "field": field, "name": name, "value": value})  # type: ignore[return-value]

    def string(self, *, name: str = UNSET, value: str = UNSET, temporary: bool = False, replace: bool = False) -> String:
        """A string. Created ones are editable; others are read-only.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable strings can be set. Default: "".
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("string", temporary=temporary, replace=replace, **{"name": name, "value": value})  # type: ignore[return-value]

    def data_string(self, *, data_source: "DataSource", field: str, name: str = UNSET, value: str = UNSET, temporary: bool = False, replace: bool = False) -> DataString:
        """A string field of a data source.

        Args:
            data_source: Required. The data source it reads from.
            field: Required. The field of the data source it reads.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable strings can be set. Default: "".
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("data_string", temporary=temporary, replace=replace, **{"data_source": data_source, "field": field, "name": name, "value": value})  # type: ignore[return-value]

    def data_vector(self, *, data_source: "DataSource", field: str, name: str = UNSET, start: int = UNSET, num_frames: int = UNSET, count_from_end: bool = UNSET, skip: int = UNSET, skip_average: bool = UNSET, temporary: bool = False, replace: bool = False) -> DataVector:
        """A vector read from a field of a data source.

        Args:
            data_source: Required. The data source it reads from.
            field: Required. The field of the data source it reads.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            start: First frame. Ignored if count_from_end. Default: 0.
            num_frames: Number of frames; -1 reads to the end. Default: -1.
            count_from_end: Read the last num_frames frames (num_frames must not be -1).
                Default: False.
            skip: Read one frame in every skip; 0 reads every frame. Default: 0.
            skip_average: With skip, average the skipped frames instead of dropping them.
                Default: False.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("data_vector", temporary=temporary, replace=replace, **{"data_source": data_source, "field": field, "name": name, "start": start, "num_frames": num_frames, "count_from_end": count_from_end, "skip": skip, "skip_average": skip_average})  # type: ignore[return-value]

    def deconvolve(self, *, vector_one: "Vector", vector_two: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> Deconvolve:
        """Generates the deconvolution of one vector with another.

        Args:
            vector_one: Required. The first input vector.
            vector_two: Required. The second input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("deconvolve", temporary=temporary, replace=replace, **{"vector_one": vector_one, "vector_two": vector_two, "name": name})  # type: ignore[return-value]

    def despike_filter(self, *, vector: "Vector", name: str = UNSET, n_sigma: Union["Scalar", float] = UNSET, spacing: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> DespikeFilter:
        """Finds and removes spikes using a 3 point difference.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            n_sigma: Samples further than this many sigma from their neighbours are spikes.
                Default: 5.
            spacing: Distance, in samples, to the neighbours compared with. Default: 1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("despike_filter", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "n_sigma": n_sigma, "spacing": spacing})  # type: ignore[return-value]

    def differentiation(self, *, vector: "Vector", name: str = UNSET, scale: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> Differentiation:
        """Computes the discrete derivative of an input vector

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            scale: dX: the step between samples. Default: 1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("differentiation", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "scale": scale})  # type: ignore[return-value]

    def editable_matrix(self, *, values: ArrayLike, name: str = UNSET, x_min: float = UNSET, y_min: float = UNSET, x_step: float = UNSET, y_step: float = UNSET, temporary: bool = False, replace: bool = False) -> EditableMatrix:
        """A matrix whose values the client sets. Setting values replaces them, size included;
        images using the matrix follow.

        Args:
            values: Required. The values (2-D, [height, width]; row 0 at y_min). Any dtype is
                converted to float64; the size may change.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            x_min: x of the left edge of column 0. Default: 0.
            y_min: y of the bottom edge of row 0. Default: 0.
            x_step: Width of a pixel in x. Default: 1.
            y_step: Height of a pixel in y. Default: 1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("editable_matrix", temporary=temporary, replace=replace, **{"values": values, "name": name, "x_min": x_min, "y_min": y_min, "x_step": x_step, "y_step": y_step})  # type: ignore[return-value]

    def editable_vector(self, *, values: ArrayLike, name: str = UNSET, temporary: bool = False, replace: bool = False) -> EditableVector:
        """A vector whose values the client sets. Setting values replaces them, length included;
        curves using the vector follow.

        Args:
            values: Required. The values (1-D). Any dtype is converted to float64; the length
                may change.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("editable_vector", temporary=temporary, replace=replace, **{"values": values, "name": name})  # type: ignore[return-value]

    def effective_bandwidth(self, *, x: "Vector", y: "Vector", min_white_noise_frequency: Union["Scalar", float], sample_rate: Union["Scalar", float], k: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> EffectiveBandwidth:
        """Calculates effective bandwidth from an amplitude spectrum.

        Args:
            x: Required. Frequencies of the spectrum.
            y: Required. The spectrum.
            min_white_noise_frequency: Required. Lowest frequency of the white-noise part.
            sample_rate: Required. Sample rate of the data, in Hz.
            k: Required. Gain of the instrument.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("effective_bandwidth", temporary=temporary, replace=replace, **{"x": x, "y": y, "min_white_noise_frequency": min_white_noise_frequency, "sample_rate": sample_rate, "k": k, "name": name})  # type: ignore[return-value]

    def ellipse(self, *, name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, fill_color: str = UNSET, fill_style: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"] = UNSET, stroke_width: float = UNSET, stroke_color: str = UNSET, stroke_style: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, stroke_join: Literal["miter", "bevel", "round"] = UNSET, stroke_cap: Literal["flat", "square", "round"] = UNSET, replace: bool = False) -> Ellipse:
        """An ellipse. Default: 0.2 by 0.2 of the tab, centred.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            fill_color: Fill colour. Default: kst's default for this kind of item.
            fill_style: Fill pattern: none, solid, or one of Qt's patterns. Default: kst's
                default for this kind of item.
            stroke_width: Width of the outline (or of the line), in the dialog's units.
            stroke_color: Colour of the outline (or of the line).
            stroke_style: Outline (or line) style; none draws no outline.
            stroke_join: How outline corners are joined.
            stroke_cap: How line ends are drawn.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("ellipse", replace=replace, **{"name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "fill_color": fill_color, "fill_style": fill_style, "stroke_width": stroke_width, "stroke_color": stroke_color, "stroke_style": stroke_style, "stroke_join": stroke_join, "stroke_cap": stroke_cap})  # type: ignore[return-value]

    def equation(self, *, equation: str, x: "Vector", name: str = UNSET, interpolate: bool = UNSET, temporary: bool = False, replace: bool = False) -> Equation:
        """y = f(x), evaluated at each sample of x. Vectors and scalars are referred to by name in
        brackets, e.g. "sin([V1]) * [X2]".

        Args:
            equation: Required. The expression, e.g. "sin(x) * [X2]". x is the x vector; other
                vectors and scalars are referred to by handle or name in brackets.
            x: Required. The vector the equation is evaluated at.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            interpolate: Interpolate vectors of other lengths to x's length. Default: True.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("equation", temporary=temporary, replace=replace, **{"equation": equation, "x": x, "name": name, "interpolate": interpolate})  # type: ignore[return-value]

    def event_monitor(self, *, expression: str, name: str = UNSET, description: str = UNSET, level: Literal["notice", "warning", "error"] = UNSET, log: bool = UNSET, temporary: bool = False, replace: bool = False) -> EventMonitor:
        """Evaluates an expression at every new sample and logs the samples where it is True (non-
        zero), at full data rate. A client polls matches to learn how many were found.

        Args:
            expression: Required. An equation in kst's syntax, True where non-zero, e.g.
                "[TEMP_BATT] > 45".
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            description: Text of the log message (the expression if empty). Default: "".
            level: Log level of its messages. Default: "warning".
            log: Write a message to kst's log when it finds matches. Default: True.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("event_monitor", temporary=temporary, replace=replace, **{"expression": expression, "name": name, "description": description, "level": level, "log": log})  # type: ignore[return-value]

    def exponential_filter(self, *, vector: "Vector", alpha: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> ExponentialFilter:
        """Computes the exponential of an input vector.

        Args:
            vector: Required. The input vector.
            alpha: Required. Smoothing factor, 0 to 1.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("exponential_filter", temporary=temporary, replace=replace, **{"vector": vector, "alpha": alpha, "name": name})  # type: ignore[return-value]

    def exponential_fit(self, *, x: "Vector", y: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> ExponentialFit:
        """Generates an exponential fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("exponential_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name})  # type: ignore[return-value]

    def exponential_weighted_fit(self, *, x: "Vector", y: "Vector", weights: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> ExponentialWeightedFit:
        """Generates an exponential weighted fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            weights: Required. The weight of each sample of y.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("exponential_weighted_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "weights": weights, "name": name})  # type: ignore[return-value]

    def flag_filter(self, *, vector: "Vector", flag: "Vector", name: str = UNSET, mask: int = UNSET, valid_is_zero: bool = UNSET, temporary: bool = False, replace: bool = False) -> FlagFilter:
        """Outputs the input vector flagged NaN when flag is non-zero.

        Args:
            vector: Required. The input vector.
            flag: Required. The flags: the output is NaN where a flag is set.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            mask: Bits of the flag that count. Default: 65535.
            valid_is_zero: A sample is valid where the masked flag is 0 (otherwise where it is
                not 0). Default: True.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("flag_filter", temporary=temporary, replace=replace, **{"vector": vector, "flag": flag, "name": name, "mask": mask, "valid_is_zero": valid_is_zero})  # type: ignore[return-value]

    def gaussian_fit(self, *, x: "Vector", y: "Vector", name: str = UNSET, offset: Union["Scalar", float] = UNSET, force_offset: bool = UNSET, temporary: bool = False, replace: bool = False) -> GaussianFit:
        """Generates a gaussian fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            offset: The offset used when force_offset is set. Default: 0.
            force_offset: Fix the offset at offset instead of fitting it. Default: False.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("gaussian_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name, "offset": offset, "force_offset": force_offset})  # type: ignore[return-value]

    def gaussian_weighted_fit(self, *, x: "Vector", y: "Vector", weights: "Vector", name: str = UNSET, offset: Union["Scalar", float] = UNSET, force_offset: bool = UNSET, temporary: bool = False, replace: bool = False) -> GaussianWeightedFit:
        """Generates a gaussian weighted fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            weights: Required. The weight of each sample of y.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            offset: The offset used when force_offset is set. Default: 0.
            force_offset: Fix the offset at offset instead of fitting it. Default: False.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("gaussian_weighted_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "weights": weights, "name": name, "offset": offset, "force_offset": force_offset})  # type: ignore[return-value]

    def generated_vector(self, *, name: str = UNSET, from_: float = UNSET, to: float = UNSET, num_samples: int = UNSET, temporary: bool = False, replace: bool = False) -> GeneratedVector:
        """Evenly spaced values from 'from' to 'to'.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            from_: First value. Default: 0.
            to: Last value. Default: 1.
            num_samples: Number of values, at least 2. Default: 100.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("generated_vector", temporary=temporary, replace=replace, **{"name": name, "from": from_, "to": to, "num_samples": num_samples})  # type: ignore[return-value]

    def generic_filter(self, *, vector: "Vector", numerator: Union["String", str], denominator: Union["String", str], name: str = UNSET, sample_time: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> GenericFilter:
        """Generates a discrete filter from a continuous-time definition.

        Args:
            vector: Required. The input vector.
            numerator: Required. Numerator of the transfer function: polynomial coefficients in
                s, separated by '
            denominator: Required. Denominator of the transfer function: polynomial coefficients
                in s, separated by '
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            sample_time: Sampling interval. Default: 0.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("generic_filter", temporary=temporary, replace=replace, **{"vector": vector, "numerator": numerator, "denominator": denominator, "name": name, "sample_time": sample_time})  # type: ignore[return-value]

    def gradient_fit(self, *, x: "Vector", y: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> GradientFit:
        """Generates a gradient fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("gradient_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name})  # type: ignore[return-value]

    def gradient_weighted_fit(self, *, x: "Vector", y: "Vector", weights: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> GradientWeightedFit:
        """Generates a gradient weighted fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            weights: Required. The weight of each sample of y.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("gradient_weighted_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "weights": weights, "name": name})  # type: ignore[return-value]

    def high_pass_filter(self, *, vector: "Vector", name: str = UNSET, cutoff: Union["Scalar", float] = UNSET, order: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> HighPassFilter:
        """Filters a vector with a zero phase high pass filter with a butterworth amplitude
        response.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            cutoff: Cutoff frequency as a fraction of the sample rate. Default: 0.02.
            order: Order of the Butterworth filter. Default: 4.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("high_pass_filter", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "cutoff": cutoff, "order": order})  # type: ignore[return-value]

    def histogram(self, *, vector: "Vector", name: str = UNSET, num_bins: int = UNSET, range: Tuple[float, float] = UNSET, auto_range: bool = UNSET, normalization: Literal["number", "percent", "fraction", "peak_one"] = UNSET, temporary: bool = False, replace: bool = False) -> Histogram:
        """A histogram of a vector.

        Args:
            vector: Required. The vector to histogram.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            num_bins: Default: chosen from the vector.
            range: Default: the vector's range.
            auto_range: Recompute bins and range whenever the vector changes. Default: False.
            normalization: How counts are scaled: number (the count in each bin), percent,
                fraction, or peak_one (the largest bin is 1). Default: "number".
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("histogram", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "num_bins": num_bins, "range": range, "auto_range": auto_range, "normalization": normalization})  # type: ignore[return-value]

    def image(self, *, matrix: "Matrix", name: str = UNSET, ignore_in_auto_scale: bool = UNSET, has_color_map: bool = UNSET, palette: Literal["grayscale", "red_temperature", "spectrum", "eos_a", "eos_b", "kst_colors", "spectrum_cyclical", "hot_cold"] = UNSET, z_range: Tuple[float, float] = UNSET, z_auto: bool = UNSET, has_contours: bool = UNSET, num_contours: int = UNSET, contour_color: str = UNSET, contour_width: int = UNSET, temporary: bool = False, replace: bool = False) -> Image:
        """A matrix shown as a colour map, contours, or both. Add it to a plot with plot.add.

        Args:
            matrix: Required. The matrix shown.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            ignore_in_auto_scale: Leave it out when the plot scales its axes automatically.
                Default: False.
            has_color_map: Show the values as colours (with palette). Default: True.
            palette: The colour palette. Default: "grayscale".
            z_range: Values mapped to the ends of the palette. Setting it turns z_auto off.
            z_auto: The colour scale follows the data's minimum and maximum at every update.
                Default: True.
            has_contours: Draw contour lines. Default: False.
            num_contours: Number of contour levels, evenly spaced. Default: 10.
            contour_color: Colour of the contour lines. Default: "#ff0000".
            contour_width: Width of the contour lines; -1 makes it vary with the level. Default:
                0.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("image", temporary=temporary, replace=replace, **{"matrix": matrix, "name": name, "ignore_in_auto_scale": ignore_in_auto_scale, "has_color_map": has_color_map, "palette": palette, "z_range": z_range, "z_auto": z_auto, "has_contours": has_contours, "num_contours": num_contours, "contour_color": contour_color, "contour_width": contour_width})  # type: ignore[return-value]

    def interpolation_akima(self, *, x: "Vector", y: "Vector", x_new: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> InterpolationAkima:
        """Generates a non-rounded Akima interpolation for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            x_new: Required. The x values to interpolate at.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("interpolation_akima", temporary=temporary, replace=replace, **{"x": x, "y": y, "x_new": x_new, "name": name})  # type: ignore[return-value]

    def interpolation_akima_periodic(self, *, x: "Vector", y: "Vector", x_new: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> InterpolationAkimaPeriodic:
        """Generates a non-rounded periodic Akima interpolation for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            x_new: Required. The x values to interpolate at.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("interpolation_akima_periodic", temporary=temporary, replace=replace, **{"x": x, "y": y, "x_new": x_new, "name": name})  # type: ignore[return-value]

    def interpolation_cubic_spline(self, *, x: "Vector", y: "Vector", x_new: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> InterpolationCubicSpline:
        """Generates a spline interpolation for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            x_new: Required. The x values to interpolate at.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("interpolation_cubic_spline", temporary=temporary, replace=replace, **{"x": x, "y": y, "x_new": x_new, "name": name})  # type: ignore[return-value]

    def interpolation_cubic_spline_periodic(self, *, x: "Vector", y: "Vector", x_new: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> InterpolationCubicSplinePeriodic:
        """Generates a cubic spline interpolation for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            x_new: Required. The x values to interpolate at.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("interpolation_cubic_spline_periodic", temporary=temporary, replace=replace, **{"x": x, "y": y, "x_new": x_new, "name": name})  # type: ignore[return-value]

    def interpolation_linear(self, *, x: "Vector", y: "Vector", x_new: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> InterpolationLinear:
        """Generates a linear interpolation for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            x_new: Required. The x values to interpolate at.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("interpolation_linear", temporary=temporary, replace=replace, **{"x": x, "y": y, "x_new": x_new, "name": name})  # type: ignore[return-value]

    def interpolation_polynomial(self, *, x: "Vector", y: "Vector", x_new: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> InterpolationPolynomial:
        """Generates a polynomial interpolation for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            x_new: Required. The x values to interpolate at.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("interpolation_polynomial", temporary=temporary, replace=replace, **{"x": x, "y": y, "x_new": x_new, "name": name})  # type: ignore[return-value]

    def ipc_source(self, *, file: Union[str, os.PathLike], name: str = UNSET, replace: bool = False) -> IpcSource:
        """An IPC data source, IPC:<name>: data a client streams into kst (stream.open,
        stream.append). file is "IPC:<name>"; it can be made before any producer has opened the
        source, and fills in when one does. Its producer sets everything else.

        Args:
            file: Required. The file, on kst's machine. Set at creation only.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("ipc_source", replace=replace, **{"file": file, "name": name})  # type: ignore[return-value]

    def knee_frequency_fit(self, *, x: "Vector", y: "Vector", max_red_noise_frequency: Union["Scalar", float], min_white_noise_frequency: Union["Scalar", float], white_noise_c: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> KneeFrequencyFit:
        """Generates a knee frequency fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            max_red_noise_frequency: Required. Highest frequency of the 1/f^a part.
            min_white_noise_frequency: Required. Lowest frequency of the white-noise part.
            white_noise_c: Required. Initial guess of the white-noise level.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("knee_frequency_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "max_red_noise_frequency": max_red_noise_frequency, "min_white_noise_frequency": min_white_noise_frequency, "white_noise_c": white_noise_c, "name": name})  # type: ignore[return-value]

    def label(self, *, text: str, name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, fill_color: str = UNSET, fill_style: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"] = UNSET, stroke_width: float = UNSET, stroke_color: str = UNSET, stroke_style: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, stroke_join: Literal["miter", "bevel", "round"] = UNSET, stroke_cap: Literal["flat", "square", "round"] = UNSET, font_family: str = UNSET, font_size: float = UNSET, font_color: str = UNSET, bold: bool = UNSET, italic: bool = UNSET, fix_left: bool = UNSET, replace: bool = False) -> Label:
        """Text on a tab, in kst's label syntax. Its size follows the text and the font.

        Args:
            text: Required. The text, as typed in the label dialog: x^2, \\alpha, \\textbf{...},
                and references such as [V1:Max] to scalars, strings and vector statistics, which
                update with the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            fill_color: Fill colour. Default: kst's default for this kind of item.
            fill_style: Fill pattern: none, solid, or one of Qt's patterns. Default: kst's
                default for this kind of item.
            stroke_width: Width of the outline (or of the line), in the dialog's units.
            stroke_color: Colour of the outline (or of the line).
            stroke_style: Outline (or line) style; none draws no outline.
            stroke_join: How outline corners are joined.
            stroke_cap: How line ends are drawn.
            font_family: Font family of the text; "" = kst's default font.
            font_size: Font size of the text, in points as in the dialog (kst scales fonts with
                the window size).
            font_color: Text colour of the text.
            bold: Bold text.
            italic: Italic text.
            fix_left: When the text changes, keep the left edge in place (otherwise the right
                edge).
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("label", replace=replace, **{"text": text, "name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "fill_color": fill_color, "fill_style": fill_style, "stroke_width": stroke_width, "stroke_color": stroke_color, "stroke_style": stroke_style, "stroke_join": stroke_join, "stroke_cap": stroke_cap, "font_family": font_family, "font_size": font_size, "font_color": font_color, "bold": bold, "italic": italic, "fix_left": fix_left})  # type: ignore[return-value]

    def legend(self, *, plot: "Plot", name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, fill_color: str = UNSET, fill_style: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"] = UNSET, stroke_width: float = UNSET, stroke_color: str = UNSET, stroke_style: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, stroke_join: Literal["miter", "bevel", "round"] = UNSET, stroke_cap: Literal["flat", "square", "round"] = UNSET, title: str = UNSET, vertical: bool = UNSET, auto_contents: bool = UNSET, relations: List["Relation"] = UNSET, font_family: str = UNSET, font_size: float = UNSET, font_color: str = UNSET, bold: bool = UNSET, italic: bool = UNSET) -> Legend:
        """A plot's legend; a plot has at most one (creating it on a plot that has one returns that
        one). Deleting it hides it.

        Args:
            plot: Required. The plot whose legend it is. Set at creation only.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            fill_color: Fill colour. Default: kst's default for this kind of item.
            fill_style: Fill pattern: none, solid, or one of Qt's patterns. Default: kst's
                default for this kind of item.
            stroke_width: Width of the outline (or of the line), in the dialog's units.
            stroke_color: Colour of the outline (or of the line).
            stroke_style: Outline (or line) style; none draws no outline.
            stroke_join: How outline corners are joined.
            stroke_cap: How line ends are drawn.
            title: A title above the entries; "" = none. Default: "".
            vertical: Entries one under another (otherwise side by side). Default: True.
            auto_contents: List every curve and image in the plot. Setting relations turns it
                off. Default: True.
            relations: The curves and images listed, in order (with auto_contents, the plot's).
            font_family: Font family of the entries; "" = kst's default font.
            font_size: Font size of the entries, in points as in the dialog (kst scales fonts
                with the window size).
            font_color: Text colour of the entries.
            bold: Bold text.
            italic: Italic text.
        """
        return self.create("legend", **{"plot": plot, "name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "fill_color": fill_color, "fill_style": fill_style, "stroke_width": stroke_width, "stroke_color": stroke_color, "stroke_style": stroke_style, "stroke_join": stroke_join, "stroke_cap": stroke_cap, "title": title, "vertical": vertical, "auto_contents": auto_contents, "relations": relations, "font_family": font_family, "font_size": font_size, "font_color": font_color, "bold": bold, "italic": italic})  # type: ignore[return-value]

    def line_fit(self, *, x: "Vector", y: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> LineFit:
        """Generates a line of best fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("line_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name})  # type: ignore[return-value]

    def linear_fit(self, *, x: "Vector", y: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> LinearFit:
        """Generates a linear fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("linear_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name})  # type: ignore[return-value]

    def linear_weighted_fit(self, *, x: "Vector", y: "Vector", weights: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> LinearWeightedFit:
        """Generates a linear weighted fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            weights: Required. The weight of each sample of y.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("linear_weighted_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "weights": weights, "name": name})  # type: ignore[return-value]

    def lock_in(self, *, vector: "Vector", reference: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> LockIn:
        """Lock-In amplifies Input using a Reference carrier wave

        Args:
            vector: Required. The input vector.
            reference: Required. Input.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("lock_in", temporary=temporary, replace=replace, **{"vector": vector, "reference": reference, "name": name})  # type: ignore[return-value]

    def lorentzian_fit(self, *, x: "Vector", y: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> LorentzianFit:
        """Generates a lorentzian fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("lorentzian_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name})  # type: ignore[return-value]

    def lorentzian_weighted_fit(self, *, x: "Vector", y: "Vector", weights: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> LorentzianWeightedFit:
        """Generates a lorentzian weighted fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            weights: Required. The weight of each sample of y.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("lorentzian_weighted_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "weights": weights, "name": name})  # type: ignore[return-value]

    def low_pass_filter(self, *, vector: "Vector", name: str = UNSET, cutoff: Union["Scalar", float] = UNSET, order: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> LowPassFilter:
        """Filters a vector with a zero phase low pass filter with a butterworth amplitude
        response.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            cutoff: Cutoff frequency as a fraction of the sample rate. Default: 0.1.
            order: Order of the Butterworth filter. Default: 4.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("low_pass_filter", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "cutoff": cutoff, "order": order})  # type: ignore[return-value]

    def moving_average(self, *, vector: "Vector", samples: Union["Scalar", float], name: str = UNSET, weighted: bool = UNSET, temporary: bool = False, replace: bool = False) -> MovingAverage:
        """Computes the moving average of the input vector.

        Args:
            vector: Required. The input vector.
            samples: Required. Number of samples averaged.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            weighted: Weight the samples triangularly instead of equally. Default: False.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("moving_average", temporary=temporary, replace=replace, **{"vector": vector, "samples": samples, "name": name, "weighted": weighted})  # type: ignore[return-value]

    def moving_median(self, *, vector: "Vector", samples: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> MovingMedian:
        """Computes the moving median of the input vector.

        Args:
            vector: Required. The input vector.
            samples: Required. Number of samples of which the median is taken.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("moving_median", temporary=temporary, replace=replace, **{"vector": vector, "samples": samples, "name": name})  # type: ignore[return-value]

    def noise_addition(self, *, vector: "Vector", sigma: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> NoiseAddition:
        """Adds Gaussian noise to a set of data, of a specified standard deviation.

        Args:
            vector: Required. The input vector.
            sigma: Required. Standard deviation of the gaussian noise added.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("noise_addition", temporary=temporary, replace=replace, **{"vector": vector, "sigma": sigma, "name": name})  # type: ignore[return-value]

    def periodogram(self, *, time: "Vector", data: "Vector", oversampling: Union["Scalar", float], nyquist_factor: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> Periodogram:
        """Takes the outputVectorPeriodogram of a given inputVectorData set. The inputVectorData is
        not assumed to be sampled at equal inputVectorTime intervals.

        Args:
            time: Required. Input.
            data: Required. Input.
            oversampling: Required. Oversampling factor of the frequencies.
            nyquist_factor: Required. Highest frequency, as a multiple of the average Nyquist
                frequency.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("periodogram", temporary=temporary, replace=replace, **{"time": time, "data": data, "oversampling": oversampling, "nyquist_factor": nyquist_factor, "name": name})  # type: ignore[return-value]

    def phase(self, *, time: "Vector", data: "Vector", period: Union["Scalar", float], zero_phase: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> Phase:
        """Phases a given data set to the specified period and zero outputVectorPhase.

        Args:
            time: Required. Input.
            data: Required. Input.
            period: Required. Period to fold with, in units of time.
            zero_phase: Required. Time at which the phase is 0.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("phase", temporary=temporary, replace=replace, **{"time": time, "data": data, "period": period, "zero_phase": zero_phase, "name": name})  # type: ignore[return-value]

    def picture(self, *, image: Union[str, os.PathLike, bytes], name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, replace: bool = False) -> Picture:
        """A bitmap picture (PNG, JPEG, ...), stored in the session. Default: 0.2 of the tab wide,
        centred.

        Args:
            image: Required. The image: a path on kst's machine, or the file's bytes. Reading it
                gives PNG bytes.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("picture", replace=replace, **{"image": image, "name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos})  # type: ignore[return-value]

    def plot(self, *, name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, title: str = UNSET, x_label: str = UNSET, y_label: str = UNSET, x_log: bool = UNSET, y_log: bool = UNSET, x_range: Tuple[float, float] = UNSET, y_range: Tuple[float, float] = UNSET, x_zoom_mode: Literal["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"] = UNSET, y_zoom_mode: Literal["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"] = UNSET, show_legend: bool = UNSET, right_label: str = UNSET, font_family: str = UNSET, font_size: float = UNSET, font_color: str = UNSET, bold: bool = UNSET, italic: bool = UNSET, fill_color: str = UNSET, fill_style: Literal["none", "solid", "dense_1", "dense_2", "dense_3", "dense_4", "dense_5", "dense_6", "dense_7", "horizontal", "vertical", "cross", "b_diagonal", "f_diagonal", "diagonal_cross"] = UNSET, stroke_width: float = UNSET, stroke_color: str = UNSET, stroke_style: Literal["none", "solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, stroke_join: Literal["miter", "bevel", "round"] = UNSET, stroke_cap: Literal["flat", "square", "round"] = UNSET, x_reversed: bool = UNSET, x_time: bool = UNSET, x_time_interpretation: Literal["year", "ctime", "jd", "mjd", "rjd", "ait", "excel"] = UNSET, x_time_display: Literal["year", "yyyy_mm_dd_hh_mm_ss", "dd_mm_yyyy_hh_mm_ss", "text_date", "local_date", "jd", "mjd", "rjd", "custom"] = UNSET, x_time_format: str = UNSET, x_timezone: str = UNSET, x_base_offset: Literal["auto", "on", "off"] = UNSET, x_label_rotation: int = UNSET, x_major_ticks: Literal["coarse", "normal", "fine", "very_fine"] = UNSET, x_minor_ticks: int = UNSET, x_major_grid: bool = UNSET, x_minor_grid: bool = UNSET, x_major_grid_color: str = UNSET, x_minor_grid_color: str = UNSET, y_reversed: bool = UNSET, y_time: bool = UNSET, y_time_interpretation: Literal["year", "ctime", "jd", "mjd", "rjd", "ait", "excel"] = UNSET, y_time_display: Literal["year", "yyyy_mm_dd_hh_mm_ss", "dd_mm_yyyy_hh_mm_ss", "text_date", "local_date", "jd", "mjd", "rjd", "custom"] = UNSET, y_time_format: str = UNSET, y_timezone: str = UNSET, y_base_offset: Literal["auto", "on", "off"] = UNSET, y_label_rotation: int = UNSET, y_major_ticks: Literal["coarse", "normal", "fine", "very_fine"] = UNSET, y_minor_ticks: int = UNSET, y_major_grid: bool = UNSET, y_minor_grid: bool = UNSET, y_major_grid_color: str = UNSET, y_minor_grid_color: str = UNSET, hide_top: bool = UNSET, hide_bottom: bool = UNSET, hide_left: bool = UNSET, hide_right: bool = UNSET, replace: bool = False) -> Plot:
        """A plot. Without pos and size at creation it joins the tab's automatic layout.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            title: "" = automatic. Default: "".
            x_label: "" = automatic. Default: "".
            y_label: "" = automatic. Default: "".
            x_log: Logarithmic x axis. Default: False.
            y_log: Logarithmic y axis. Default: False.
            x_range: The range shown, also while kst autoscales. Setting it makes the x axis
                fixed.
            y_range: The range shown, also while kst autoscales. Setting it makes the y axis
                fixed.
            x_zoom_mode: How the x axis follows the data: auto, auto_border (auto with a
                margin), fixed (x_range), spike_insensitive, or mean_centered (fixed width,
                centred on the mean).
            y_zoom_mode: How the y axis follows the data: auto, auto_border (auto with a
                margin), fixed (y_range), spike_insensitive, or mean_centered (fixed width,
                centred on the mean).
            show_legend: Show a legend of the plot's curves. Default: False.
            right_label: The label on the right; "" = automatic. Default: "".
            font_family: Font family of the plot's labels (those that use the plot's font); "" =
                kst's default font.
            font_size: Font size of the plot's labels (those that use the plot's font), in
                points as in the dialog (kst scales fonts with the window size).
            font_color: Text colour of the plot's labels (those that use the plot's font).
            bold: Bold text.
            italic: Italic text.
            fill_color: Fill colour. Default: kst's default for this kind of item.
            fill_style: Fill pattern: none, solid, or one of Qt's patterns. Default: kst's
                default for this kind of item.
            stroke_width: Width of the outline (or of the line), in the dialog's units.
            stroke_color: Colour of the outline (or of the line).
            stroke_style: Outline (or line) style; none draws no outline.
            stroke_join: How outline corners are joined.
            stroke_cap: How line ends are drawn.
            x_reversed: The axis runs from high to low (Reversed). Default: False.
            x_time: Show the numbers as times (Interpret as), using x_time_interpretation and
                x_time_display. Default: False.
            x_time_interpretation: What the numbers are: year, ctime (seconds since 1970, UTC),
                jd, mjd, rjd (Julian dates), ait (TAI seconds), excel (days since 1900).
            x_time_display: How times are shown; custom uses x_time_format.
            x_time_format: Qt date/time format (e.g. "hh:mm:ss"), for x_time_display custom.
            x_timezone: Time zone times are shown in: an IANA name ("Europe/Paris") or "UTC".
            x_base_offset: Base / offset mode of the tick labels: auto (when they would be too
                long), on, off.
            x_label_rotation: Rotation of the tick labels, degrees.
            x_major_ticks: Spacing of the major ticks.
            x_minor_ticks: Minor ticks between major ones; -1 = automatic. Default: -1.
            x_major_grid: Draw grid lines at the major ticks.
            x_minor_grid: Draw grid lines at the minor ticks.
            x_major_grid_color: Colour of the major grid lines.
            x_minor_grid_color: Colour of the minor grid lines.
            y_reversed: The axis runs from high to low (Reversed). Default: False.
            y_time: Show the numbers as times (Interpret as), using y_time_interpretation and
                y_time_display. Default: False.
            y_time_interpretation: What the numbers are: year, ctime (seconds since 1970, UTC),
                jd, mjd, rjd (Julian dates), ait (TAI seconds), excel (days since 1900).
            y_time_display: How times are shown; custom uses y_time_format.
            y_time_format: Qt date/time format (e.g. "hh:mm:ss"), for y_time_display custom.
            y_timezone: Time zone times are shown in: an IANA name ("Europe/Paris") or "UTC".
            y_base_offset: Base / offset mode of the tick labels: auto (when they would be too
                long), on, off.
            y_label_rotation: Rotation of the tick labels, degrees.
            y_major_ticks: Spacing of the major ticks.
            y_minor_ticks: Minor ticks between major ones; -1 = automatic. Default: -1.
            y_major_grid: Draw grid lines at the major ticks.
            y_minor_grid: Draw grid lines at the minor ticks.
            y_major_grid_color: Colour of the major grid lines.
            y_minor_grid_color: Colour of the minor grid lines.
            hide_top: Hide the margin and labels on the top (Hide Margins and Labels). Default:
                False.
            hide_bottom: Hide the margin and labels on the bottom (Hide Margins and Labels).
                Default: False.
            hide_left: Hide the margin and labels on the left (Hide Margins and Labels).
                Default: False.
            hide_right: Hide the margin and labels on the right (Hide Margins and Labels).
                Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("plot", replace=replace, **{"name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "title": title, "x_label": x_label, "y_label": y_label, "x_log": x_log, "y_log": y_log, "x_range": x_range, "y_range": y_range, "x_zoom_mode": x_zoom_mode, "y_zoom_mode": y_zoom_mode, "show_legend": show_legend, "right_label": right_label, "font_family": font_family, "font_size": font_size, "font_color": font_color, "bold": bold, "italic": italic, "fill_color": fill_color, "fill_style": fill_style, "stroke_width": stroke_width, "stroke_color": stroke_color, "stroke_style": stroke_style, "stroke_join": stroke_join, "stroke_cap": stroke_cap, "x_reversed": x_reversed, "x_time": x_time, "x_time_interpretation": x_time_interpretation, "x_time_display": x_time_display, "x_time_format": x_time_format, "x_timezone": x_timezone, "x_base_offset": x_base_offset, "x_label_rotation": x_label_rotation, "x_major_ticks": x_major_ticks, "x_minor_ticks": x_minor_ticks, "x_major_grid": x_major_grid, "x_minor_grid": x_minor_grid, "x_major_grid_color": x_major_grid_color, "x_minor_grid_color": x_minor_grid_color, "y_reversed": y_reversed, "y_time": y_time, "y_time_interpretation": y_time_interpretation, "y_time_display": y_time_display, "y_time_format": y_time_format, "y_timezone": y_timezone, "y_base_offset": y_base_offset, "y_label_rotation": y_label_rotation, "y_major_ticks": y_major_ticks, "y_minor_ticks": y_minor_ticks, "y_major_grid": y_major_grid, "y_minor_grid": y_minor_grid, "y_major_grid_color": y_major_grid_color, "y_minor_grid_color": y_minor_grid_color, "hide_top": hide_top, "hide_bottom": hide_bottom, "hide_left": hide_left, "hide_right": hide_right})  # type: ignore[return-value]

    def polynomial_fit(self, *, x: "Vector", y: "Vector", name: str = UNSET, order: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> PolynomialFit:
        """Generates a polynomial fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            order: Order of the polynomial. Default: 2.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("polynomial_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name, "order": order})  # type: ignore[return-value]

    def polynomial_weighted_fit(self, *, x: "Vector", y: "Vector", weights: "Vector", name: str = UNSET, order: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> PolynomialWeightedFit:
        """Generates a polynomial weighted fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            weights: Required. The weight of each sample of y.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            order: Order of the polynomial. Default: 2.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("polynomial_weighted_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "weights": weights, "name": name, "order": order})  # type: ignore[return-value]

    def shared_axis_box(self, *, plots: List["Plot"], name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, share_x: bool = UNSET, share_y: bool = UNSET, replace: bool = False) -> SharedAxisBox:
        """Plots stacked so that they share their axes and zoom together (Create Shared Axis Box).
        It takes the rectangle around its plots. Deleting it breaks it: the plots stay.

        Args:
            plots: Required. The plots it holds: at least one, all on the same tab and with the
                same parent, none in another shared-axis box. Set at creation only.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            share_x: The plots share their x axis. Not given at creation: as the plots' ranges
                suggest.
            share_y: The plots share their y axis. Not given at creation: as the plots' ranges
                suggest.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("shared_axis_box", replace=replace, **{"plots": plots, "name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos, "share_x": share_x, "share_y": share_y})  # type: ignore[return-value]

    def shift(self, *, vector: "Vector", name: str = UNSET, dx: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> Shift:
        """Shifts (and truncates) a vector.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            dx: Shift, in samples. Default: 0.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("shift", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "dx": dx})  # type: ignore[return-value]

    def sinusoid_fit(self, *, x: "Vector", y: "Vector", name: str = UNSET, harmonics: Union["Scalar", float] = UNSET, period: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> SinusoidFit:
        """Generates a sinusoid fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            harmonics: Number of harmonics fitted besides the fundamental. Default: 0.
            period: Period of the fundamental, in units of x. Default: 1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("sinusoid_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "name": name, "harmonics": harmonics, "period": period})  # type: ignore[return-value]

    def sinusoid_weighted_fit(self, *, x: "Vector", y: "Vector", weights: "Vector", name: str = UNSET, harmonics: Union["Scalar", float] = UNSET, period: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> SinusoidWeightedFit:
        """Generates a sinusoid weighted fit for a set of data.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            weights: Required. The weight of each sample of y.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            harmonics: Number of harmonics fitted besides the fundamental. Default: 0.
            period: Period of the fundamental, in units of x. Default: 1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("sinusoid_weighted_fit", temporary=temporary, replace=replace, **{"x": x, "y": y, "weights": weights, "name": name, "harmonics": harmonics, "period": period})  # type: ignore[return-value]

    def spectrogram(self, *, vector: "Vector", name: str = UNSET, sample_rate: float = UNSET, window_size: int = UNSET, average: bool = UNSET, fft_length_exponent: int = UNSET, apodize: bool = UNSET, apodize_function: Literal["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"] = UNSET, gaussian_sigma: float = UNSET, remove_mean: bool = UNSET, output: Literal["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"] = UNSET, vector_units: str = UNSET, rate_units: str = UNSET, temporary: bool = False, replace: bool = False) -> Spectrogram:
        """A spectrogram: the spectrum of successive windows of a vector, as a matrix with one
        column per window (show it with an image).

        Args:
            vector: Required. The vector to take the spectrogram of.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            sample_rate: Samples per unit of rate_units (e.g. samples per second, for Hz).
                Default: 100.
            window_size: Samples per window, i.e. per column of the matrix. Default: 500.
            average: Interleaved average of FFTs of length 2^fft_length_exponent within each
                window. Default: True.
            fft_length_exponent: The FFT length is 2 to this power. Default: 12.
            apodize: Apply the apodize_function window before the FFT. Default: True.
            apodize_function: The window function, if apodize. Default: "original".
            gaussian_sigma: Width of the gaussian window, if apodize_function is gaussian.
                Default: 1.
            remove_mean: Subtract the mean before the FFT. Default: True.
            output: What each column holds: amplitude or power, as a spectral density or a
                spectrum. Default: "power_spectral_density".
            vector_units: Units of the vector, e.g. "V"; used in the spectrum's units. Default:
                "V".
            rate_units: Units of sample_rate and of the frequency output, e.g. "Hz". Default:
                "Hz".
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("spectrogram", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "sample_rate": sample_rate, "window_size": window_size, "average": average, "fft_length_exponent": fft_length_exponent, "apodize": apodize, "apodize_function": apodize_function, "gaussian_sigma": gaussian_sigma, "remove_mean": remove_mean, "output": output, "vector_units": vector_units, "rate_units": rate_units})  # type: ignore[return-value]

    def spectrum(self, *, vector: "Vector", name: str = UNSET, sample_rate: float = UNSET, average: bool = UNSET, fft_length_exponent: int = UNSET, apodize: bool = UNSET, apodize_function: Literal["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"] = UNSET, gaussian_sigma: float = UNSET, remove_mean: bool = UNSET, output: Literal["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"] = UNSET, vector_units: str = UNSET, rate_units: str = UNSET, temporary: bool = False, replace: bool = False) -> Spectrum:
        """The spectrum of a vector.

        Args:
            vector: Required. The vector to take the spectrum of.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            sample_rate: Samples per unit of rate_units (e.g. samples per second, for Hz).
                Default: 100.
            average: Interleaved average of FFTs of length 2^fft_length_exponent. Default: True.
            fft_length_exponent: The FFT length is 2 to this power. Default: 12.
            apodize: Apply the apodize_function window before the FFT. Default: True.
            apodize_function: The window function, if apodize. Default: "original".
            gaussian_sigma: Width of the gaussian window, if apodize_function is gaussian.
                Default: 1.
            remove_mean: Subtract the mean before the FFT. Default: True.
            output: What the spectrum output holds: amplitude or power, as a spectral density or
                a spectrum. Default: "power_spectral_density".
            vector_units: Units of the vector, e.g. "V"; used in the spectrum's units. Default:
                "V".
            rate_units: Units of sample_rate and of the frequency output, e.g. "Hz". Default:
                "Hz".
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("spectrum", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "sample_rate": sample_rate, "average": average, "fft_length_exponent": fft_length_exponent, "apodize": apodize, "apodize_function": apodize_function, "gaussian_sigma": gaussian_sigma, "remove_mean": remove_mean, "output": output, "vector_units": vector_units, "rate_units": rate_units})  # type: ignore[return-value]

    def ssdb_source(self, *, file: Union[str, os.PathLike], name: str = UNSET, frame_rate: float = UNSET, cache_budget_mb: int = UNSET, replace: bool = False) -> SsdbSource:
        """A telemetry server read by the ssdb plugin (file ssdb://host:port), with the options of
        its configuration dialog, kept for the server address.

        Args:
            file: Required. The file, on kst's machine. Set at creation only.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            frame_rate: Frames per second, 0.001 to 1000000 (kept to 1 mHz). Changing it reloads
                the source.
            cache_budget_mb: 16 to 1048576 MB. Setting it does not reload the source: it applies
                at the next reload.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("ssdb_source", replace=replace, **{"file": file, "name": name, "frame_rate": frame_rate, "cache_budget_mb": cache_budget_mb})  # type: ignore[return-value]

    def statistics(self, *, vector: "Vector", name: str = UNSET, temporary: bool = False, replace: bool = False) -> Statistics:
        """Determines statistics for a given inputVector set.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("statistics", temporary=temporary, replace=replace, **{"vector": vector, "name": name})  # type: ignore[return-value]

    def svg(self, *, image: Union[str, os.PathLike, bytes], name: str = UNSET, tab: int = UNSET, parent: Optional["ViewItem"] = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, rotation: float = UNSET, fixed_aspect: bool = UNSET, lock_to_data: bool = UNSET, data_pos: Tuple[float, float] = UNSET, replace: bool = False) -> Svg:
        """An SVG picture, stored in the session. Default: 0.2 of the tab wide, centred.

        Args:
            image: Required. The SVG: a path on kst's machine, or the file's bytes. Reading it
                gives the SVG.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            parent: The item it is inside (it moves and is deleted with it), or None: directly
                on the tab. Setting it keeps the item's place on the tab. Inside a plot,
                lock_to_data and data_pos are available. Default: None.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right (also
                inside another item).
            size: Width and height, as fractions of the tab (before rotation). Read-only for
                labels and legends (it follows the text), circles (diameter), lines and arrows
                (start, end).
            rotation: Degrees, clockwise, about the item's centre. Default: 0.
            fixed_aspect: Keep the width/height ratio when the item is resized with the mouse.
            lock_to_data: Inside a plot only: stay at the same data coordinates when the plot
                zooms (the GUI's Lock Position to Data). Default: False.
            data_pos: Inside a plot only: where the item is pinned, in the plot's data
                coordinates (None elsewhere): its centre; a label's bottom-left corner (bottom-
                right without fix_left). Setting it moves the item there and turns lock_to_data
                on.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("svg", replace=replace, **{"image": image, "name": name, "tab": tab, "parent": parent, "pos": pos, "size": size, "rotation": rotation, "fixed_aspect": fixed_aspect, "lock_to_data": lock_to_data, "data_pos": data_pos})  # type: ignore[return-value]

    def sync_bin(self, *, x: "Vector", y: "Vector", num_bins: Union["Scalar", float], x_min: Union["Scalar", float], x_max: Union["Scalar", float], name: str = UNSET, temporary: bool = False, replace: bool = False) -> SyncBin:
        """Synchronously coadd vector Y into inputScalarBins defined by vector X.  Like a 1D map.

        Args:
            x: Required. The x vector.
            y: Required. The y vector: the data.
            num_bins: Required. Input.
            x_min: Required. Input.
            x_max: Required. Input.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("sync_bin", temporary=temporary, replace=replace, **{"x": x, "y": y, "num_bins": num_bins, "x_min": x_min, "x_max": x_max, "name": name})  # type: ignore[return-value]

    def unwind_filter(self, *, vector: "Vector", name: str = UNSET, maximum: Union["Scalar", float] = UNSET, minimum: Union["Scalar", float] = UNSET, step: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> UnwindFilter:
        """Unwinds data that have wrapped.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            maximum: Upper end of the wrapped range. Default: 360.
            minimum: Lower end of the wrapped range. Default: 0.
            step: A jump larger than this percentage of the range is a wrap. Default: 50.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("unwind_filter", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "maximum": maximum, "minimum": minimum, "step": step})  # type: ignore[return-value]

    def vector_scalar(self, *, data_source: "DataSource", field: str, name: str = UNSET, value: float = UNSET, frame: int = UNSET, temporary: bool = False, replace: bool = False) -> VectorScalar:
        """One frame of a vector field of a data source.

        Args:
            data_source: Required. The data source it reads from.
            field: Required. The field of the data source it reads.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable scalars can be set. Default: 0.
            frame: The frame; -1 is the last. Default: -1.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("vector_scalar", temporary=temporary, replace=replace, **{"data_source": data_source, "field": field, "name": name, "value": value, "frame": frame})  # type: ignore[return-value]

    def window_filter(self, *, vector: "Vector", name: str = UNSET, maximum: Union["Scalar", float] = UNSET, minimum: Union["Scalar", float] = UNSET, temporary: bool = False, replace: bool = False) -> WindowFilter:
        """Suppresses data outside of a given range.

        Args:
            vector: Required. The input vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            maximum: Samples above it become NaN. Default: 1.
            minimum: Samples below it become NaN. Default: 0.
            temporary: Owned by this connection: deleted when it closes, never saved; it becomes
                permanent if something permanent uses it (or a plot shows it). Default: False.
            replace: If an object of this type is already named ``name``, set the given
                properties on it instead of creating another (for results a script recomputes).
                Default: False.
        """
        return self.create("window_filter", temporary=temporary, replace=replace, **{"vector": vector, "name": name, "maximum": maximum, "minimum": minimum})  # type: ignore[return-value]


Client._classes = {
    "object": Object,
    "data_object": DataObject,
    "plugin": Plugin,
    "activity_level": ActivityLevel,
    "view_item": ViewItem,
    "line": Line,
    "arrow": Arrow,
    "data_source": DataSource,
    "ascii_source": AsciiSource,
    "auto_correlation": AutoCorrelation,
    "filter": Filter,
    "band_pass_filter": BandPassFilter,
    "band_stop_filter": BandStopFilter,
    "bin": Bin,
    "box": Box,
    "boxcar_high_pass_filter": BoxcarHighPassFilter,
    "boxcar_low_pass_filter": BoxcarLowPassFilter,
    "chop": Chop,
    "circle": Circle,
    "convolve": Convolve,
    "cross_correlation": CrossCorrelation,
    "cross_spectrum": CrossSpectrum,
    "cumulative_average": CumulativeAverage,
    "cumulative_sum": CumulativeSum,
    "relation": Relation,
    "curve": Curve,
    "matrix": Matrix,
    "data_matrix": DataMatrix,
    "scalar": Scalar,
    "data_scalar": DataScalar,
    "string": String,
    "data_string": DataString,
    "vector": Vector,
    "data_vector": DataVector,
    "deconvolve": Deconvolve,
    "despike_filter": DespikeFilter,
    "differentiation": Differentiation,
    "editable_matrix": EditableMatrix,
    "editable_vector": EditableVector,
    "effective_bandwidth": EffectiveBandwidth,
    "ellipse": Ellipse,
    "equation": Equation,
    "event_monitor": EventMonitor,
    "exponential_filter": ExponentialFilter,
    "fit": Fit,
    "exponential_fit": ExponentialFit,
    "exponential_weighted_fit": ExponentialWeightedFit,
    "flag_filter": FlagFilter,
    "gaussian_fit": GaussianFit,
    "gaussian_weighted_fit": GaussianWeightedFit,
    "generated_vector": GeneratedVector,
    "generic_filter": GenericFilter,
    "gradient_fit": GradientFit,
    "gradient_weighted_fit": GradientWeightedFit,
    "high_pass_filter": HighPassFilter,
    "histogram": Histogram,
    "image": Image,
    "interpolation_akima": InterpolationAkima,
    "interpolation_akima_periodic": InterpolationAkimaPeriodic,
    "interpolation_cubic_spline": InterpolationCubicSpline,
    "interpolation_cubic_spline_periodic": InterpolationCubicSplinePeriodic,
    "interpolation_linear": InterpolationLinear,
    "interpolation_polynomial": InterpolationPolynomial,
    "ipc_source": IpcSource,
    "knee_frequency_fit": KneeFrequencyFit,
    "label": Label,
    "legend": Legend,
    "line_fit": LineFit,
    "linear_fit": LinearFit,
    "linear_weighted_fit": LinearWeightedFit,
    "lock_in": LockIn,
    "lorentzian_fit": LorentzianFit,
    "lorentzian_weighted_fit": LorentzianWeightedFit,
    "low_pass_filter": LowPassFilter,
    "moving_average": MovingAverage,
    "moving_median": MovingMedian,
    "noise_addition": NoiseAddition,
    "periodogram": Periodogram,
    "phase": Phase,
    "picture": Picture,
    "plot": Plot,
    "polynomial_fit": PolynomialFit,
    "polynomial_weighted_fit": PolynomialWeightedFit,
    "shared_axis_box": SharedAxisBox,
    "shift": Shift,
    "sinusoid_fit": SinusoidFit,
    "sinusoid_weighted_fit": SinusoidWeightedFit,
    "spectrogram": Spectrogram,
    "spectrum": Spectrum,
    "ssdb_source": SsdbSource,
    "statistics": Statistics,
    "svg": Svg,
    "sync_bin": SyncBin,
    "unwind_filter": UnwindFilter,
    "vector_scalar": VectorScalar,
    "window_filter": WindowFilter,
}

__all__ = [
    "Object",
    "DataObject",
    "Plugin",
    "ActivityLevel",
    "ViewItem",
    "Line",
    "Arrow",
    "DataSource",
    "AsciiSource",
    "AutoCorrelation",
    "Filter",
    "BandPassFilter",
    "BandStopFilter",
    "Bin",
    "Box",
    "BoxcarHighPassFilter",
    "BoxcarLowPassFilter",
    "Chop",
    "Circle",
    "Convolve",
    "CrossCorrelation",
    "CrossSpectrum",
    "CumulativeAverage",
    "CumulativeSum",
    "Relation",
    "Curve",
    "Matrix",
    "DataMatrix",
    "Scalar",
    "DataScalar",
    "String",
    "DataString",
    "Vector",
    "DataVector",
    "Deconvolve",
    "DespikeFilter",
    "Differentiation",
    "EditableMatrix",
    "EditableVector",
    "EffectiveBandwidth",
    "Ellipse",
    "Equation",
    "EventMonitor",
    "ExponentialFilter",
    "Fit",
    "ExponentialFit",
    "ExponentialWeightedFit",
    "FlagFilter",
    "GaussianFit",
    "GaussianWeightedFit",
    "GeneratedVector",
    "GenericFilter",
    "GradientFit",
    "GradientWeightedFit",
    "HighPassFilter",
    "Histogram",
    "Image",
    "InterpolationAkima",
    "InterpolationAkimaPeriodic",
    "InterpolationCubicSpline",
    "InterpolationCubicSplinePeriodic",
    "InterpolationLinear",
    "InterpolationPolynomial",
    "IpcSource",
    "KneeFrequencyFit",
    "Label",
    "Legend",
    "LineFit",
    "LinearFit",
    "LinearWeightedFit",
    "LockIn",
    "LorentzianFit",
    "LorentzianWeightedFit",
    "LowPassFilter",
    "MovingAverage",
    "MovingMedian",
    "NoiseAddition",
    "Periodogram",
    "Phase",
    "Picture",
    "Plot",
    "PolynomialFit",
    "PolynomialWeightedFit",
    "SharedAxisBox",
    "Shift",
    "SinusoidFit",
    "SinusoidWeightedFit",
    "Spectrogram",
    "Spectrum",
    "SsdbSource",
    "Statistics",
    "Svg",
    "SyncBin",
    "UnwindFilter",
    "VectorScalar",
    "WindowFilter",
    "Client",
]
