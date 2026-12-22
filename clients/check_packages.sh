#!/bin/bash
# Builds what would be uploaded, checks it, and tests it as a user gets it:
#   - pykst's sdist and wheel (python -m build, twine check --strict);
#   - kstrs's crate (cargo package, which builds the packed crate).
# With a kst binary, it then installs the wheel in a fresh venv and runs the
# sdist's tests against the installed pykst (not the source tree), and runs the
# tests in the packed crate, both against that kst (headless).
#
# Usage: clients/check_packages.sh OUT_DIR [KST_BINARY]
#
# OUT_DIR gets dist/ (the files to upload) and scratch directories. Needs
# python3 with venv, cargo, and the network (build, twine and numpy from PyPI;
# serde_json from crates.io). Uploads nothing. devel-docs/releasing_clients.md
# says when to run it.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
out=$(realpath -m "$1")
kst=${2:-}
[ -n "$kst" ] && kst=$(realpath "$kst")

mkdir -p "$out"
rm -rf "$out/dist" "$out/venv" "$out/pykst-test" "$out/kstrs-test"

echo "== pykst: sdist and wheel"
python3 -m venv "$out/venv"
"$out/venv/bin/pip" install -q --upgrade pip build twine
"$out/venv/bin/python" -m build --outdir "$out/dist" "$here/python"
"$out/venv/bin/python" -m twine check --strict "$out/dist"/*

echo "== kstrs: crate"
# --allow-dirty: this checks uncommitted work too; cargo publish itself refuses it.
(cd "$here/rust" && CARGO_TARGET_DIR="$out/target" cargo package --allow-dirty)
version=$(sed -n 's/^version = "\(.*\)"$/\1/p' "$here/rust/Cargo.toml" | head -n 1)
cp "$out/target/package/kstrs-$version.crate" "$out/dist/"
ls -l "$out/dist"

if [ -z "$kst" ]; then
    echo "No kst given: packages built and checked, not tested."
    exit 0
fi

echo "== pykst: the wheel in a fresh venv, the sdist's tests, kst $kst"
"$out/venv/bin/pip" install -q "$out"/dist/pykst-*.whl
mkdir -p "$out/pykst-test"
tar -xzf "$out"/dist/pykst-*.tar.gz -C "$out/pykst-test" --strip-components=1
rm -rf "$out/pykst-test/src"      # so the tests import the installed pykst
(cd "$out/pykst-test" &&
 "$out/venv/bin/python" -c 'import pykst, sys; print("pykst", pykst.__version__, "from", pykst.__file__); sys.exit(not pykst.__file__.startswith(sys.prefix))' &&
 PATH="$out/venv/bin:$PATH" KST_BINARY="$kst" "$out/venv/bin/python" -m unittest discover -s tests)
# (The venv first on PATH, as when activated: session scripts run "python3".)

echo "== kstrs: the packed crate's tests, kst $kst"
mkdir -p "$out/kstrs-test"
tar -xzf "$out/dist/kstrs-$version.crate" -C "$out/kstrs-test" --strip-components=1
(cd "$out/kstrs-test" && KST_BINARY="$kst" CARGO_TARGET_DIR="$out/target" cargo test)

echo "== all packages built, checked and tested"
