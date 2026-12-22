#!/usr/bin/env bash
# Runs the tests to run before a push: the whole suite in the normal build (as
# invent.kde.org's CI does) and again under AddressSanitizer and UBSan, which
# catch memory errors that only crash sometimes. See devel-docs/testing.md.
#
# Usage: tests/prepush.sh [options]      (from anywhere in the checkout)
#
#   --repeat N        run each test up to N times in the normal build, stopping a
#                     test at its first failure: finds tests that fail only sometimes
#   -R REGEX          only the tests whose names match (both builds)
#   --skip-normal     no normal build or tests
#   --skip-asan       no sanitizer build or tests
#   --latest-sphinx   also build pykst's manual with the newest Sphinx from PyPI, in
#                     a venv under build/ (CI's Sphinx is newer than a distro's)
#   -j N              parallel jobs for building and testing (default: half the CPUs)
#
# Builds:  build/       the normal build (created if missing)
#          build-asan/  the sanitizer build (created if missing; see launchpad.md)
# Logs go to <build>/prepush-*.log. Exits nonzero if anything failed.

set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
NORMAL="$ROOT/build"
ASAN="$ROOT/build-asan"
JOBS=$(( $(nproc) / 2 )); (( JOBS < 1 )) && JOBS=1
REPEAT=1
REGEX=""
DO_NORMAL=1
DO_ASAN=1
LATEST_SPHINX=0

while (( $# )); do
  case "$1" in
    --repeat)        REPEAT=$2; shift 2 ;;
    -R)              REGEX=$2; shift 2 ;;
    --skip-normal)   DO_NORMAL=0; shift ;;
    --skip-asan)     DO_ASAN=0; shift ;;
    --latest-sphinx) LATEST_SPHINX=1; shift ;;
    -j)              JOBS=$2; shift 2 ;;
    -h|--help)       sed -n '2,20p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *)               echo "unknown option: $1 (see --help)" >&2; exit 2 ;;
  esac
done

SAN_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
SAN_LINK="-fsanitize=address,undefined"
STAMP=$(date +%Y%m%d-%H%M%S)
RESULTS=()
FAILED=0

say()    { printf '\n\033[1m== %s\033[0m\n' "$*"; }
pass()   { RESULTS+=("PASS  $*"); }
fail()   { RESULTS+=("FAIL  $*"); FAILED=1; }
warn()   { RESULTS+=("CHECK $*"); }

ctest_args=(--output-on-failure -j "$JOBS")
[[ -n $REGEX ]] && ctest_args+=(-R "$REGEX")

# ---- Normal build
if (( DO_NORMAL )); then
  say "Normal build ($NORMAL)"
  if [[ ! -f $NORMAL/CMakeCache.txt ]]; then
    cmake -S "$ROOT" -B "$NORMAL" -G Ninja -DCMAKE_BUILD_TYPE=Release -DKST_BUILD_TESTS=ON || exit 1
  fi
  if cmake --build "$NORMAL" -j "$JOBS"; then
    pass "normal build"
    log="$NORMAL/prepush-$STAMP.log"
    args=("${ctest_args[@]}")
    (( REPEAT > 1 )) && args+=(--repeat "until-fail:$REPEAT")
    say "Normal tests (x$REPEAT) -> $log"
    if (cd "$NORMAL" && ctest "${args[@]}" 2>&1 | tee "$log"); then
      pass "normal tests (each up to $REPEAT time(s))"
    else
      fail "normal tests: see $log"
    fi
  else
    fail "normal build"
  fi
fi

# ---- Sanitizer build
if (( DO_ASAN )); then
  say "Sanitizer build ($ASAN)"
  if [[ ! -f $ASAN/CMakeCache.txt ]]; then
    cmake -S "$ROOT" -B "$ASAN" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DKST_BUILD_TESTS=ON \
      -DCMAKE_C_FLAGS="$SAN_FLAGS" -DCMAKE_CXX_FLAGS="$SAN_FLAGS" \
      -DCMAKE_EXE_LINKER_FLAGS="$SAN_LINK" -DCMAKE_SHARED_LINKER_FLAGS="$SAN_LINK" \
      -DCMAKE_MODULE_LINKER_FLAGS="$SAN_LINK" || exit 1
  fi
  if nice cmake --build "$ASAN" -j "$JOBS"; then
    pass "sanitizer build"
    log="$ASAN/prepush-$STAMP.log"
    say "Sanitizer tests -> $log"
    # -V: UBSan's 'runtime error' lines and Qt Test's SKIPs are in passing tests' output too.
    if (cd "$ASAN" && ctest -V "${ctest_args[@]}" > "$log" 2>&1); then
      pass "sanitizer tests"
    else
      fail "sanitizer tests: see $log"
      grep -E "^[0-9]+/[0-9]+ Test +#.*(Failed|Exception|Timeout)" "$log" | sed 's/^/    /'
    fi
    grep -E "ERROR: (Address|Leak)Sanitizer" "$log" | sort | uniq -c | sed 's/^/    /'
    ub=$(grep -c "runtime error" "$log")
    if (( ub > 0 )); then
      fail "UBSan: $ub 'runtime error' line(s) in $log"
      grep "runtime error" "$log" | sort | uniq -c | head -20 | sed 's/^/    /'
    fi
    skips=$(grep -E "^[0-9]+: SKIP|\*\*\*Skipped" "$log" | sort -u)
    if [[ -n $skips ]]; then
      warn "skipped tests (missing tools or binaries?):"
      RESULTS+=("$(sed 's/^/      /' <<<"$skips")")
    fi
  else
    fail "sanitizer build"
  fi
fi

# ---- pykst's manual with the newest Sphinx
if (( LATEST_SPHINX )); then
  venv="$NORMAL/sphinx-venv"
  say "pykst docs with the newest Sphinx ($venv)"
  if [[ ! -x $venv/bin/python ]]; then
    python3 -m venv "$venv" || { fail "making $venv"; venv=""; }
  fi
  # NumPy because conf.py imports pykst (as clients/python/docs/requirements.txt says).
  if [[ -n $venv ]] && "$venv/bin/pip" install -q --upgrade sphinx numpy; then
    ver=$("$venv/bin/python" -c 'import sphinx; print(sphinx.__version__)')
    if (cd "$ROOT/clients/python" && "$venv/bin/python" tools/build_docs.py "$NORMAL/clients-python-docs-latest"); then
      pass "pykst docs, Sphinx $ver"
    else
      fail "pykst docs, Sphinx $ver"
    fi
  else
    fail "installing Sphinx in $venv"
  fi
fi

say "Summary"
printf '  %s\n' "${RESULTS[@]}"
exit $FAILED
