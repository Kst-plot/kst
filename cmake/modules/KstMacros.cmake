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

# kst_add_plugin(<folder> <name> [NO_INSTALL] [LINK_LIBRARIES libs...])
# NO_INSTALL is for the sample plugins: they are built so they keep compiling, but go to
# ${CMAKE_BINARY_DIR}/samples, where kst doesn't look for plugins, and aren't installed.
function(kst_add_plugin folder name)
    cmake_parse_arguments(ARG "NO_INSTALL" "" "LINK_LIBRARIES" ${ARGN})

	message("Building plugin ${folder}/${name}")
    set(_name ${kst_plugin_prefix}${folder}_${name})
    string(REPLACE . _  _name ${_name})
    string(REPLACE / _  _name ${_name})
    string(REPLACE __ _ _name ${_name})
    string(REPLACE __ _ _name ${_name})
    string(REGEX REPLACE "^_" "" _name ${_name})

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
    
    if(ARG_NO_INSTALL)
        set_target_properties(${_name} PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/samples)
        return()
    endif()

    # Install the plugin
    if(NOT APPLE)
        install(TARGETS ${_name} LIBRARY DESTINATION ${kst_install_plugins})
    endif()
endfunction()


# Compile .po translations (kst_common_<lang>.po, from KDE's translation system) with lrelease
# and embed them in `target` as :/i18n/kst_common_<lang>.qm, where Kst::installTranslations()
# looks for them. Call it from the directory that creates `target`.
function(kst_add_translations target)
	if(NOT TARGET Qt6::lrelease)
		message(WARNING "lrelease (qt6-l10n-tools) not found: ${target} gets no translations")
		return()
	endif()
	set(_qm_files)
	foreach(_po ${ARGN})
		get_filename_component(_base ${_po} NAME_WE)
		set(_qm ${CMAKE_CURRENT_BINARY_DIR}/i18n/${_base}.qm)
		add_custom_command(OUTPUT ${_qm}
			COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/i18n
			COMMAND Qt6::lrelease -silent ${_po} -qm ${_qm}
			DEPENDS ${_po}
			VERBATIM)
		list(APPEND _qm_files ${_qm})
	endforeach()
	if(_qm_files)
		qt_add_resources(${target} ${target}_translations
			PREFIX /i18n
			BASE ${CMAKE_CURRENT_BINARY_DIR}/i18n
			FILES ${_qm_files})
	endif()
endfunction()
