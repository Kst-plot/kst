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
