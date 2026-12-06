# Unit tests: no datasource plugins, no data files. Each runs in well under a second.
# (Revived from the original 2007-2010 test suite.)

foreach(test_name testcsd testeditablematrix testeqparser testgeneratedmatrix testgeneratedvector
                  testhistogram testlabelparser testmatrix testobjectstore
                  testpsd testscalar testvector)
  kst_add_test(${test_name}
    SOURCES ${test_name}.cpp ${test_name}.h
    LIBS Kst6Core Kst6Math
    LABELS unit)
endforeach()

# The ASCII datasource's parser and file buffer, compiled in from the plugin's sources.
set(ascii_dir ${PROJECT_SOURCE_DIR}/src/datasources/ascii)
kst_add_test(testasciiatof
  SOURCES testasciiatof.cpp ${ascii_dir}/kst_atof.cpp
  LIBS Kst6Core
  DEFINITIONS KST_USE_KST_ATOF
  LABELS unit)
kst_add_test(testasciifilebuffer
  SOURCES testasciifilebuffer.cpp ${ascii_dir}/asciifilebuffer.cpp ${ascii_dir}/asciifiledata.cpp
  LIBS Kst6Core
  DEFINITIONS KST_SMALL_PRREALLOC
  LABELS unit)
foreach(test_name testasciiatof testasciifilebuffer)
  target_include_directories(${test_name} PRIVATE ${ascii_dir})
endforeach()
