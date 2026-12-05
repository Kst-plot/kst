# Tests written against the current code base. (To be sorted into unit/ and ssdb/ later; see
# devel-docs/test_plan.md.)

# DataVector with growing and streaming sources. Plugins are found relative to the executable.
kst_add_test(testdatavectorstreaming
  SOURCES testdatavectorstreaming.cpp
  LIBS Kst6Core
  LABELS unit)

# Application settings are read back after a restart (the [%General] bug, fixed 2026-11-28)
kst_add_test(testapplicationsettings
  SOURCES testapplicationsettings.cpp
  LIBS Kst6App
  LABELS unit)

# Short names stay unique, and references find their objects, when old session files are loaded
# after a data source changed its automatic primitives (the duplicate X574 bug, 2026-12-03)
kst_add_test(testshortnames
  SOURCES testshortnames.cpp
  LIBS Kst6Core
  LABELS unit)

# Prepared data sources and matrix frame counts (revived 2026-11-29; sources still in regressions/)
foreach(test_name testdatasourcepreparation testmatrixframecount)
  kst_add_test(${test_name}
    SOURCES ../regressions/${test_name}.cpp
    LIBS Kst6Core
    LABELS unit)
endforeach()

# Session versions and legacy line-width migration remain stable across format upgrades.
kst_add_test(testsessionformat
  SOURCES testsessionformat.cpp
  LIBS Kst6Core Kst6Math Qt6::Gui
  LABELS unit)

if(TARGET datasource_ssdb)
  # SSDB plugin end to end (needs the database and ssdb-synth binaries from the Rust workspace)
  kst_add_test(testssdbsource
    SOURCES testssdbsource.cpp
    LIBS Kst6Core Qt6::Network
    DEFINITIONS SSDB_BIN_DIR="${SSDB_WORKSPACE_ROOT}/target/release"
    LABELS ssdb)
  add_dependencies(testssdbsource datasource_ssdb)

  # The data wizard and legacy dialogs with SSDB addresses (runs the real database on an empty store)
  kst_add_test(testwizardssdb
    SOURCES testwizardssdb.cpp
    LIBS Kst6App Qt6::Network
    DEFINITIONS SSDB_BIN_DIR="${SSDB_WORKSPACE_ROOT}/target/release"
    LABELS ssdb
    TIMEOUT 60)
  add_dependencies(testwizardssdb datasource_ssdb datasource_ascii)
endif()
