#!/usr/bin/env python3
"""Checks whether KST_DATASOURCE_IID must be bumped (devel-docs/launchpad.md, step 2).

A datasource plugin built for an older kst is only safe to load if the classes it
uses are unchanged as compiled. This compares libkst's headers in the working tree
with those of the last release, as clang++ and g++ see them:

  - class layouts: size, bases, and the offset and type of every member;
  - virtual function tables;
  - functions: a removed one, or one with other parameters, no longer resolves;
  - enum values.

It looks at the libkst headers that the plugins in src/datasources include,
directly or indirectly. It is strict: it reports every such change, whether or not a
given plugin depends on it. It can't see changes in what a function does, or in inline
code and macros.

Usage: tools/check-datasource-abi.py [OLD_REF] [--build DIR] [-v]
  OLD_REF      what to compare with; default: the last kst release tag
  --build DIR  a configured build of this checkout, for the compiler flags;
               default: build
  -v           list the changes in full

Exits 0 if the IID is right, 1 if it must be bumped, 2 if the check could not be done.
Needs clang++ (any clang++-N will do) and g++.
"""

import argparse
import glob
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IID = re.compile(r'^#define KST_DATASOURCE_IID "[^"]*/(\d+)"', re.M)


def die(message):
    print("error: " + message, file=sys.stderr)
    sys.exit(2)


def run(cmd, **kw):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, **kw)
    if r.returncode:
        die("%s failed:\n%s" % (" ".join(cmd[:4]), r.stderr[-3000:]))
    return r.stdout


def find_clang():
    if shutil.which("clang++"):
        return "clang++"
    found = [p for p in glob.glob("/usr/bin/clang++-*") if re.search(r"-\d+$", p)]
    if not found:
        die("no clang++ found (apt install clang)")
    return max(found, key=lambda p: int(p.rsplit("-", 1)[1]))


def compile_flags(build):
    """The -I, -isystem, -D and -std flags a datasource plugin is compiled with."""
    path = os.path.join(build, "compile_commands.json")
    if not os.path.exists(path):
        die("%s not found: configure a build first (tests/prepush.sh makes build/)" % path)
    with open(path) as f:
        commands = json.load(f)
    source = os.path.join(ROOT, "src", "datasources", "ascii") + os.sep
    entry = next((c for c in commands if c["file"].startswith(source)), None)
    if entry is None:
        die("no compile command for %s in %s" % (source, path))
    args = entry.get("arguments") or shlex.split(entry["command"])
    flags = []
    i = 1
    while i < len(args):
        a = args[i]
        if a in ("-I", "-isystem", "-D"):
            flags += [a, args[i + 1]]
            i += 1
        elif a.startswith(("-I", "-D", "-std=")):
            flags.append(a)
        i += 1
    return flags


def direct_headers(tree):
    """The libkst headers that the datasource plugins include by name."""
    libkst = os.path.join(tree, "src", "libkst")
    names = set()
    for folder, _, files in os.walk(os.path.join(tree, "src", "datasources")):
        for name in files:
            if name.endswith((".h", ".cpp")):
                with open(os.path.join(folder, name), errors="replace") as f:
                    names.update(re.findall(r'^\s*#\s*include\s*[<"]([^>"/]+\.h)[>"]', f.read(), re.M))
    return {n for n in names if os.path.exists(os.path.join(libkst, n))}


def layouts(text):
    """{class: [layout lines]} for Kst classes, from clang's -fdump-record-layouts."""
    out = {}
    for block in text.split("*** Dumping AST Record Layout\n")[1:]:
        lines = []
        for line in block.splitlines():
            if "|" not in line:
                break
            # Unnamed classes are called after their file and line.
            lines.append(re.sub(r"\((unnamed|anonymous|lambda)( \w+)? at [^)]*\)", r"(\1)", line.rstrip()))
        if lines:
            m = re.match(r"\s*0 \| (?:class|struct|union) (.*?)(?: \(empty\))?$", lines[0])
            if m and m.group(1).startswith("Kst::"):
                out[m.group(1)] = lines
    return out


def vtables(text):
    """{class: [function names, by slot]} for Kst classes, from g++'s -fdump-lang-class."""
    out = {}
    for m in re.finditer(r"^Vtable for (Kst::.*)\n(?:.*\n)(?:.*entries\n)?((?:\d+ .*\n)+)", text, re.M):
        # Only the function's name: which class overrides it does not matter to a plugin.
        # Offsets and thunks follow from the layout, which is compared anyway.
        names = [re.sub(r"\(int \(\*\)\(\.\.\.\)\)", "", l).split()[-1].split("::")[-1]
                 for l in m.group(2).splitlines()]
        out[m.group(1)] = [n for n in names if not re.match(r"-?\d+$|0x|_ZTh|_ZTv|_ZTI|\(|&", n)]
    return out


def own_members(lines):
    """A class's bases and members, without offsets or what is inside them."""
    return [m.group(1) for m in (re.match(r"[\s\d:-]*\|   (\S.*)$", l) for l in lines[1:]) if m]


def json_documents(text):
    decoder = json.JSONDecoder()
    at = text.find("{")
    while at >= 0:
        doc, end = decoder.raw_decode(text, at)
        yield doc
        at = text.find("{", end)


def walk(node, scope, functions, enums, access=None):
    kind = node.get("kind")
    name = node.get("name", "")
    if kind in ("FunctionDecl", "CXXMethodDecl", "CXXConstructorDecl", "CXXDestructorDecl", "CXXConversionDecl"):
        # Plugins can't call private functions; deleted and implicit ones have no symbol.
        if ("mangledName" in node and access != "private" and not node.get("isImplicit")
                and not node.get("explicitlyDeleted")):
            functions[node["mangledName"]] = "%s::%s  %s" % (scope, name, node["type"]["qualType"])
        return
    if kind == "EnumDecl":
        value, values = -1, {}
        for c in node.get("inner", []):
            if c.get("kind") == "EnumConstantDecl":
                explicit = next((e["value"] for e in c.get("inner", []) if "value" in e), None)
                value = int(explicit) if explicit is not None else value + 1
                values[c["name"]] = value
        for k, v in values.items():
            enums["%s::%s%s" % (scope, name + "::" if name else "", k)] = v
        return
    if kind in ("NamespaceDecl", "CXXRecordDecl", "LinkageSpecDecl"):
        inner = scope + "::" + name if scope and name else (name or scope)
        access = {"class": "private"}.get(node.get("tagUsed")) if kind == "CXXRecordDecl" else None
        for child in node.get("inner", []):
            if child.get("kind") == "AccessSpecDecl":
                access = child.get("access")
            else:
                walk(child, inner, functions, enums, access)


class Abi:
    """What a plugin sees of libkst in one source tree."""

    def __init__(self, tree, headers, flags, clang, work):
        libkst = os.path.join(tree, "src", "libkst")
        with open(os.path.join(libkst, "dataplugin.h")) as f:
            m = IID.search(f.read())
        if not m:
            die("KST_DATASOURCE_IID not found in %s/dataplugin.h" % libkst)
        self.iid = int(m.group(1))

        os.makedirs(work)
        tu = os.path.join(work, "headers.cpp")
        with open(tu, "w") as f:
            f.writelines('#include "%s"\n' % h for h in sorted(headers) if os.path.exists(os.path.join(libkst, h)))
        # The same flags, with this tree's sources. Generated headers stay the build's.
        src = os.path.join(ROOT, "src")
        flags = [re.sub(r"^(-I)?%s(?=/|$)" % re.escape(src),
                        lambda m: (m.group(1) or "") + os.path.join(tree, "src"), a) for a in flags]
        base = flags + ["-I" + libkst, "-w", "-fsyntax-only", tu]

        deps = run(["g++"] + flags + ["-I" + libkst, "-w", "-MM", tu])
        self.headers = {os.path.relpath(p, tree) for p in re.split(r"[\s\\]+", deps)
                        if p.startswith(os.path.join(tree, "src") + os.sep)}
        self.layouts = layouts(run([clang, "-Xclang", "-fdump-record-layouts-complete"] + base))
        self.functions, self.enums = {}, {}
        for doc in json_documents(run([clang, "-Xclang", "-ast-dump=json", "-Xclang", "-ast-dump-filter=Kst"] + base)):
            if doc.get("kind") == "NamespaceDecl" and doc.get("name") == "Kst":
                walk(doc, "", self.functions, self.enums)
        run(["g++", "-fdump-lang-class=" + os.path.join(work, "classes")] + base)
        with open(os.path.join(work, "classes")) as f:
            self.vtables = vtables(f.read())
        # If a compiler's output changed form, finding nothing must not look like "no change".
        for what in ("layouts", "vtables"):
            if "Kst::DataSource" not in getattr(self, what):
                die("could not read the %s of Kst::DataSource in %s" % (what, tree))
        if not any("Kst::DataSource::" in f for f in self.functions.values()) or not self.enums:
            die("could not read the functions and enums in %s" % tree)


def compare(old, new):
    """[(title, [details])]: what breaks a plugin built for old."""
    out = []
    moved = []      # classes that changed only because a base or member did
    for name in sorted(old.layouts):
        a, b = old.layouts[name], new.layouts.get(name)
        if b is None:
            out.append(("%s: class removed" % name, []))
        elif a != b:
            ma, mb = own_members(a), own_members(b)
            if ma == mb:
                moved.append(name)
            else:
                out.append(("%s: members changed" % name,
                            ["- " + m for m in ma if m not in mb] + ["+ " + m for m in mb if m not in ma]
                            or ["(reordered)"]))
    if moved:
        out.append(("%d class(es) with another size or offsets as a result" % len(moved), moved))
    virtuals = {}   # the same change in a class and those derived from it: once
    for name in sorted(old.vtables):
        a, b = old.vtables[name], new.vtables.get(name)
        # A pure virtual slot has no name, and may get an implementation.
        if b is None or (len(a) == len(b) and all(x == y or "__cxa_pure_virtual" in (x, y) for x, y in zip(a, b))):
            continue
        change = tuple(["- " + n for n in a if n not in b] + ["+ " + n for n in b if n not in a] or ["(reordered)"])
        virtuals.setdefault(change, []).append(name)
    for change, names in virtuals.items():
        out.append(("virtual functions changed in " + ", ".join(names), list(change)))
    gone = sorted(old.functions[f] for f in old.functions if f not in new.functions)
    if gone:
        out.append(("%d function(s) removed, or with other parameters" % len(gone), ["- " + g for g in gone]))
    values = ["- %s: %s, now %s" % (k, v, new.enums.get(k, "gone"))
             for k, v in sorted(old.enums.items()) if new.enums.get(k) != v]
    if values:
        out.append(("%d enum value(s) changed or removed" % len(values), values))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("old_ref", nargs="?")
    ap.add_argument("--build", default=os.path.join(ROOT, "build"))
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()

    git = ["git", "-C", ROOT]
    # The clients' tags can be on the same commit as a kst release.
    ref = args.old_ref or run(git + ["describe", "--tags", "--abbrev=0", "--exclude", "pykst-v*",
                                     "--exclude", "kstrs-v*"]).strip()
    run(git + ["rev-parse", "--verify", ref + "^{commit}"])
    clang, flags = find_clang(), compile_flags(os.path.abspath(args.build))

    with tempfile.TemporaryDirectory(prefix="kst-abi-") as tmp:
        tree = os.path.join(tmp, "old")
        os.mkdir(tree)
        archive = os.path.join(tmp, "old.tar")
        run(git + ["archive", "-o", archive, ref, "src"])
        run(["tar", "-xf", archive, "-C", tree])
        headers = direct_headers(tree) | direct_headers(ROOT)
        with ThreadPoolExecutor(2) as pool:
            old, new = pool.map(lambda t: Abi(t[0], headers, flags, clang, os.path.join(tmp, t[1])),
                                [(tree, "a"), (ROOT, "b")])
        changed = [h for h in sorted(old.headers | new.headers)
                   if subprocess.run(["cmp", "-s", os.path.join(tree, h), os.path.join(ROOT, h)]).returncode]

    print("Comparing the working tree with %s: %d libkst headers used by datasource plugins, %d changed."
          % (ref, len(new.headers), len(changed)))
    breaks = compare(old, new)
    if breaks:
        print("\nChanges that break plugins built for %s:" % ref)
        for title, details in breaks:
            print("  " + title)
            shown = details if args.verbose else details[:12]
            for d in shown:
                print("      " + d)
            if len(shown) < len(details):
                print("      ... %d more (-v shows all)" % (len(details) - len(shown)))
    elif changed:
        print("None of the changes affects compiled plugins. The changed headers, if you want to look")
        print("(inline code and macros are not compared):")
        for h in changed:
            print("  " + h)

    print("\nKST_DATASOURCE_IID: /%d in %s, /%d now." % (old.iid, ref, new.iid))
    if breaks and new.iid <= old.iid:
        print("BUMP IT to /%d in src/libkst/dataplugin.h, and \"Provides: kst-datasource-abi-%d\" in" % (old.iid + 1, old.iid + 1))
        print("debian/control on UBUNTU-NOBLE.")
        return 1
    if breaks:
        print("OK: already bumped. debian/control on UBUNTU-NOBLE must provide kst-datasource-abi-%d." % new.iid)
    elif new.iid != old.iid:
        print("OK, though nothing found here needed the bump.")
    else:
        print("OK: no bump needed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
