# Kst test cleanup and strategy plan

Status: steps 1 and 2 done 2026-12-05 (uncommitted at time of writing); steps 3-8 open.
Done: `kst_add_test()` helper in `tests/CMakeLists.txt`; `tests/common/` (testnextcolor.h, ksttest.h);
`tests/unit/` with the 8 revived legacy tests; labels `unit` / `ssdb`; 16 tests pass.
`core/testplotnanhandling.cpp` was removed (dead end: it tested NaN guards that were never committed).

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
7. **CI** [Sonnet]
   GitHub Actions: build on Ubuntu, `ctest -L "unit|integration"`. Add an ASAN job (a `build-asan` config already exists locally). SSDB tests stay local unless the Rust workspace is easy to build in CI.
8. **Policy**
   - Every bug fix gets a regression test in the right tier.
   - pyKst demos become scripted end-to-end tests after the IPC rewrite (see `ipc_plan.md`), not before.

## 4. Open decisions

- Should `KST_BUILD_TESTS` default to ON, or switch to the standard `BUILD_TESTING` + `include(CTest)`?
- Rendering tests: image comparison is brittle across fonts and platforms. Proposal: only "renders without NaN warnings" smoke tests, like `testplotnanhandling`.
- Is `1e300` from `minValueNoSpike()` a bug? (Step 3.)

## 5. Notes for whoever picks this up

- Build dir: `build/` (Release, `KST_BUILD_TESTS=ON`); `build-asan/` for ASAN. Run `ninja && ctest` in `build/`.
- Plugins are found relative to the executable, so tests that load datasource plugins must run with output in `${CMAKE_BINARY_DIR}/bin`.
- A scratch project that builds the legacy tests against the built libraries (include dirs: `tests`, `build`, `src/libkst`, `build/src/libkst`, `src/libkstmath`, `build/src/libkstmath`; defs `KST_USE_QTEST_MAIN`, `KST_SRC_DIR`; link `libKst6Core.so`, `libKst6Math.so`, Qt6 Test/Widgets/Xml/Network) worked without changes for 11 of the 14 legacy tests.
