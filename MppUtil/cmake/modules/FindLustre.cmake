# Find the liblustreapi library
#
# Defines interface target: lustreapi
# 
# This module defines the following variables:
#    Lustre_FOUND       - System has lustreapi
#    LUSTRE_LIBRARY     - The libraries needed to use lustreapi
#    LUSTRE_INCLUDE_DIR - Where to find headers
cmake_minimum_required(VERSION 3.26.3)

find_package(PkgConfig)

pkg_check_modules(PC_LUSTRE cray-lustre-api-devel)

find_path(LUSTRE_INCLUDE_DIR lustre/lustreapi.h HINTS ${PC_LUSTRE_INCLUDE_DIRS})
find_library(LUSTRE_LIBRARY lustreapi HINTS ${PC_LUSTRE_LIBRARY_DIRS})

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Lustre DEFAULT_MSG
  LUSTRE_LIBRARY LUSTRE_INCLUDE_DIR)

mark_as_advanced(LUSTRE_INCLUDE_DIR LUSTRE_LIBRARY)

if(NOT TARGET lustreapi)
  add_library(lustreapi INTERFACE)
  target_include_directories(lustreapi INTERFACE ${LUSTRE_INCLUDE_DIR})
  target_link_libraries(lustreapi INTERFACE ${LUSTRE_LIBRARY})
endif()
