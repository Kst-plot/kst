# SSDB tests: the SSDB plugin against the real database. They need the database and ssdb-synth
# binaries from the Rust workspace (SSDB_WORKSPACE_ROOT), which are built here too, so they are
# built only with the plugin. Without the workspace (or with SSDB_WORKSPACE_ROOT empty) none of
# this is built and nothing needs cargo.

if(TARGET datasource_ssdb)
  # The database and ssdb-synth programs the tests run, built from the same workspace as the
  # plugin, so the tests never run old or missing programs. cargo decides what is out of date:
  # this runs on every build and does nothing when they are current. Only with a workspace
  # that has them (the plugin is built only when the workspace is found and cargo is present);
  # without them the SSDB tests skip.
  if(EXISTS ${SSDB_WORKSPACE_ROOT}/database/Cargo.toml AND
     EXISTS ${SSDB_WORKSPACE_ROOT}/ssdb-synth/Cargo.toml)
    add_custom_target(ssdb_test_programs
      COMMAND ${CARGO_EXECUTABLE} build --release -p database -p ssdb-synth
      WORKING_DIRECTORY ${SSDB_WORKSPACE_ROOT}
      BYPRODUCTS ${SSDB_WORKSPACE_ROOT}/target/release/database
                 ${SSDB_WORKSPACE_ROOT}/target/release/ssdb-synth
      COMMENT "Building the SSDB database and ssdb-synth programs for the SSDB tests"
      VERBATIM)
    set(SSDB_TEST_PROGRAMS ssdb_test_programs)
  else()
    message(STATUS "SSDB tests: no database/ssdb-synth in ${SSDB_WORKSPACE_ROOT}; they will skip")
    set(SSDB_TEST_PROGRAMS "")
  endif()

  # SSDB plugin end to end
  kst_add_test(testssdbsource
    SOURCES testssdbsource.cpp
    LIBS Kst6Core Qt6::Network
    DEFINITIONS SSDB_BIN_DIR="${SSDB_WORKSPACE_ROOT}/target/release"
    LABELS ssdb)
  add_dependencies(testssdbsource datasource_ssdb ${SSDB_TEST_PROGRAMS})

  # The data wizard and legacy dialogs with SSDB addresses (runs the real database on an empty store)
  kst_add_test(testwizardssdb
    SOURCES testwizardssdb.cpp
    LIBS Kst6App Qt6::Network
    DEFINITIONS SSDB_BIN_DIR="${SSDB_WORKSPACE_ROOT}/target/release"
    LABELS ssdb
    TIMEOUT 60)
  add_dependencies(testwizardssdb datasource_ssdb datasource_ascii ${SSDB_TEST_PROGRAMS})
endif()
