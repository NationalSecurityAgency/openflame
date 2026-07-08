cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(Heap VERSION 2.1.8 LANGUAGES C
        DESCRIPTION "Top-N Data Structures")

# Symbols used by Doxygen
set(PACKAGE_NAME    ${PROJECT_NAME})
set(PACKAGE_VERSION ${PROJECT_VERSION})

#
# Create configuration files
#

set(prefix ${CMAKE_INSTALL_PREFIX})
set(exec_prefix ${CMAKE_INSTALL_PREFIX}/bin)
set(libdir ${CMAKE_INSTALL_PREFIX}/lib)
set(top_srcdir ${CMAKE_CURRENT_SOURCE_DIR})
set(includedir ${CMAKE_INSTALL_PREFIX}/include)

configure_file(heap.pc.in ${CMAKE_CURRENT_BINARY_DIR}/heap.pc @ONLY)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/heap.pc DESTINATION lib/pkgconfig)

install(FILES heap.h flat-heap.h DESTINATION include)

add_library(heap INTERFACE)
add_library(Heap::heap ALIAS heap)

target_include_directories(heap
                           INTERFACE
                           $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>
                           $<INSTALL_INTERFACE:include>)

install(TARGETS heap EXPORT HeapTargets)

install(
  EXPORT      HeapTargets
  FILE        HeapTargets.cmake
  NAMESPACE   Heap::
  DESTINATION lib/cmake/Heap)

if(BUILD_DOCUMENTATION)
  set(SOURCES_FOR_DOXYGEN .)
  set(DOXYGEN_EXAMPLE_PATH example check)
  include(Doxygen)
  add_subdirectory(doc)
endif()

if(BUILD_TESTING)
  file(COPY check DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/)
  enable_testing()
  add_subdirectory(check)
endif()

include(CMakePackageConfigHelpers)
write_basic_package_version_file("${PROJECT_NAME}Version.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
configure_package_config_file(${PROJECT_NAME}Config.cmake.in
  ${PROJECT_NAME}Config.cmake
  INSTALL_DESTINATION lib/cmake/${PROJECT_NAME})
install(
  FILES
    ${PROJECT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
    ${PROJECT_BINARY_DIR}/${PROJECT_NAME}Version.cmake
  DESTINATION
    lib/cmake/${PROJECT_NAME})
