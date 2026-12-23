#!/bin/bash
# Builds kst's debs (kst, kst-doc, python3-pykst) from a checkout of the
# UBUNTU-NOBLE branch in a podman container of an Ubuntu series, runs lintian,
# then installs them in a fresh container and tests them:
#   - pykst's tests with the system python3 and /usr/bin/kst;
#   - clients/check_packages.sh (the PyPI and crates.io packages, with that
#     series' Python and cargo; needs the network).
# Nothing is pushed or uploaded. It passed only if the last line says
# "tests passed"; a failure is reported and exits nonzero.
#
# Usage: tools/check-debs-in-podman.sh SERIES [TREE] [OUT_DIR]
#   SERIES   noble, resolute, ...
#   TREE     a checkout of UBUNTU-NOBLE (with debian/); default: .
#   OUT_DIR  default: /tmp/kst-debs-SERIES; gets the debs, build.log, test.log
#
# If the newest debian/changelog entry is older than kst's version, a
# throwaway entry 3.3.0~test1 is put in the copy that is built (the checkout
# is not changed), so that python3-pykst's "kst (>= 3.3.0~)" is satisfied.
# See devel-docs/releasing_clients.md.
set -euo pipefail

if [ "${1:-}" = "--inside-build" ]; then
    export DEBIAN_FRONTEND=noninteractive
    # Ubuntu container images leave out /usr/share/doc; kst needs kdoctools'
    # CSS from there to build the handbook (Launchpad has it).
    rm -f /etc/dpkg/dpkg.cfg.d/excludes
    apt-get update -q
    apt-get install -y -q --no-install-recommends devscripts equivs lintian build-essential fakeroot
    cd /work/src
    mk-build-deps -i -r -t 'apt-get -y -q --no-install-recommends' debian/control
    dpkg-buildpackage -b -us -uc -j"$(nproc)"
    cd /work
    echo "==== lintian"
    lintian --pedantic -I *.deb
    exit 0
fi

if [ "${1:-}" = "--inside-test" ]; then
    export DEBIAN_FRONTEND=noninteractive
    rm -f /etc/dpkg/dpkg.cfg.d/excludes
    apt-get update -q
    apt-get install -y -q /work/kst_*.deb /work/kst-doc_*.deb /work/python3-pykst_*.deb
    python3 -c 'import pykst, sys; print("system pykst", pykst.__version__, "at", pykst.__file__, "python", sys.version.split()[0])'
    # The tests from the source, without src/, so they import the installed pykst.
    mkdir /tmp/t && cp -r /work/src/clients/python/tests /work/src/clients/python/examples /tmp/t/
    (cd /tmp/t && python3 -m unittest discover -s tests)
    apt-get install -y -q --no-install-recommends python3-venv python3-pip cargo ca-certificates
    cp -r /work/src/clients /tmp/clients
    /tmp/clients/check_packages.sh /tmp/out /usr/bin/kst
    exit 0
fi

series=${1:?usage: $0 SERIES [TREE] [OUT_DIR]}
tree=$(realpath "${2:-.}")
out=$(realpath -m "${3:-/tmp/kst-debs-$series}")
script=$(realpath "$0")
[ -f "$tree/debian/control" ] || { echo "$tree has no debian/control (use a checkout of UBUNTU-NOBLE)"; exit 1; }

rm -rf "$out"
mkdir -p "$out/src"
(cd "$tree" && git ls-files -co --exclude-standard -z | xargs -0 cp --parents -t "$out/src")

version=$(sed -n '1s/^kst (\([^)]*\)).*/\1/p' "$out/src/debian/changelog")
if dpkg --compare-versions "$version" lt 3.3.0~; then
    { printf 'kst (3.3.0~test1) %s; urgency=medium\n\n  * Local test build.\n\n -- Test <test@example.invalid>  %s\n\n' \
          "$series" "$(date -R)"
      cat "$out/src/debian/changelog"; } > "$out/changelog.new"
    mv "$out/changelog.new" "$out/src/debian/changelog"
    echo "changelog: $version is older than 3.3.0, built as 3.3.0~test1"
fi

# Runs a step of this script in a container, into a log; on failure, says so,
# shows what failed and stops.
run_step() {    # NAME LOG STEP
    podman run --rm -v "$out:/work" -v "$script:/check.sh:ro" "ubuntu:$series" \
        bash /check.sh "$3" > "$2" 2>&1 && return
    echo
    echo "== $series: $1 FAILED. Failures in $2:"
    grep -n -E '^(FAIL|ERROR): |FAILED|panicked at|(^|[ :])error[: ]' "$2" | tail -20 || true
    echo "== The end of $2:"
    tail -25 "$2"
    echo "== $series: $1 FAILED"
    exit 1
}

echo "== building in ubuntu:$series (log: $out/build.log)"
run_step "building the debs" "$out/build.log" --inside-build
ls -l "$out"/*.deb
echo "== lintian"
sed -n '/^==== lintian$/,$p' "$out/build.log" | grep -E '^[EWIPNX]: ' || echo "(no tags)"

echo "== testing in a fresh ubuntu:$series (log: $out/test.log)"
run_step "testing the debs" "$out/test.log" --inside-test
grep -E '^system pykst|^Ran |^OK|^FAILED|^== |^test result' "$out/test.log"
echo "== $series: debs built, lintian run, tests passed"
