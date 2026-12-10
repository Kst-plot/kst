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
html_theme = "alabaster"
html_title = f"pykst {release}"
