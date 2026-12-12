# The handbook (docbook/kst), as HTML that kst's Help menu opens without network access.
#
# meinproc (KDE's DocBook processor, from kdoctools) turns it into one page per section, using
# KDE's web stylesheet: the default one links its CSS as help:/ URLs, which only KHelpCenter can
# open. The pages link ../common/ for KDE's stylesheet and logo, so the layout is
#     ${KST_HANDBOOK_DIR}/html/*.html, *.png
#     ${KST_HANDBOOK_DIR}/common/
# in the build tree (so build/bin/kst finds it) and installed (KST_HANDBOOK_DIR is set in the
# top CMakeLists.txt; share/doc/kst/handbook by default). Kst::handbookUrl() looks for it and
# falls back to the web copy. Without meinproc there is no local handbook.
#
# docbook/kst/doMakeHtml builds the same pages for kst-plot.kde.org.

find_program(KST_MEINPROC NAMES meinproc6 meinproc5 DOC "KDE's DocBook processor (kdoctools)")
option(KST_HANDBOOK "Build the handbook as HTML and install it (needs meinproc)" ON)

if(NOT KST_HANDBOOK)
	message(STATUS "Handbook: off (KST_HANDBOOK)")
	return()
endif()
if(NOT KST_MEINPROC)
	message(STATUS "Handbook: meinproc (kdoctools) not found, Help opens the web copy")
	return()
endif()

# meinproc6 belongs to kdoctools6, whose files are under <prefix>/share/kf6 and
# <prefix>/share/doc/HTML/en/kdoctools6-common; the same for 5.
get_filename_component(_name ${KST_MEINPROC} NAME)
string(REGEX MATCH "[0-9]+$" _kf ${_name})
get_filename_component(_prefix ${KST_MEINPROC} DIRECTORY)
get_filename_component(_prefix ${_prefix} DIRECTORY)
set(_stylesheet ${_prefix}/share/kf${_kf}/kdoctools/customization/kde-web.xsl)
set(_common ${_prefix}/share/doc/HTML/en/kdoctools${_kf}-common)
foreach(_f ${_stylesheet} ${_common}/kde-default.css)
	if(NOT EXISTS ${_f})
		message(STATUS "Handbook: ${_f} not found, Help opens the web copy")
		return()
	endif()
endforeach()

set(_src ${CMAKE_CURRENT_SOURCE_DIR}/kst)
set(_out ${CMAKE_BINARY_DIR}/${KST_HANDBOOK_DIR})
file(GLOB _docbook CONFIGURE_DEPENDS ${_src}/*.docbook)
file(GLOB _images CONFIGURE_DEPENDS ${_src}/*.png)

add_custom_command(OUTPUT ${_out}/html/index.html
	COMMAND ${CMAKE_COMMAND} -E rm -rf ${_out}
	COMMAND ${CMAKE_COMMAND} -E make_directory ${_out}/html ${_out}/common
	# meinproc writes the pages into the current directory
	COMMAND ${CMAKE_COMMAND} -E chdir ${_out}/html ${KST_MEINPROC} --stylesheet ${_stylesheet} ${_src}/index.docbook
	COMMAND ${CMAKE_COMMAND} -E copy ${_images} ${_src}/gyrodata.dat.gz ${_common}/fdl-license.html ${_out}/html
	COMMAND ${CMAKE_COMMAND} -E copy ${_common}/kde-default.css
		${_common}/part_of_the_kde_family_horizontal_190.png ${_out}/common
	DEPENDS ${_docbook} ${_images} ${_src}/gyrodata.dat.gz
	COMMENT "Building the handbook with ${_name}"
	VERBATIM)
add_custom_target(handbook ALL DEPENDS ${_out}/html/index.html)

install(DIRECTORY ${_out}/ DESTINATION ${KST_HANDBOOK_DIR})
message(STATUS "Handbook: built with ${_name}, installed in ${KST_HANDBOOK_DIR}")
