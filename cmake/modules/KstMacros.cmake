# ***************************************************************************
# *                                                                         *
# *   Copyright : (C) 2026 The University of Toronto                        *
# *   email     : netterfield@astro.utoronto.ca                             *
# *                                                                         *
# *   Copyright : (C) 2010 Peter Kümmel                                     *
# *   email     : syntheticpp@gmx.net                                       *
# *                                                                         *
# *   This program is free software; you can redistribute it and/or modify  *
# *   it under the terms of the GNU General Public License as published by  *
# *   the Free Software Foundation; either version 2 of the License, or     *
# *   (at your option) any later version.                                   *
# *                                                                         *
# ***************************************************************************

macro(kst_init_plugin dir)
	if(APPLE AND NOT CMAKE_GENERATOR STREQUAL Xcode)
		set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${kst_build_dir}/bin/${kst_binary_name}.app/Contents/plugins)
	else()
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${CMAKE_INSTALL_LIBDIR}/kst)
        set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${CMAKE_INSTALL_LIBDIR}/kst)
	endif()
	include_directories(${CMAKE_BINARY_DIR}/${dir})
	include_directories(${CMAKE_BINARY_DIR}/cmake/${dir})
	set(kst_plugin_dir ${dir})
	set(kst_plugin_prefix ${ARGN})
endmacro()

function(kst_add_plugin folder name)
    cmake_parse_arguments(ARG "" "" "LINK_LIBRARIES" ${ARGN})

	message("Building plugin ${folder}/${name}")
    set(_name ${kst_plugin_prefix}${folder}_${name})
    string(REPLACE . _  _name ${_name})
    string(REPLACE / _  _name ${_name})
    string(REPLACE __ _ _name ${_name})
    string(REPLACE __ _ _name ${_name})

    set(_folder ${folder}/${name})
    file(GLOB _sources     ${_folder}/*.c)
    file(GLOB _sources_cpp ${_folder}/*.cpp)
    file(GLOB _headers     ${_folder}/*.h)
    file(GLOB _ui_files    ${_folder}/*.ui)

    add_library(${_name} MODULE ${_sources} ${_sources_cpp} ${_headers} ${_ui_files})
    
    target_include_directories(${_name} PRIVATE ${CMAKE_SOURCE_DIR}/src/libkst)
    
    target_link_libraries(${_name} PUBLIC
        Kst6Core
        Kst6Math
        Kst6Widgets
        Qt6::Concurrent
        ${ARG_LINK_LIBRARIES}
    )
    
    # Set RPATH so plugins can find private libraries
    set_target_properties(${_name} PROPERTIES
        INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/kst"
    )
    
    # Install the plugin
    if(NOT APPLE)
        install(TARGETS ${_name} LIBRARY DESTINATION ${kst_install_plugins})
    endif()
endfunction()
