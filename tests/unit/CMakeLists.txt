# Unit tests: no datasource plugins loaded from disk and no fixture files (temporary files and
# in-process fake sources are fine). Each runs in well under a second.

foreach(test_name testcsd testcurve testeditablematrix testeqparser testgeneratedmatrix testgeneratedvector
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

# Application settings are read back after a restart (the [%General] bug, fixed 2026-11-28)
kst_add_test(testapplicationsettings
  SOURCES testapplicationsettings.cpp
  LIBS Kst6App
  LABELS unit)

# Session versions and legacy line-width migration remain stable across format upgrades
kst_add_test(testsessionformat
  SOURCES testsessionformat.cpp
  LIBS Kst6Core Kst6Math Qt6::Gui
  LABELS unit)

# Prepared data sources and matrix frame counts, with in-process fake sources (revived 2026-11-29)
foreach(test_name testdatasourcepreparation testmatrixframecount)
  kst_add_test(${test_name}
    SOURCES ${test_name}.cpp
    LIBS Kst6Core
    LABELS unit)
endforeach()

# IPC framing, value encoding, version negotiation and error responses (devel-docs/ipc_protocol.md)
kst_add_test(testipcprotocol
  SOURCES testipcprotocol.cpp
  LIBS Kst6App
  LABELS unit)

# The ring buffer of IPC data sources (devel-docs/ipc_protocol.md, section 11)
kst_add_test(testipcstream
  SOURCES testipcstream.cpp
  LIBS Kst6App
  LABELS unit)

# 1D rail-clustering and span-equalization cleanup layout solver (devel-docs/CLEANUP_LAYOUT_SPEC.md)
kst_add_test(testcleanuplayout
  SOURCES testcleanuplayout.cpp ${PROJECT_SOURCE_DIR}/src/libkstapp/cleanuplayoutsolver.cpp
  LIBS Qt6::Core
  LABELS unit)
target_include_directories(testcleanuplayout PRIVATE ${PROJECT_SOURCE_DIR}/src/libkstapp)

# End-to-end View-level cleanup layout, SharedAxisBoxItem delegation, and undo/redo
kst_add_test(testcleanuplayoutview
  SOURCES testcleanuplayoutview.cpp
  LIBS Kst6App
  LABELS unit)

# Translations compiled into the program (kst_add_translations) and loaded at startup
kst_add_test(testtranslations
  SOURCES testtranslations.cpp
  LIBS Kst6App
  LABELS unit)
kst_add_translations(testtranslations ${PROJECT_SOURCE_DIR}/tests/data/i18n/kst_common_fr.po)

# The sample plugins (templates, built but not installed) still load as plugins
kst_add_test(testsampleplugins
  SOURCES testsampleplugins.cpp
  LIBS Kst6Math
  DEFINITIONS
    KST_SAMPLE_DATAOBJECT_PLUGIN="$<TARGET_FILE:sampleplugin>"
    KST_SAMPLE_DATASOURCE_PLUGIN="$<TARGET_FILE:datasource_sampledatasource>"
  LABELS unit)
add_dependencies(testsampleplugins sampleplugin datasource_sampledatasource)

# A failing basic plugin logs its failure once, not on every update (devel-docs/messages_plan.md)
kst_add_test(testbasicpluginlog
  SOURCES testbasicpluginlog.cpp
  LIBS Kst6Math
  LABELS unit)

# The handbook built from docbook/ (if meinproc was found): Help finds it, and its links resolve
kst_add_test(testhandbook
  SOURCES testhandbook.cpp
  LIBS Kst6App
  LABELS unit)
if(TARGET handbook)
  target_compile_definitions(testhandbook PRIVATE KST_HAVE_HANDBOOK)
  add_dependencies(testhandbook handbook)
endif()
