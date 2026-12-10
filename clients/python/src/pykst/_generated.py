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

PROTOCOL_VERSION = "0.2"


class Object(KstObject):
    """Base of every kst object.

    Abstract: objects of its subtypes have it.
    """
    _type = "object"
    _schema = {"handle": {"kind": "string"}, "type": {"kind": "string"}, "name": {"kind": "string"}}

    @property
    def type(self) -> str:
        """The object's type, e.g. "data_vector". Read-only. Default: None."""
        return self._get("type")

    @property
    def name(self) -> str:
        """Descriptive name. Setting it turns automatic naming off; setting "" turns it back on."""
        return self._get("name")

    @name.setter
    def name(self, value: str) -> None:
        self._set("name", value)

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
    _schema = {"x": {"kind": "handle", "of": "vector"}, "y": {"kind": "handle", "of": "vector"}, "x_error": {"kind": "handle", "nullable": True, "of": "vector"}, "y_error": {"kind": "handle", "nullable": True, "of": "vector"}, "x_minus_error": {"kind": "handle", "nullable": True, "of": "vector"}, "y_minus_error": {"kind": "handle", "nullable": True, "of": "vector"}, "color": {"kind": "color"}, "line_width": {"kind": "float"}, "line_style": {"kind": "enum", "values": ["solid", "dash", "dot", "dash_dot", "dash_dot_dot"]}, "has_lines": {"kind": "bool"}, "has_points": {"kind": "bool"}, "point_type": {"kind": "int"}, "point_size": {"kind": "float"}, "point_density": {"kind": "int"}, "has_bars": {"kind": "bool"}, "bar_fill_color": {"kind": "color"}, "has_head": {"kind": "bool"}, "head_color": {"kind": "color"}}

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
        """Error bars in x (symmetric, or the + side if x_minus_error is set); None for no error
        bars. Default: None.
        """
        return self._get("x_error")

    @x_error.setter
    def x_error(self, value: Optional["Vector"]) -> None:
        self._set("x_error", value)

    @property
    def y_error(self) -> Optional["Vector"]:
        """Error bars in y (symmetric, or the + side if y_minus_error is set); None for no error
        bars. Default: None.
        """
        return self._get("y_error")

    @y_error.setter
    def y_error(self, value: Optional["Vector"]) -> None:
        self._set("y_error", value)

    @property
    def x_minus_error(self) -> Optional["Vector"]:
        """The - side of asymmetric x error bars; None to use x_error for both. Default: None."""
        return self._get("x_minus_error")

    @x_minus_error.setter
    def x_minus_error(self, value: Optional["Vector"]) -> None:
        self._set("x_minus_error", value)

    @property
    def y_minus_error(self) -> Optional["Vector"]:
        """The - side of asymmetric y error bars; None to use y_error for both. Default: None."""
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

class Matrix(Object):
    """Any matrix.

    Abstract: objects of its subtypes have it.
    """
    _type = "matrix"
    _schema = {"width": {"kind": "int"}, "height": {"kind": "int"}, "min": {"kind": "float"}, "max": {"kind": "float"}, "x_min": {"kind": "float"}, "y_min": {"kind": "float"}, "x_step": {"kind": "float"}, "y_step": {"kind": "float"}, "values": {"kind": "array", "ndim": 2}}

    @property
    def width(self) -> int:
        """Number of columns. Read-only. Default: None."""
        return self._get("width")

    @property
    def height(self) -> int:
        """Number of rows. Read-only. Default: None."""
        return self._get("height")

    @property
    def min(self) -> float:
        """Smallest value. Read-only. Default: None."""
        return self._get("min")

    @property
    def max(self) -> float:
        """Largest value. Read-only. Default: None."""
        return self._get("max")

    @property
    def x_min(self) -> float:
        """Read-only. Default: None."""
        return self._get("x_min")

    @property
    def y_min(self) -> float:
        """Read-only. Default: None."""
        return self._get("y_min")

    @property
    def x_step(self) -> float:
        """Read-only. Default: None."""
        return self._get("x_step")

    @property
    def y_step(self) -> float:
        """Read-only. Default: None."""
        return self._get("y_step")

    @property
    def values(self) -> np.ndarray:
        """All the values as float64, shape [height, width]: values[j][i] is at x index i, y index
        j; row 0 is at y_min (the bottom). Read-only. Default: None.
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

class DataObject(Object):
    """Anything that computes outputs from inputs.

    Abstract: objects of its subtypes have it.
    """
    _type = "data_object"
    _schema = {"outputs": {"kind": "object"}}

    @property
    def outputs(self) -> Dict[str, "KstObject"]:
        """Output name -> handle. Read-only. Default: None."""
        return self._get("outputs")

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
        those kst computes or reads. Read-only. Default: None.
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
        """The data source plugin that reads it. Read-only. Default: None."""
        return self._get("source_type")

    @property
    def fields(self) -> List[str]:
        """Vector fields. Read-only. Default: None."""
        return self._get("fields")

    @property
    def scalars(self) -> List[str]:
        """Scalar fields. Read-only. Default: None."""
        return self._get("scalars")

    @property
    def strings(self) -> List[str]:
        """String fields. Read-only. Default: None."""
        return self._get("strings")

    @property
    def matrices(self) -> List[str]:
        """Matrix fields. Read-only. Default: None."""
        return self._get("matrices")

    @property
    def frame_count(self) -> int:
        """Frames in the source (of its INDEX field, or else its first field). Read-only. Default:
        None.
        """
        return self._get("frame_count")

    def field_info(self, *, field: str) -> Any:
        """Frame count and samples per frame of a vector field."""
        return self._call_method("field_info", {"field": field})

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
        those kst computes or reads. Read-only. Default: None.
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
        or computed it; wait_for_data waits for that. Read-only. Default: None.
        """
        return self._get("length")

    @property
    def min(self) -> float:
        """Smallest value (NaN samples are ignored). Read-only. Default: None."""
        return self._get("min")

    @property
    def max(self) -> float:
        """Largest value (NaN samples are ignored). Read-only. Default: None."""
        return self._get("max")

    @property
    def mean(self) -> float:
        """Mean of the values (NaN samples are ignored). Read-only. Default: None."""
        return self._get("mean")

    @property
    def values(self) -> np.ndarray:
        """All the values, as plotted (after skip or averaging), as float64. NaN marks a missing
        sample. Read-only. Default: None.
        """
        return self._get("values")

class DataVector(Vector):
    """A vector read from a field of a data source."""
    _type = "data_vector"
    _schema = {"data_source": {"kind": "handle", "of": "data_source"}, "field": {"kind": "string"}, "start": {"kind": "int"}, "num_frames": {"kind": "int"}, "count_from_end": {"kind": "bool"}, "skip": {"kind": "int"}, "skip_average": {"kind": "bool"}, "samples_per_frame": {"kind": "int"}}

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
        """Samples per frame of the field; each frame read adds this many samples. Read-only.
        Default: None.
        """
        return self._get("samples_per_frame")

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
        """Output: the x values (a copy of x, or x interpolated). Read-only. Default: None."""
        return self._get("x_out")

    @property
    def y_out(self) -> "Vector":
        """Output: the equation's values. Read-only. Default: None."""
        return self._get("y_out")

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
        """Output: the bin centres. Read-only. Default: None."""
        return self._get("bins")

    @property
    def counts(self) -> "Vector":
        """Output: the (normalized) counts. Read-only. Default: None."""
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

class ViewItem(Object):
    """Anything drawn on a tab: plots, labels, legends, boxes, ...

    Abstract: objects of its subtypes have it.
    """
    _type = "view_item"
    _schema = {"tab": {"kind": "int"}, "pos": {"kind": "point"}, "size": {"kind": "size"}}

    @property
    def tab(self) -> int:
        """The tab (index) it is on. Default at creation: the current tab. Set at creation only."""
        return self._get("tab")

    @property
    def pos(self) -> Tuple[float, float]:
        """Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right."""
        return self._get("pos")

    @pos.setter
    def pos(self, value: Tuple[float, float]) -> None:
        self._set("pos", value)

    @property
    def size(self) -> Tuple[float, float]:
        """Width and height, as fractions of the tab."""
        return self._get("size")

    @size.setter
    def size(self, value: Tuple[float, float]) -> None:
        self._set("size", value)

class Plot(ViewItem):
    """A plot. Without pos and size at creation it joins the tab's automatic layout."""
    _type = "plot"
    _schema = {"title": {"kind": "string"}, "x_label": {"kind": "string"}, "y_label": {"kind": "string"}, "x_log": {"kind": "bool"}, "y_log": {"kind": "bool"}, "x_range": {"kind": "range"}, "y_range": {"kind": "range"}, "x_zoom_mode": {"kind": "enum", "values": ["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"]}, "y_zoom_mode": {"kind": "enum", "values": ["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"]}, "show_legend": {"kind": "bool"}, "relations": {"items": {"kind": "handle", "of": "relation"}, "kind": "list"}}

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
        """Setting it makes the x axis fixed."""
        return self._get("x_range")

    @x_range.setter
    def x_range(self, value: Tuple[float, float]) -> None:
        self._set("x_range", value)

    @property
    def y_range(self) -> Tuple[float, float]:
        """Setting it makes the y axis fixed."""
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
        """The curves and images it shows. Read-only. Default: None."""
        return self._get("relations")

    def add(self, *, object: "Relation") -> None:
        """Show a curve or image in this plot."""
        self._call_method("add", {"object": object})

    def auto_zoom(self) -> None:
        """Zoom to show all the data (both axes become auto)."""
        self._call_method("auto_zoom", {})

    def remove(self, *, object: "Relation") -> None:
        """Stop showing a curve or image in this plot (it is not deleted)."""
        self._call_method("remove", {"object": object})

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
        """Output: the frequencies. Read-only. Default: None."""
        return self._get("frequency")

    @property
    def spectrum(self) -> "Vector":
        """Output: the spectrum. Read-only. Default: None."""
        return self._get("spectrum")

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


class Client(_client.Client):
    """A connection to one kst session, with a method to create each kst type. Use pykst.connect()
    or pykst.start().
    """

    def curve(self, *, x: "Vector", y: "Vector", name: str = UNSET, ignore_in_auto_scale: bool = UNSET, x_error: Optional["Vector"] = UNSET, y_error: Optional["Vector"] = UNSET, x_minus_error: Optional["Vector"] = UNSET, y_minus_error: Optional["Vector"] = UNSET, color: str = UNSET, line_width: float = UNSET, line_style: Literal["solid", "dash", "dot", "dash_dot", "dash_dot_dot"] = UNSET, has_lines: bool = UNSET, has_points: bool = UNSET, point_type: int = UNSET, point_size: float = UNSET, point_density: int = UNSET, has_bars: bool = UNSET, bar_fill_color: str = UNSET, has_head: bool = UNSET, head_color: str = UNSET) -> Curve:
        """y against x, with optional error bars.

        Args:
            x: Required. The x vector.
            y: Required. The y vector.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            ignore_in_auto_scale: Leave it out when the plot scales its axes automatically.
                Default: False.
            x_error: Error bars in x (symmetric, or the + side if x_minus_error is set); None
                for no error bars. Default: None.
            y_error: Error bars in y (symmetric, or the + side if y_minus_error is set); None
                for no error bars. Default: None.
            x_minus_error: The - side of asymmetric x error bars; None to use x_error for both.
                Default: None.
            y_minus_error: The - side of asymmetric y error bars; None to use y_error for both.
                Default: None.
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
        """
        return self.create("curve", **{"x": x, "y": y, "name": name, "ignore_in_auto_scale": ignore_in_auto_scale, "x_error": x_error, "y_error": y_error, "x_minus_error": x_minus_error, "y_minus_error": y_minus_error, "color": color, "line_width": line_width, "line_style": line_style, "has_lines": has_lines, "has_points": has_points, "point_type": point_type, "point_size": point_size, "point_density": point_density, "has_bars": has_bars, "bar_fill_color": bar_fill_color, "has_head": has_head, "head_color": head_color})  # type: ignore[return-value]

    def data_matrix(self, *, data_source: "DataSource", field: str, name: str = UNSET, x_start: int = UNSET, y_start: int = UNSET, x_count: int = UNSET, y_count: int = UNSET, skip: int = UNSET, skip_average: bool = UNSET, frame: int = UNSET) -> DataMatrix:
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
        """
        return self.create("data_matrix", **{"data_source": data_source, "field": field, "name": name, "x_start": x_start, "y_start": y_start, "x_count": x_count, "y_count": y_count, "skip": skip, "skip_average": skip_average, "frame": frame})  # type: ignore[return-value]

    def scalar(self, *, name: str = UNSET, value: float = UNSET) -> Scalar:
        """A scalar. Created ones are editable; others (data object outputs, vector statistics,
        data source scalars) are read-only.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable scalars can be set. Default: 0.
        """
        return self.create("scalar", **{"name": name, "value": value})  # type: ignore[return-value]

    def data_scalar(self, *, data_source: "DataSource", field: str, name: str = UNSET, value: float = UNSET) -> DataScalar:
        """A scalar field of a data source.

        Args:
            data_source: Required. The data source it reads from.
            field: Required. The field of the data source it reads.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable scalars can be set. Default: 0.
        """
        return self.create("data_scalar", **{"data_source": data_source, "field": field, "name": name, "value": value})  # type: ignore[return-value]

    def data_source(self, *, file: Union[str, os.PathLike], name: str = UNSET) -> DataSource:
        """A data file (or other source) opened by one of kst's data source plugins, with its
        default configuration. kst keeps one per file.

        Args:
            file: Required. The file, on kst's machine. Set at creation only.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
        """
        return self.create("data_source", **{"file": file, "name": name})  # type: ignore[return-value]

    def string(self, *, name: str = UNSET, value: str = UNSET) -> String:
        """A string. Created ones are editable; others are read-only.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable strings can be set. Default: "".
        """
        return self.create("string", **{"name": name, "value": value})  # type: ignore[return-value]

    def data_string(self, *, data_source: "DataSource", field: str, name: str = UNSET, value: str = UNSET) -> DataString:
        """A string field of a data source.

        Args:
            data_source: Required. The data source it reads from.
            field: Required. The field of the data source it reads.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable strings can be set. Default: "".
        """
        return self.create("data_string", **{"data_source": data_source, "field": field, "name": name, "value": value})  # type: ignore[return-value]

    def data_vector(self, *, data_source: "DataSource", field: str, name: str = UNSET, start: int = UNSET, num_frames: int = UNSET, count_from_end: bool = UNSET, skip: int = UNSET, skip_average: bool = UNSET) -> DataVector:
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
        """
        return self.create("data_vector", **{"data_source": data_source, "field": field, "name": name, "start": start, "num_frames": num_frames, "count_from_end": count_from_end, "skip": skip, "skip_average": skip_average})  # type: ignore[return-value]

    def editable_matrix(self, *, values: ArrayLike, name: str = UNSET, x_min: float = UNSET, y_min: float = UNSET, x_step: float = UNSET, y_step: float = UNSET) -> EditableMatrix:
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
        """
        return self.create("editable_matrix", **{"values": values, "name": name, "x_min": x_min, "y_min": y_min, "x_step": x_step, "y_step": y_step})  # type: ignore[return-value]

    def editable_vector(self, *, values: ArrayLike, name: str = UNSET) -> EditableVector:
        """A vector whose values the client sets. Setting values replaces them, length included;
        curves using the vector follow.

        Args:
            values: Required. The values (1-D). Any dtype is converted to float64; the length
                may change.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
        """
        return self.create("editable_vector", **{"values": values, "name": name})  # type: ignore[return-value]

    def equation(self, *, equation: str, x: "Vector", name: str = UNSET, interpolate: bool = UNSET) -> Equation:
        """y = f(x), evaluated at each sample of x. Vectors and scalars are referred to by name in
        brackets, e.g. "sin([V1]) * [X2]".

        Args:
            equation: Required. The expression, e.g. "sin(x) * [X2]". x is the x vector; other
                vectors and scalars are referred to by handle or name in brackets.
            x: Required. The vector the equation is evaluated at.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            interpolate: Interpolate vectors of other lengths to x's length. Default: True.
        """
        return self.create("equation", **{"equation": equation, "x": x, "name": name, "interpolate": interpolate})  # type: ignore[return-value]

    def generated_vector(self, *, name: str = UNSET, from_: float = UNSET, to: float = UNSET, num_samples: int = UNSET) -> GeneratedVector:
        """Evenly spaced values from 'from' to 'to'.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            from_: First value. Default: 0.
            to: Last value. Default: 1.
            num_samples: Number of values, at least 2. Default: 100.
        """
        return self.create("generated_vector", **{"name": name, "from": from_, "to": to, "num_samples": num_samples})  # type: ignore[return-value]

    def histogram(self, *, vector: "Vector", name: str = UNSET, num_bins: int = UNSET, range: Tuple[float, float] = UNSET, auto_range: bool = UNSET, normalization: Literal["number", "percent", "fraction", "peak_one"] = UNSET) -> Histogram:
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
        """
        return self.create("histogram", **{"vector": vector, "name": name, "num_bins": num_bins, "range": range, "auto_range": auto_range, "normalization": normalization})  # type: ignore[return-value]

    def image(self, *, matrix: "Matrix", name: str = UNSET, ignore_in_auto_scale: bool = UNSET, has_color_map: bool = UNSET, palette: Literal["grayscale", "red_temperature", "spectrum", "eos_a", "eos_b", "kst_colors", "spectrum_cyclical", "hot_cold"] = UNSET, z_range: Tuple[float, float] = UNSET, z_auto: bool = UNSET, has_contours: bool = UNSET, num_contours: int = UNSET, contour_color: str = UNSET, contour_width: int = UNSET) -> Image:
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
        """
        return self.create("image", **{"matrix": matrix, "name": name, "ignore_in_auto_scale": ignore_in_auto_scale, "has_color_map": has_color_map, "palette": palette, "z_range": z_range, "z_auto": z_auto, "has_contours": has_contours, "num_contours": num_contours, "contour_color": contour_color, "contour_width": contour_width})  # type: ignore[return-value]

    def plot(self, *, name: str = UNSET, tab: int = UNSET, pos: Tuple[float, float] = UNSET, size: Tuple[float, float] = UNSET, title: str = UNSET, x_label: str = UNSET, y_label: str = UNSET, x_log: bool = UNSET, y_log: bool = UNSET, x_range: Tuple[float, float] = UNSET, y_range: Tuple[float, float] = UNSET, x_zoom_mode: Literal["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"] = UNSET, y_zoom_mode: Literal["auto", "auto_border", "fixed", "spike_insensitive", "mean_centered"] = UNSET, show_legend: bool = UNSET) -> Plot:
        """A plot. Without pos and size at creation it joins the tab's automatic layout.

        Args:
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            tab: The tab (index) it is on. Default at creation: the current tab. Set at creation
                only.
            pos: Centre, as fractions of the tab: [0, 0] top left, [1, 1] bottom right.
            size: Width and height, as fractions of the tab.
            title: "" = automatic. Default: "".
            x_label: "" = automatic. Default: "".
            y_label: "" = automatic. Default: "".
            x_log: Logarithmic x axis. Default: False.
            y_log: Logarithmic y axis. Default: False.
            x_range: Setting it makes the x axis fixed.
            y_range: Setting it makes the y axis fixed.
            x_zoom_mode: How the x axis follows the data: auto, auto_border (auto with a
                margin), fixed (x_range), spike_insensitive, or mean_centered (fixed width,
                centred on the mean).
            y_zoom_mode: How the y axis follows the data: auto, auto_border (auto with a
                margin), fixed (y_range), spike_insensitive, or mean_centered (fixed width,
                centred on the mean).
            show_legend: Show a legend of the plot's curves. Default: False.
        """
        return self.create("plot", **{"name": name, "tab": tab, "pos": pos, "size": size, "title": title, "x_label": x_label, "y_label": y_label, "x_log": x_log, "y_log": y_log, "x_range": x_range, "y_range": y_range, "x_zoom_mode": x_zoom_mode, "y_zoom_mode": y_zoom_mode, "show_legend": show_legend})  # type: ignore[return-value]

    def spectrum(self, *, vector: "Vector", name: str = UNSET, sample_rate: float = UNSET, average: bool = UNSET, fft_length_exponent: int = UNSET, apodize: bool = UNSET, apodize_function: Literal["original", "bartlett", "blackman", "connes", "cosine", "gaussian", "hamming", "hann", "welch", "uniform"] = UNSET, gaussian_sigma: float = UNSET, remove_mean: bool = UNSET, output: Literal["amplitude_spectral_density", "power_spectral_density", "amplitude_spectrum", "power_spectrum"] = UNSET, vector_units: str = UNSET, rate_units: str = UNSET) -> Spectrum:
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
        """
        return self.create("spectrum", **{"vector": vector, "name": name, "sample_rate": sample_rate, "average": average, "fft_length_exponent": fft_length_exponent, "apodize": apodize, "apodize_function": apodize_function, "gaussian_sigma": gaussian_sigma, "remove_mean": remove_mean, "output": output, "vector_units": vector_units, "rate_units": rate_units})  # type: ignore[return-value]

    def vector_scalar(self, *, data_source: "DataSource", field: str, name: str = UNSET, value: float = UNSET, frame: int = UNSET) -> VectorScalar:
        """One frame of a vector field of a data source.

        Args:
            data_source: Required. The data source it reads from.
            field: Required. The field of the data source it reads.
            name: Descriptive name. Setting it turns automatic naming off; setting "" turns it
                back on.
            value: The value. Only editable scalars can be set. Default: 0.
            frame: The frame; -1 is the last. Default: -1.
        """
        return self.create("vector_scalar", **{"data_source": data_source, "field": field, "name": name, "value": value, "frame": frame})  # type: ignore[return-value]


Client._classes = {
    "object": Object,
    "relation": Relation,
    "curve": Curve,
    "matrix": Matrix,
    "data_matrix": DataMatrix,
    "data_object": DataObject,
    "scalar": Scalar,
    "data_scalar": DataScalar,
    "data_source": DataSource,
    "string": String,
    "data_string": DataString,
    "vector": Vector,
    "data_vector": DataVector,
    "editable_matrix": EditableMatrix,
    "editable_vector": EditableVector,
    "equation": Equation,
    "generated_vector": GeneratedVector,
    "histogram": Histogram,
    "image": Image,
    "view_item": ViewItem,
    "plot": Plot,
    "spectrum": Spectrum,
    "vector_scalar": VectorScalar,
}

__all__ = [
    "Object",
    "Relation",
    "Curve",
    "Matrix",
    "DataMatrix",
    "DataObject",
    "Scalar",
    "DataScalar",
    "DataSource",
    "String",
    "DataString",
    "Vector",
    "DataVector",
    "EditableMatrix",
    "EditableVector",
    "Equation",
    "GeneratedVector",
    "Histogram",
    "Image",
    "ViewItem",
    "Plot",
    "Spectrum",
    "VectorScalar",
    "Client",
]
