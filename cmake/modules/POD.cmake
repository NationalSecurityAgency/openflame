cmake_minimum_required(VERSION 3.26.3)

find_package(POD)
include(install_man_page RESULT_VARIABLE HAVE_INSTALL_MAN_PAGE)

if (NOT POD_FOUND)
  message(STATUS "pod2man/pod2html not found, documentation won't be built")
endif()

if(NOT HAVE_INSTALL_MAN_PAGE)
  message(FATAL_ERROR "INSTALL_MAN_PAGE missing, manpages won't be installed")
endif()

function(pod2manhtml _sourcefile _manext _cssfile _project_name)
  get_filename_component(_basefile ${_sourcefile} NAME)
  get_filename_component(_css_basefile ${_cssfile} NAME)
  if("${_project_name}" STREQUAL "mpp4")
    set(_project_basename "Mpp_utilV4")
  else()
    get_filename_component(_project_path ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
    get_filename_component(_project_basename ${_project_path} NAME)
  endif()
  set(_outman  ${_basefile}.${_manext})
  set(_outhtml ${_basefile}.html)
  add_custom_command(
    OUTPUT
        ${_outman}
        ${_outhtml}
    COMMAND
      ${POD2MAN_EXE}
        --section=${_manext}
        --center="OPENFLAME Documentation"
        --release="${PROJECT_VERSION}"
        --name="${_basefile}"
        --quotes=none
        ${CMAKE_CURRENT_SOURCE_DIR}/${_sourcefile}.pod
        ${CMAKE_CURRENT_BINARY_DIR}/${_outman}
    COMMAND
      ${POD2HTML_EXE}
        --title="${_project_basename} Manual"
        --norecurse
        --quiet
        --podpath=${CMAKE_CURRENT_SOURCE_DIR}
        --podroot=${CMAKE_CURRENT_SOURCE_DIR}
        --htmlroot=${CMAKE_INSTALL_PREFIX}/share/doc/${_project_name}/html
        --css=${CMAKE_INSTALL_PREFIX}/share/doc/openflame/html/${_css_basefile}
        --noindex
        --infile=${CMAKE_CURRENT_SOURCE_DIR}/${_sourcefile}.pod
        --outfile=${_outhtml}
    DEPENDS
      ${_cssfile}     
      ${CMAKE_CURRENT_SOURCE_DIR}/${_sourcefile}.pod
    WORKING_DIRECTORY
      ${CMAKE_CURRENT_BINARY_DIR}
  )
  add_custom_target(doc-${_basefile} ALL DEPENDS ${_outhtml})
  install_man_page(${_outman})
 
  # Extract actual page name without path information
  get_filename_component(page_name ${_outhtml} NAME)
 
  install(
    FILES ${CMAKE_CURRENT_BINARY_DIR}/${page_name}
    DESTINATION share/doc/${_project_name}/html
    PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
  )
endfunction()

