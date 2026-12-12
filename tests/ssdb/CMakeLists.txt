# SSDB tests: the SSDB plugin against the real database. They need the database and ssdb-synth
# binaries from the Rust workspace (SSDB_WORKSPACE_ROOT), so they are built only with the plugin.

if(TARGET datasource_ssdb)
  # SSDB plugin end to end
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
