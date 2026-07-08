cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(Mfile LANGUAGES C VERSION 1.2.9
        DESCRIPTION "Simple wrapper for mmap()")

include(CheckTypeSize)
include(CheckSymbolExists)
include(CheckIncludeFiles)

include(ConfigCheckHelpers)


ensure_headers_exist("fcntl.h" "inttypes.h" "stdlib.h" "unistd.h")

ensure_symbols_exist(SYMBOLS mmap munmap FILES "sys/mman.h")
ensure_symbols_exist(SYMBOLS ftruncate FILES "sys/types.h" "unistd.h")


add_library(mfile_object OBJECT mfile.c)
set_target_properties(mfile_object PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

add_library(mfile STATIC $<TARGET_OBJECTS:mfile_object>)
set(MFILE_EXPORT_TARGETS mfile)
if(BUILD_SHARED)
  add_library(mfile_shared SHARED $<TARGET_OBJECTS:mfile_object>)
  set_target_properties(mfile_shared PROPERTIES OUTPUT_NAME mfile)
  list(APPEND MFILE_EXPORT_TARGETS mfile_shared)
endif()

target_include_directories(mfile
  INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${includedir}>
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

install(TARGETS ${MFILE_EXPORT_TARGETS}
        EXPORT  MfileTargets
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib/shared)

install(
  EXPORT      MfileTargets
  DESTINATION lib/cmake/Mfile
  FILE        MfileTargets.cmake
  NAMESPACE   Mfile::
  )

install(FILES mfile.h DESTINATION include)

if(BUILD_DOCUMENTATION)
  set(SOURCES_FOR_DOXYGEN .)
  set(DOXYGEN_EXAMPLE_PATH check)
  include(Doxygen)
  add_subdirectory(doc)
endif()

if(BUILD_TESTING)
  enable_testing()
  add_subdirectory(check)
endif()

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
  "MfileVersion.cmake" VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)

configure_package_config_file(
  MfileConfig.cmake.in
  MfileConfig.cmake
  INSTALL_DESTINATION lib/cmake/Mfile)
install(
  FILES
    ${PROJECT_BINARY_DIR}/MfileConfig.cmake
    ${PROJECT_BINARY_DIR}/MfileVersion.cmake
  DESTINATION
    lib/cmake/Mfile)

set(prefix          ${CMAKE_INSTALL_PREFIX})
set(exec_prefix     ${CMAKE_INSTALL_PREFIX}/bin)
set(libdir          ${CMAKE_INSTALL_PREFIX}/lib)
set(includedir      ${CMAKE_INSTALL_PREFIX}/include)

configure_file(mfile.pc.in mfile.pc @ONLY)
install(
  FILES ${CMAKE_CURRENT_BINARY_DIR}/mfile.pc
  DESTINATION lib/pkgconfig)

if(BUILD_SHARED)
  set(libdir ${CMAKE_INSTALL_PREFIX}/lib/shared)
  configure_file(mfile.pc.in mfile_shared.pc @ONLY)
  install(
    FILES ${CMAKE_CURRENT_BINARY_DIR}/mfile_shared.pc
    DESTINATION lib/shared/pkgconfig
    RENAME mfile.pc)
endif()
