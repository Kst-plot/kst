#!/usr/bin/env python3
"""Builds pykst's manual (docs/) as HTML, treating warnings as errors.

Usage: build_docs.py [OUTPUT_DIR]   (default docs/_build/html)

Exits 77 (skipped, for ctest) when Sphinx is not installed.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DOCS = os.path.join(HERE, "..", "docs")

try:
    from sphinx.cmd.build import build_main
except ImportError:
    print("Sphinx is not installed: skipped")
    sys.exit(77)

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(DOCS, "_build", "html")
sys.exit(build_main(["-W", "--keep-going", "-q", "-b", "html", DOCS, out]))
