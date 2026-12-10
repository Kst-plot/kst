# Sphinx configuration for the pykst documentation.
#
# Build:  sphinx-build -W -b html docs docs/_build/html   (from clients/python)

import os
import sys

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src")))

import pykst  # noqa: E402

project = "pykst"
author = "The kst developers"
copyright = "2026, The kst developers"
release = pykst.__version__
version = ".".join(release.split(".")[:2])

extensions = [
    "sphinx.ext.autodoc",
    "sphinx.ext.napoleon",     # the docstrings use Google style (Args:)
    "sphinx.ext.viewcode",
]

autodoc_member_order = "bysource"
autodoc_typehints = "description"
autodoc_typehints_description_target = "documented"
autodoc_default_options = {"members": True, "show-inheritance": True}
napoleon_google_docstring = True
napoleon_numpy_docstring = False

exclude_patterns = ["_build"]


# Napoleon reads the first line of a property's docstring as "type: description",
# so "Number of values, at least 2. Default: 100." became a type of "Number of
# values, at least 2. Default" (whose words newer Sphinx tries to cross-reference)
# and lost the 100.  The types come from the annotations; keep these docstrings
# as written.
_UNPARSED = {"property", "attribute", "data"}
_original_docstrings = {}


def _save_docstring(app, what, name, obj, options, lines):
    if what in _UNPARSED:
        _original_docstrings[name] = list(lines)


def _restore_docstring(app, what, name, obj, options, lines):
    if what in _UNPARSED and name in _original_docstrings:
        lines[:] = _original_docstrings.pop(name)


def setup(app):
    # Napoleon's handler runs at the default priority, 500.
    app.connect("autodoc-process-docstring", _save_docstring, priority=400)
    app.connect("autodoc-process-docstring", _restore_docstring, priority=600)
html_theme = "alabaster"
html_title = f"pykst {release}"
