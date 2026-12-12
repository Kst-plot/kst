# Kst test cleanup and strategy plan

How to run and write tests now is in `testing.md`; this file records how the suite got there.

Status (2026-12-05): steps 1-8 done (7: KDE CI to be confirmed by its first pipeline). 25 tests (18 unit, 5 integration, 2 ssdb),
all passing in `build/` and in `build-asan/` (ASAN+UBSan, with the known leaks in `tests/lsan.supp`).
- Steps 1-2 (commit 70ef67f7): `kst_add_test()` helper; `tests/common/`; `tests/unit/` with the 8
  revived legacy tests; labels. `core/testplotnanhandling.cpp` removed (dead end: it tested NaN
  guards that were never committed).
- Step 3 (commits c7501230 fixes, 3f4d7ddd tests): the other 6 legacy tests revived; see
  "Step 3 results" below.
- Step 4: the ASCII tests are unit tests (they need no plugin or file), `tests/unit/testasciiatof`
  and `testasciifilebuffer`, compiling `kst_atof.cpp` / `asciifilebuffer.cpp` + `asciifiledata.cpp`
  in. testasciifilebuffer passed as is, once its misspelled `initTestcase` (never run) and the
  Qt 5 `qCompare` specialisation were fixed. testasciiatof expected NaN for unparsable times
  but predates the NaN mode (2e85c2ee, 2013; the default gives 0): it now sets NaN mode, and has
  the nan/inf/previous-mode checks. Found and fixed: a field with no digits that is not
  nan/inf (`-`, `+`, `.`, `-abc`) read as +-0 in every mode; now the empty value, so a `-`
  placeholder honours "Interpret empty value as" (the branch is off the path of real numbers).
  (Commits 55e38422 fix, 971a944e tests.)
- Step 5: `tests/` now has only the target layout (section 2). `core/` and `regressions/` split
  by tier: unit gains testapplicationsettings, testsessionformat, testdatasourcepreparation,
  testmatrixframecount (no plugins from disk); integration gains testdatavectorstreaming,
  testshortnames (load real plugins); `ssdb/` holds the 2 SSDB tests. Fixtures in `tests/data/`
  (`fitstable_testcase/` kept though unused, then removed with its plugin on 2026-12-11; `matlab.kst` in
  `data/sessions/` for step 6). Generators in `tools/` with a README; all four build
  (`replay.c` needed `<sys/time.h>`). Deleted: `kstcontrol/` (README.kstScript updated),
  `realloc/`, `main.cpp`, `HOWTO`, `regressions/` (the old SSDB tests and its CMake). Kept
  `common/ksttest.h`: 3 unit tests use it. (Commit 7a24756d.)
- Step 6: `integration/testsessionroundtrip` runs the whole application offscreen (as
  testwizardssdb does). Each session in `tests/data/sessions/` (README there) is opened as File >
  Open does, saved, reopened, saved and reopened: no logged errors, no text outside attributes in
  the saved file, the same objects (type, name, key properties) and view items, and a second save
  identical to the first (numbers to 12 digits: plots in a shared axis box settle by a rounding
  step on the first reload, then stay put). Each fixture also has content checks (counts, values,
  line-width migration, short-name references, image pixels). Fixtures: `example-2.0.kst` (the
  Debian example, Kst 2.0, data restored from history), `matlab-2.0.kst`, `v2.0.9.kst` (made
  with Kst 3.2.0 for the test: every kind of line width, short-name references in an equation
  and a label, plugin, spectrogram, annotations, shared axis box), and `current-2.1.0.kst` written by
  `integration/writesession` (a Kst command line to a session; how to regenerate it is in the
  README). Sessions before 2.0.9 renumber scalar short names once on their first save (vectors
  gain iMin/iMax); accepted, decided 2026-12-05; the test allows exactly that.
  Found and fixed:
  - Data sources whose plugin writes a child element (ASCII's `<properties>`) lost
    `initialDSNum`/`initialXNum`/`initialTNum` and, since 2026-12-03, `slaveShortNames`: they
    were written after the child, so as text (64ed0273, 2016). Now written before `save()`.
  - Matlab source: strings read past matio's buffer (not NUL-terminated; ASAN); every
    variable's info leaked (~330 KB per file opened: the loop freed only the last, null).
  - Source List plugin: probing a binary file passed lines containing NUL to `QFile::exists`
    ("Broken filename passed to function").

## 1. Current situation (survey of 2026-12-05)

`tests/` has 71 files of five different kinds.

### 1.1 The suite that runs: `tests/core/`
Built with `-DKST_BUILD_TESTS=ON`, run with `ctest`. 8 tests, all pass (~19 s total).

| Test | Covers |
|---|---|
| testdatavectorstreaming | streaming / growing DataVector |
| testshortnames | short names stay unique when sessions load |
| testsessionformat | session versions, line-width migration |
| testapplicationsettings | settings survive a restart |
| testdatasourcepreparation, testmatrixframecount | built from `tests/regressions/` by `tests/core/CMakeLists.txt` |
| testssdbsource, testwizardssdb | need SSDB Rust binaries, run a real database |

Problems:
- `core/testplotnanhandling.cpp` (committed 2026-12-03) is **never built**. The binary in `build/bin` is stale and no longer links (`undefined symbol CurveAppearance::setLineWidth(int)`).
- Each test repeats the same CMake lines (output dir, `QT_QPA_PLATFORM=offscreen`).
- `TestNextColor` is defined separately in 3 tests, plus `regressions/testnextcolor.h`.
- Fast tests and SSDB tests are mixed; no labels to select them.
- No CI (`.github/` holds only a prompts folder).

### 1.2 Original 2007-2010 QTest unit tests: `tests/*.cpp|h` (14 files)
`tests/CMakeLists.txt` uses `ecm_add_tests` (the project does not use ECM) and is not included by anything. Built in a scratch project against current libraries:

| Result | Tests |
|---|---|
| Build and pass (8) | testcsd, testeqparser, testgeneratedmatrix, testgeneratedvector, testobjectstore, testpsd, testscalar, testvector |
| Build, fail (3) | testhistogram, testmatrix, testeditablematrix |
| Do not compile (3) | testdatasource, testdatamatrix, testlabelparser |

Failures (probably stale expectations, to be verified in step 3):
- testhistogram: `changeRange` now updates `max()` immediately (expected 0.0, got 10).
- testmatrix: `setValue` now succeeds on a zeroed 3x3 matrix (test expects failure).
- testeditablematrix: `minValueNoSpike()` returns `1e300` where 0.0 is expected. May be a real edge case.

Compile failures: old `DataVector::change` / `DataMatrix::change` signatures, `Label::parse` needs more arguments, `QString::null`.

Leftovers: `main.cpp`, `ksttest.h` (used only by testgeneratedvector, testpsd, testvector), `HOWTO` (Qt 4.3 links).

### 1.3 `tests/regressions/`
CMakeLists is commented out.
- `testwizardssdb.cpp` is superseded by `core/testwizardssdb.cpp`.
- `testssdbmatrix.cpp` stubs the old SSDB C API, obsolete after the rewrite.
- `testdatasourcepreparation.cpp`, `testmatrixframecount.cpp`, `testnextcolor.h` are still used (from `core/`).

### 1.4 `tests/datasources/ascii/`
`asciiatoftest`, `asciifilebuffertest` test classes that still exist in `src/datasources/ascii/`. Their CMake uses the old `kst_init` macros and nothing includes it.

### 1.5 Not tests
- Manual data generators (useful): `dirfile_maker/`, `dirfile_replay/`, `datagenerator.pl`, `datasources/ascii/asciifilegenerator.cpp`.
- Data fixtures with no references in code: `dirfile_testcase/`, `fitsimage_testcase/`, `fitstable_testcase/`, `matlab.kst`.
- Dead: `kstcontrol/` (Qt4 qmake GUI for kstScript, replaced by the IPC rewrite), `realloc/` (2012 Windows allocation test).

## 2. Target layout

```
tests/
  CMakeLists.txt      kst_add_test() helper, labels
  common/             shared helpers: TestNextColor, fixture paths, SSDB launcher
  unit/               no plugins, no files, < 1 s each        label: unit
  integration/        plugins + files from tests/data          label: integration
  ssdb/               needs Rust binaries; QSKIP if absent     label: ssdb
  data/               fixtures (dirfile, fits, sample sessions)
tools/                dirfile_maker, replay, datagenerator, asciifilegenerator (manual, not ctest)
```

## 3. Steps

Each step is its own commit. Suggested model per step in brackets.

1. **Quick wins** [Sonnet]
   - Register `testplotnanhandling` in `tests/core/CMakeLists.txt`; check it builds and passes.
   - Add `kst_add_test(name SOURCES ... LIBS ... LABELS ...)` helper that sets the output dir, `QT_QPA_PLATFORM=offscreen`, and `add_test`. Convert existing tests to it.
   - Move `TestNextColor` into `tests/common/`.
2. **Revive the 8 passing legacy tests** into `unit/` [Sonnet]: testcsd, testeqparser, testgeneratedmatrix, testgeneratedvector, testobjectstore, testpsd, testscalar, testvector. They already compile with `KST_USE_QTEST_MAIN` and `KST_SRC_DIR`; link `Kst6Core Kst6Math Qt6::Test`. Migrate `ksttest.h` into `common/` (or drop it if unnecessary).
3. **Triage the other 6** [Opus: each needs a bug-vs-stale decision]
   - testhistogram, testmatrix: update expectations after confirming current behaviour is intended.
   - testeditablematrix: decide whether `1e300` from `minValueNoSpike()` is a real bug.
   - testlabelparser: port to the new `Label::parse` signature (pure code, worth testing).
   - testdatasource, testdatamatrix: rewrite as small integration tests using ASCII/dirfile fixtures, or drop.
4. **Revive the ASCII tests** as integration tests [Sonnet]: asciiatoftest, asciifilebuffertest, with plain CMake instead of `kst_init`.
5. **Delete and move** [Sonnet]
   - Delete: `kstcontrol/`, `realloc/`, `main.cpp`, `HOWTO`, old `tests/CMakeLists.txt`, `ksttest.h` once unused, `regressions/` (after moving the 2 live tests and `testnextcolor.h`), commented-out test blocks in the top-level `CMakeLists.txt`.
   - Move to `tools/`: `dirfile_maker`, `dirfile_replay`, `datagenerator.pl`, `asciifilegenerator.cpp`. Add a short README.
   - Move fixtures to `tests/data/`; use them from the integration tests or delete the unused ones.
   - Move SSDB tests to `tests/ssdb/`.
6. **Session round-trip tier** [Opus: design work]
   Keep a few `.kst` files from different session versions in `tests/data/sessions/`. Each is loaded, saved, reloaded, and checked (object counts, names, key properties). This is probably the highest-value new test given the recent line-width and short-name changes.
7. **CI** (decided 2026-12-05): what KDE GitLab can run, it runs; the rest is a local release
   step. All developers push to invent.kde.org (GitHub is only the mirror Launchpad imports), so
   its CI sees every change.
   - KDE GitLab: `.kde-ci.yml` sets `-DKST_BUILD_TESTS=ON`; unit and integration tests run on
     every push and merge request, and `require-passing-tests-on: ['@all']` fails the pipeline
     on a failing test. Integration tests whose optional plugin is missing from KDE's image skip.
   - Locally before each release (`devel-docs/launchpad.md`, "Tests before a release"): the
     whole suite in the ASAN+UBSan build, including the SSDB tests, checking the output for
     `runtime error` and `SKIP`.
   - Launchpad: no tests. `KST_BUILD_TESTS` stays OFF by default (comment in `CMakeLists.txt`).
     Optional extra lock: an empty `override_dh_auto_test:` in `debian/rules` on UBUNTU-NOBLE.
8. **Policy**
   - Every bug fix gets a regression test in the right tier (unit, integration, ssdb; a session
     problem gets a fixture in `tests/data/sessions`).
   - Tests must pass on invent.kde.org before merging, and in the local ASAN build before a
     release.
   - pyKst demos become scripted end-to-end tests after the IPC rewrite (see `ipc_plan.md`), not before.

## 4. Step 3 results

Stale expectations (updated, with the history that made them stale):
- testhistogram: `GeneratedVector::changeRange` sets min/max at once (since at least 2011).
- testmatrix: `Matrix::change()` allocates, so `setValue` works at once.
- testlabelparser: `x^y^z` nests as `x^{y^{z}}` since 26cadcd4 (2011); it used to be a parse error.
- testdatasource / testdatamatrix: ASCII columns are `"Column N"`; default comment character is
  `#` only (a752c8f4, 2011); `dataInfo("")` is no longer whole-file info; from a given start, skip
  reads are not aligned (520c4f32, 2013); counting from the end, the window ends at the last
  complete skip block (015c6f92, 2026); FITS images are also vectors, and the matrix uses the
  file's WCS unless the scale is overridden (2026).
- The tests used `DataSource::internalUpdate()` (a no-op since the update-loop rewrite) and bare
  `loadSource()` (updates disabled); they now use `internalDataSourceUpdate()` and
  `findOrLoadSource()`, as the app does.
- QImage tests read `src/images/kst.png`, the app icon, redrawn in 2016; they now generate their
  own image (`tests/common/testimage.h`).

Real bugs found and fixed:
- `Matrix::calcNoSpikeRange()`: min/max taken over the NaN pixels only (6ec4b5d0, 2015), so a 0%
  "smart threshold" in the image dialog gave +-1e300.
- Editable/generated matrices, data matrix scale overrides, generated vectors: doubles saved to
  session files with 6 significant digits (`QString::number(x)`), e.g. xmin 1234567.125 came
  back as 1234570. Now `'g', 17`, as DataVector already did.
- QImage source: INDEX missing from the vector list since bd1b5fe8 (2010), though `read()`
  supports it: the data wizard defaulted x to GRAY for images, `kst image.png -y GRAY` (x defaults
  to INDEX) drew empty curves, and INDEX vectors on images stayed empty. (The plugin's static
  `fieldList()`, which does list INDEX, is dead code: `fieldListForSource()` has no callers.)
- ASCII source: comment lines never recognised when counting columns (Qt 6 port aed67c17, 2025:
  `anchoredPattern` vs the line's trailing newline), giving phantom "Column N" fields.
- ASCII source: explicit special values. Before: `nan`, `-nan`, `+nan`, `-inf` and `+inf` read
  as 0 or -0 (Kst's own parser, `KST_USE_KST_ATOF`, is used on every platform), only unsigned `inf`
  worked, and in fixed-width columns `inf` read as 0 too. Now `nan`/`inf`/`infinity`, any case,
  signed or not, read as NaN/+-inf in every column mode and whatever "Interpret empty value as"
  says; that setting applies to empty or unparsable fields only. A NaN does not become the
  "previous" value; an inf does. The check (`LexicalCast::specialValue`) is cold and runs only
  for fields without digits: no measurable cost to parsing numbers (benchmarked).
- ASCII source: with no time format set, an unparsable field (`abc`) in whitespace/custom columns
  went to `LexicalCast::fromTime()`, which "parsed" it with an empty format as 0, so "Interpret
  empty value as NaN/previous" was ignored for it. `_timeFormatLength` was also uninitialised and
  never reset.
- ASCII source, all GCC builds: "Interpret empty value as: previous" was compiled out and hidden in
  the dialog. `src/datasources/CMakeLists.txt` defined `KST_NO_THREAD_LOCAL` when
  `NOT GCC_VERSION VERSION_GREATER 4.2`, and `GCC_VERSION` is never set. Guard removed (it was for
  GCC <= 4.2); Clang and MSVC builds always had the option.
- ASCII source: each destroyed source leaked its open QFile and 16 KB buffer.

Test infrastructure added: `tests/integration/` (label `integration`); `tests/common/testimage.h`,
`testsettings.h` (tests no longer read or write the user's `~/.config/kst`); `tests/lsan.supp`;
integration tests fail (not skip) when a fixture is missing, and skip only when a plugin was not
built.

## 5. Open decisions

- `KST_BUILD_TESTS` stays, OFF by default, rather than the standard `BUILD_TESTING` +
  `include(CTest)`, which defaults to ON and would make packaging builds (the Launchpad PPA)
  build and run the tests. Decided 2026-12-05.
- Rendering tests: image comparison is brittle across fonts and platforms. Proposal: only "renders without NaN warnings" smoke tests, like `testplotnanhandling`.
- Explicit `nan`/`inf` in ASCII files keep their meaning regardless of the "Interpret empty
  value as" setting (step 3). Decided 2026-12-05.
- The "previous" option now appears in the ASCII dialog on Linux (see step 3 results).
- Sessions saved as 2.0 renumber their scalar short names once when first saved by current Kst
  (step 6): accepted 2026-12-05 rather than marking such files so their vectors never get
  iMin/iMax. A stored reference to a scalar by short name is repaired by descriptive name only
  when that name is unique.

## 6. Known bugs found, not fixed

- Equation parser leaks the nodes it built when a parse fails (no `%destructor` in
  `src/libkstmath/eparse.y`; the grammar is untyped, so this needs typing it). Suppressed in
  `tests/lsan.supp`.
- libkstmath saves some doubles with 6 significant digits too: histogram min/max
  (`histogram.cpp`), PSD/CSD sample rate (`psd.cpp`, `csd.cpp`). Same fix as in libkst; a session
  round-trip test (step 6) would catch the rest.
- `Matrix::calcNoSpikeRange()` samples `size_t(rand() * (NS-1) / RAND_MAX)`, which almost never
  picks the last pixel. Negligible for real images.
- ASCII "previous" mode keeps the previous value in a thread-local, and multithreaded parsing
  splits the file into chunks read in worker threads, so an empty field at the start of a chunk
  may repeat a value from that worker's last read rather than the row above. Not checked.
- `testwizardssdb` and `testapplicationsettings` still isolate settings by hand; they could use
  `tests/common/testsettings.h`.

## 7. Notes for whoever picks this up

- Build dir: `build/` (Release, `KST_BUILD_TESTS=ON`); `build-asan/` for ASAN+UBSan. Run `ninja && ctest` in either. UBSan only prints (`runtime error`), it does not fail a test: grep the verbose output.
- Plugins are found relative to the executable, so tests that load datasource plugins must run with output in `${CMAKE_BINARY_DIR}/bin`.
- A scratch project that builds the legacy tests against the built libraries (include dirs: `tests`, `build`, `src/libkst`, `build/src/libkst`, `src/libkstmath`, `build/src/libkstmath`; defs `KST_USE_QTEST_MAIN`, `KST_SRC_DIR`; link `libKst6Core.so`, `libKst6Math.so`, Qt6 Test/Widgets/Xml/Network) worked without changes for 11 of the 14 legacy tests.
