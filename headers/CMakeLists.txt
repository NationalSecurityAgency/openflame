cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

# Our macros
include(POD)

if (BUILD_DOCUMENTATION)
  add_subdirectory(doc)
endif()


add_library(headers INTERFACE)
target_include_directories(headers INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<INSTALL_INTERFACE:include>
)


# Dependencies:
#  - bitops.h depends on librt for high-resolution POSIX timers
#  - xorspp.h depends on bitops.h and libm for ceil()
target_link_libraries(headers INTERFACE rt m)

# Add an alias to the namespaced library for integrated builds
add_library(Openflame::headers ALIAS headers)

install(
  TARGETS headers
  EXPORT OpenflameTargets)

install(EXPORT OpenflameTargets
	FILE OpenflameTargets.cmake
	NAMESPACE Openflame::
	DESTINATION lib/cmake/Openflame)

install(
  FILES
    bitops.h
    micro64.h
    multisort.h
    xorspp.h
  DESTINATION
    include)

include(CMakePackageConfigHelpers)
write_basic_package_version_file("OpenflameVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
configure_package_config_file(OpenflameConfig.cmake.in
  OpenflameConfig.cmake
  INSTALL_DESTINATION lib/cmake/Openflame)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/OpenflameConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/OpenflameVersion.cmake
  DESTINATION
    lib/cmake/Openflame)
