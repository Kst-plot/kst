#!/bin/bash
# Runs kstrs's tests (clients/rust) against $KST_BINARY. Skips (exit 77) when cargo cannot get
# kstrs's dependencies without the network, as in CI images and package builds.
# Usage: run_kstrs_tests.sh <cargo> <clients/rust directory>
cargo=$1
cd "$2" || exit 1
if ! "$cargo" fetch --offline --quiet >/dev/null 2>&1; then
  echo "kstrs: dependencies are not in cargo's cache and the network is not used: skipped"
  exit 77
fi
exec "$cargo" test --offline --quiet
