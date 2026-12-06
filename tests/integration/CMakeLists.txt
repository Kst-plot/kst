# Integration tests: real datasource plugins reading real files (fixtures in the source tree).
# A test skips only when its plugin was not built (optional dependency); a missing fixture fails.

foreach(test_name testdatasource testdatamatrix)
  kst_add_test(${test_name}
    SOURCES ${test_name}.cpp ${test_name}.h
    LIBS Kst6Core Kst6Math
    DEFINITIONS KST_SRC_DIR=${PROJECT_SOURCE_DIR}
    LABELS integration)
endforeach()
