# Testing Kst

How Kst is tested, how to run the tests, and the rules for adding new ones. (How the suite came
to be, and the decisions behind it, are in `test_plan.md`.)

## The tests

All tests are Qt Test programs under `tests/`, registered with CTest. Each belongs to one tier,
which is also its CTest label:

| Tier | Directory | What it may use | Speed |
|---|---|---|---|
| `unit` | `tests/unit/` | Kst libraries only: no datasource plugins loaded from disk, no fixture files (temporary files and fake in-process sources are fine) | well under a second each |
| `integration` | `tests/integration/` | real datasource plugins reading real files from `tests/data/`, or the whole application running offscreen | a few seconds in all |
| `ssdb` | `tests/ssdb/` | the SSDB plugin against the real database binaries from the Rust workspace | about 15 s |

The session round-trip test (`integration/testsessionroundtrip`) deserves a mention. It opens
each session file in `tests/data/sessions/`, saves it, reopens it and saves it again, and checks
that nothing changed along the way. The sessions come from different Kst versions (2.0, 2.0.9,
current), so this is what catches format and migration regressions. That directory's
`README.md` explains how to add a session.

Other directories:

- `tests/common/`: helpers shared by tests (see "Writing a test").
- `tests/data/`: fixture files (dirfile, FITS image, sessions and their data).
- `tools/`: data generators for manual testing (growing dirfiles and ASCII files). They are not
  built by CMake and not run by CTest; see `tools/README.md`.

## Running the tests

The tests are built only when asked for:

    cmake -S . -B build -G Ninja -DKST_BUILD_TESTS=ON
    cmake --build build
    cd build && ctest

Useful variants:

    ctest -L unit                   # one tier
    ctest -R testsessionroundtrip   # one test
    ctest --output-on-failure       # show the failing test's output
    QT_QPA_PLATFORM=offscreen bin/testdatasource -v2   # run one directly, with Qt Test's options

CTest runs every test with the offscreen Qt platform (set it yourself when running a test
directly). No test touches your own Kst settings: each redirects them to a temporary directory.

**SSDB tests** are built only when the SSDB plugin is, which needs the Rust workspace next to
kst (`../ss/cmd-tlm`) and cargo. The build then also makes the programs they run, `database`
and `ssdb-synth` (`cargo build --release -p database -p ssdb-synth` in the workspace, at every
build; cargo does nothing when they are current). Without the workspace, or with
`-DSSDB_WORKSPACE_ROOT=` (empty), none of this is built and the SSDB tests don't exist.

**Sanitizer build.** `build-asan/` is a second build with AddressSanitizer and UBSan, which
`tests/prepush.sh` (below) configures when it is missing (see the script for the flags). It catches memory errors and leaks. Two
things there don't fail a test, so check the output for them:

    ctest -V 2>&1 | grep -E "runtime error|SKIP"

Known leaks that are not ours to fix, or not yet fixed, are suppressed in `tests/lsan.supp`,
each entry with its reason.

**Before a push: `tests/prepush.sh`.** It runs both of the above in one go: it builds `build/`
and runs the whole suite (as CI does), then builds `build-asan/` and runs it again under the
sanitizers. It also does the two checks by hand for you: UBSan `runtime error` lines fail the
run, and skipped tests are listed. It creates either build if missing, logs to
`<build>/prepush-*.log`, ends with a summary, and exits nonzero if anything failed.

    tests/prepush.sh                              # everything: about 1-2 minutes after a small change
    tests/prepush.sh --skip-asan                  # just the normal build and tests
    tests/prepush.sh --repeat 20 -R testipcserver # one test, up to 20 times, to catch flaky failures
    tests/prepush.sh --latest-sphinx              # also build pykst's manual with the newest Sphinx

Use it because CI finds bugs that pass here. A use-after-free often only crashes with another
compiler or Qt, and CI's are newer (openSUSE Tumbleweed). Under ASan the same bug fails at once,
on any machine. Use `--repeat` on new tests and on tests of threads or processes, which can
fail one run in twenty. Use `--latest-sphinx` after changing pykst's docstrings or manual,
because CI's Sphinx warns about things an older one accepts.

## Where the tests run

- **invent.kde.org (KDE GitLab CI)** runs the tests on every push and merge request:
  `.kde-ci.yml` builds with `KST_BUILD_TESTS=ON`, and a failing test fails the pipeline. Its
  build image may lack optional libraries; tests that need a plugin it doesn't have skip.
- **Before a push**, `tests/prepush.sh` (above) runs the suite in both builds.
- **Before a release**, `tests/prepush.sh --latest-sphinx` with the SSDB workspace present, and
  no skipped tests in its summary (`launchpad.md`, "Tests before a release").
- **The Launchpad PPA never runs tests.** That is why `KST_BUILD_TESTS` is OFF by default. Don't
  switch to CMake's standard `BUILD_TESTING`, which defaults to ON.

## Rules

1. **Every bug fix comes with a test** that fails without the fix, in the lowest tier that can
   show the bug. A bug in loading or saving sessions gets a session fixture in
   `tests/data/sessions/` if the existing ones don't show it.
2. **Tests must pass** on invent.kde.org before merging, and in the sanitizer build before a
   release.
3. **Skip only for an optional dependency**, such as a datasource plugin that wasn't built or the
   SSDB binaries. A missing fixture or any other unexpected condition is a failure.
4. **No user state.** Tests must not read or write the user's settings or files: use the
   settings helper and temporary directories. Fixture paths come from `KST_SRC_DIR`, never from
   the current directory.
5. **Fixtures are small and shareable.** Data goes in `tests/data/`. Check that it holds nothing
   private (home paths, names, server names), and say where it came from in a README.
6. **Fix a leak or suppress it with a reason.** A new sanitizer report is either fixed or added
   to `tests/lsan.supp` with a comment saying what leaks and why it is not fixed.

## Writing a test

Add the test to the `CMakeLists.txt` of its tier with `kst_add_test()`, defined in
`tests/CMakeLists.txt`:

    kst_add_test(testsomething
      SOURCES testsomething.cpp
      LIBS Kst6Core Kst6Math
      LABELS unit)

It also accepts `DEFINITIONS` (for example `KST_SRC_DIR=${PROJECT_SOURCE_DIR}`, for tests that
read fixtures) and `TIMEOUT`. The helper puts the executable in `build/bin`, where datasource
plugins are found. It sets the offscreen platform and passes the leak suppressions.

Helpers in `tests/common/`:

- `testnextcolor.h`: a `NextColor` instance, which code that creates curves or data sources
  needs.
- `testsettings.h`: `isolateTestSettings(dir)` redirects Kst's and the plugins' settings to a
  temporary directory.
- `testimage.h`: writes a 32×32 PNG with known pixel values, for image and matrix tests.
- `ksttest.h`: `QCOMPARE` of a double against NaN.

Good examples to start from: `unit/testasciiatof.cpp` (small, data-driven), and
`integration/testdatasource.cpp` (plugins, fixtures, settings). For a test that runs the whole
application, see `integration/testsessionroundtrip.cpp`.
