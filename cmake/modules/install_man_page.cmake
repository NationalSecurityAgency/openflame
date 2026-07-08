cmake_minimum_required(VERSION 3.26.3)

if(NOT DEFINED CMAKE_INSTALL_LIBDIR)
    set(CMAKE_INSTALL_LIBDIR "lib" CACHE PATH "object code libraries (lib)")
endif()

include(GNUInstallDirs)
include(CMakeParseArguments)

# install_man_page {#install_man_page}
# ==========================
#
# Install a manual page by name. The extension of the
# page is used to determine the installation directory.
# 
# 
# Prototype
# ===================
#
#     install_man_page(<page> [GROUP <group>])
#
# The page name must be of the form &lt;string&gt;.[1-8].
#
# Man pages will be configured prior to installation, so CMake variables of
# <tt>\@THIS_FORM\@</tt> may be used. 
#
# Examples
# ==================
#
# Install the file application.1 among the Section 1 man pages.
#
#     install_man_page(${PROJECT_SOURCE_DIR}/doc/application.1)
#
# Install the file mylib.3 among the Section 3 man pages.
#
#     install_man_page(${PROJECT_SOURCE_DIR}/doc/mylib.3)

function(install_man_page page)
  cmake_parse_arguments(imp "" "" "" ${ARGN})
  if(${page} MATCHES "^.+\\.([1-8])$")
    set(dst "${CMAKE_INSTALL_DATAROOTDIR}/man/man${CMAKE_MATCH_1}")
    if (${CMAKE_CURRENT_SOURCE_DIR} STREQUAL ${CMAKE_CURRENT_BINARY_DIR})
      # Since we're not changing the file name, protect users from overwriting
      # their own files if they accidentally do an in-source build
      message(FATAL_ERROR "Omitting configure/install of ${page} for in-source build. Did you forget to 'cd build'?")
    endif()

    # Extract actual page name without path information
    get_filename_component(page_name ${page} NAME)

    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${page_name} DESTINATION ${dst}
            PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
  else()
    message(FATAL_ERROR
            "Couldn't determine an appropriate install destination for ${page} (name must be of the form page.[1-8]).")
  endif()
endfunction()
