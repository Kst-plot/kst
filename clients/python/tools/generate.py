#!/usr/bin/env python3
"""Generates pykst's typed layer (src/pykst/_generated.py) from kst's ``describe``.

The schema is checked in as clients/describe.json, so building pykst never
needs kst:

    generate.py                      regenerate _generated.py from describe.json
    generate.py --dump --kst KST     ask a headless KST for describe, write describe.json, regenerate
    generate.py --check [--kst KST]  fail if _generated.py (or, with --kst, describe.json) is stale
"""

from __future__ import annotations

import argparse
import difflib
import json
import keyword
import os
import re
import sys
import textwrap

HERE = os.path.dirname(os.path.abspath(__file__))
PYTHON_DIR = os.path.dirname(HERE)
SCHEMA = os.path.join(os.path.dirname(PYTHON_DIR), "describe.json")
OUTPUT = os.path.join(PYTHON_DIR, "src", "pykst", "_generated.py")


def live_schema(kst: str) -> dict:
    sys.path.insert(0, os.path.join(PYTHON_DIR, "src"))
    import pykst
    with pykst.start(kst=kst, headless=True, keep=False) as k:
        d = k.describe()
    # The schema depends on the protocol, not on kst's version.
    d.pop("kst_version", None)
    return d


def dump(schema: dict) -> str:
    return json.dumps(schema, indent=1, sort_keys=True, ensure_ascii=False) + "\n"


# ---------------------------------------------------------------------------

def pylit(value) -> str:
    """A Python literal for a JSON value, with sorted keys."""
    if isinstance(value, dict):
        return "{" + ", ".join(f"{json.dumps(k)}: {pylit(v)}" for k, v in sorted(value.items())) + "}"
    if isinstance(value, list):
        return "[" + ", ".join(pylit(v) for v in value) + "]"
    return repr(value) if not isinstance(value, str) else json.dumps(value)


def class_name(type_name: str) -> str:
    return "".join(part.capitalize() for part in type_name.split("_"))


def py_name(name: str) -> str:
    return name + "_" if keyword.iskeyword(name) else name


def hint(desc: dict) -> str:
    kind = desc.get("kind")
    base = {
        "bool": "bool", "int": "int", "float": "float", "string": "str", "color": "str",
        "path": "Union[str, os.PathLike]", "range": "Tuple[float, float]",
        "point": "Tuple[float, float]", "size": "Tuple[float, float]", "object": "Dict[str, Any]",
        "image": "Union[str, os.PathLike, bytes]",
    }.get(kind)
    if kind == "enum":
        base = "Literal[" + ", ".join(json.dumps(v) for v in desc.get("values", [])) + "]"
    elif kind == "handle":
        base = f'"{class_name(desc.get("of", "object"))}"'
        if desc.get("or_value"):
            # a plugin's scalar or string input: a number or string will do
            base = f'Union[{base}, {"float" if desc.get("of") == "scalar" else "str"}]'
    elif kind == "list":
        base = f"List[{hint(desc.get('items', {}))}]"
    elif kind == "array":
        base = "ArrayLike"
    if base is None:
        base = "Any"
    return f"Optional[{base}]" if desc.get("nullable") else base


def get_hint(desc: dict, name: str) -> str:
    # what the getter returns: paths come back as str, outputs as objects
    if desc.get("kind") == "path":
        return "str"
    if desc.get("kind") == "handle" and desc.get("or_value"):
        return f'"{class_name(desc.get("of", "object"))}"'
    if desc.get("kind") == "object" and name in ("outputs", "inputs"):
        return 'Dict[str, "KstObject"]'
    if desc.get("kind") == "array":
        return "np.ndarray"
    if desc.get("kind") == "image":
        return "bytes"
    return hint(desc)


def docstring(text: str, indent: str) -> str:
    text = (text or "").replace("\\", "\\\\").replace('"""', '\\"\\"\\"').strip()
    if not text:
        return ""
    lines = []
    for para in text.split("\n"):
        lines += textwrap.wrap(para, 96 - len(indent)) or [""]
    if len(lines) == 1:
        return f'{indent}"""{lines[0]}"""\n'
    return f'{indent}"""' + lines[0] + "\n" + "".join(
        (indent + line if line else "") + "\n" for line in lines[1:]) + f'{indent}"""\n'


TEMPORARY_DOC = ("Owned by this connection: deleted when it closes, never saved; it becomes "
                 "permanent if something permanent uses it (or a plot shows it). Default: False.")
REPLACE_DOC = ("If an object of this type is already named ``name``, set the given properties on it "
               "instead of creating another (for results a script recomputes). Default: False.")


def is_a(types: dict, name: str, ancestor: str) -> bool:
    while name:
        if name == ancestor:
            return True
        name = types.get(name, {}).get("inherits", "")
    return False


def factory_docstring(name: str, t: dict, props: dict, required: list, optional: list, indent: str,
                      temporary: bool = False, replace: bool = True) -> str:
    width = 96 - len(indent)
    lines = textwrap.wrap(python_words(t.get("doc", "")) or f"Creates a {name}.", width)
    lines += ["", "Args:"]
    for p in required + optional:
        d = props[p]
        text = prop_doc(d) or f"{hint(d['type']).strip(chr(34))}."
        if d.get("required"):
            text = "Required. " + text
        lines += textwrap.wrap(f"{py_name(p)}: {text}", width, initial_indent="    ",
                               subsequent_indent="        ")
    if temporary:
        lines += textwrap.wrap(f"temporary: {TEMPORARY_DOC}", width, initial_indent="    ",
                               subsequent_indent="        ")
    if replace:
        lines += textwrap.wrap(f"replace: {REPLACE_DOC}", width, initial_indent="    ",
                               subsequent_indent="        ")
    body = "\n".join(lines).replace("\\", "\\\\").replace('"""', '\\"\\"\\"')
    out = [indent + '"""' + body.split("\n")[0]]
    out += [(indent + line) if line else "" for line in body.split("\n")[1:]]
    return "\n".join(out) + "\n" + indent + '"""\n'


# kst's docs describe JSON values; in Python they are None, True and False.
_JSON_WORDS = re.compile(r"\b(null|true|false)\b")


def python_words(text: str) -> str:
    return _JSON_WORDS.sub(lambda m: {"null": "None", "true": "True", "false": "False"}[m.group(1)], text)


def prop_doc(p: dict) -> str:
    doc = python_words(p.get("doc", ""))
    notes = []
    if p.get("access") == "ro":
        notes.append("Read-only.")
    elif p.get("create_only"):
        notes.append("Set at creation only.")
    if "default" in p:
        notes.append(f"Default: {pylit(p['default'])}.")
    return " ".join([doc] + notes if doc else notes)


def order_types(types: dict) -> list:
    done, out = set(), []

    def visit(name):
        if name in done or name not in types:
            return
        parent = types[name].get("inherits")
        if parent:
            visit(parent)
        done.add(name)
        out.append(name)

    for name in sorted(types):
        visit(name)
    return out


def generate(schema: dict) -> str:
    types = {k: v for k, v in schema["types"].items() if k != "session"}
    names = order_types(types)
    out = []
    w = out.append
    w('"""The typed layer of pykst, generated from kst\'s ``describe``. Do not edit.\n\n')
    w("Regenerate with clients/python/tools/generate.py.\n")
    w('"""\n\n')
    w("# flake8: noqa\n")
    w("from __future__ import annotations\n\n")
    w("import os\n")
    w("from typing import Any, Dict, List, Literal, Optional, Tuple, Union\n\n")
    w("import numpy as np\n")
    w("from numpy.typing import ArrayLike\n\n")
    w("from . import client as _client\n")
    w("from .client import UNSET, KstObject\n\n")
    w(f"PROTOCOL_VERSION = {json.dumps(schema.get('protocol_version', ''))}\n\n")

    for name in names:
        t = types[name]
        parent = t.get("inherits")
        parent_props = set(types[parent]["properties"]) if parent else set()
        parent_methods = set(types[parent]["methods"]) if parent else set()
        base = class_name(parent) if parent else "KstObject"
        w(f"\nclass {class_name(name)}({base}):\n")
        doc = t.get("doc", "")
        if t.get("abstract"):
            doc = (doc + "\n\n" if doc else "") + "Abstract: objects of its subtypes have it."
        w(docstring(python_words(doc), "    "))
        w(f"    _type = {json.dumps(name)}\n")
        order = t.get("property_order") or sorted(t["properties"])
        own = [p for p in order if p not in parent_props or t["properties"][p] != types[parent]["properties"].get(p)]
        schema_items = ", ".join(f"{json.dumps(p)}: {pylit(t['properties'][p]['type'])}"
                                 for p in own)
        w(f"    _schema = {{{schema_items}}}\n")
        for p in own:
            if p == "handle":
                continue   # KstObject.handle, known without asking kst
            d = t["properties"][p]
            attr = py_name(p)
            w("\n    @property\n")
            w(f"    def {attr}(self) -> {get_hint(d['type'], p)}:\n")
            w(docstring(prop_doc(d), "        "))
            w(f"        return self._get({json.dumps(p)})\n")
            if d.get("access") == "rw" and not d.get("create_only"):
                w(f"\n    @{attr}.setter\n")
                w(f"    def {attr}(self, value: {hint(d['type'])}) -> None:\n")
                w(f"        self._set({json.dumps(p)}, value)\n")
        for m in sorted(t["methods"]):
            if m in parent_methods and t["methods"][m] == types[parent]["methods"][m]:
                continue
            md = t["methods"][m]
            args = md.get("args", {})
            required = [a for a in sorted(args) if args[a].get("required")]
            optional = [a for a in sorted(args) if not args[a].get("required")]
            sig = ["self"]
            if args:
                sig.append("*")
            sig += [f"{py_name(a)}: {hint(args[a]['type'])}" for a in required]
            sig += [f"{py_name(a)}: {hint(args[a]['type'])} = UNSET" for a in optional]
            returns = "Any" if md.get("returns") else "None"
            w(f"\n    def {py_name(m)}({', '.join(sig)}) -> {returns}:\n")
            w(docstring(python_words(md.get("doc", "")), "        "))
            call_args = ", ".join(f"{json.dumps(a)}: {py_name(a)}" for a in required + optional)
            ret = "return " if md.get("returns") else ""
            w(f"        {ret}self._call_method({json.dumps(m)}, {{{call_args}}})\n")

    # factories
    w("\n\nclass Client(_client.Client):\n")
    w(docstring("A connection to one kst session, with a method to create each kst type. "
                "Use pykst.connect() or pykst.start().", "    "))
    for name in names:
        t = types[name]
        if t.get("abstract"):
            continue
        props = t["properties"]
        order = t.get("property_order") or sorted(props)
        settable = [p for p in order if props[p].get("access") == "rw"]
        required = [p for p in settable if props[p].get("required")]
        optional = [p for p in settable if not props[p].get("required")]
        # Data sources and view items cannot be temporary (protocol section 10.4).
        temporary = not (is_a(types, name, "data_source") or is_a(types, name, "view_item"))
        sig = ["self", "*"]
        sig += [f"{py_name(p)}: {hint(props[p]['type'])}" for p in required]
        sig += [f"{py_name(p)}: {hint(props[p]['type'])} = UNSET" for p in optional]
        replace = t.get("replace", True)   # false: a legend (protocol section 13.2.2)
        if temporary:
            sig.append("temporary: bool = False")
        if replace:
            sig.append("replace: bool = False")
        cls = class_name(name)
        w(f"\n    def {name}({', '.join(sig)}) -> {cls}:\n")
        w(factory_docstring(name, t, props, required, optional, "        ", temporary, replace))
        call_args = ", ".join(f"{json.dumps(p)}: {py_name(p)}" for p in required + optional)
        extra = "temporary=temporary, " if temporary else ""
        extra += "replace=replace, " if replace else ""
        w(f"        return self.create({json.dumps(name)}, {extra}"
          f"**{{{call_args}}})  # type: ignore[return-value]\n")

    w("\n\nClient._classes = {\n")
    for name in names:
        w(f"    {json.dumps(name)}: {class_name(name)},\n")
    w("}\n\n")
    w("__all__ = [\n")
    for name in names:
        w(f"    {json.dumps(class_name(name))},\n")
    w('    "Client",\n]\n')
    return "".join(out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--schema", default=SCHEMA)
    parser.add_argument("--output", default=OUTPUT)
    parser.add_argument("--kst", help="kst binary, to read the live schema from")
    parser.add_argument("--dump", action="store_true", help="write the live schema to --schema first")
    parser.add_argument("--check", action="store_true", help="only check that the files are current")
    args = parser.parse_args()

    if args.dump:
        if not args.kst:
            parser.error("--dump needs --kst")
        with open(args.schema, "w") as f:
            f.write(dump(live_schema(args.kst)))

    with open(args.schema) as f:
        schema = json.load(f)
    code = generate(schema)

    if args.check:
        stale = False
        if args.kst:
            live = dump(live_schema(args.kst))
            current = dump(schema)
            if live != current:
                stale = True
                sys.stdout.writelines(difflib.unified_diff(current.splitlines(True), live.splitlines(True),
                                                           args.schema, "kst describe"))
        with open(args.output) as f:
            if f.read() != code:
                stale = True
                print(f"{args.output} is out of date")
        if stale:
            print("Run: clients/python/tools/generate.py --dump --kst <build>/bin/kst")
            return 1
        return 0

    with open(args.output, "w") as f:
        f.write(code)
    return 0


if __name__ == "__main__":
    sys.exit(main())
