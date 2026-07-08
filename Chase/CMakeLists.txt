cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(Chase VERSION 0.1.0 LANGUAGES C)

include(FindPackageOrTarget)
include(install_man_page)

find_package_or_target(Openflame Openflame::headers REQUIRED)

# Add path for our modules 
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules")

add_library(chase_object OBJECT src/chase.c)
add_library(chase STATIC $<TARGET_OBJECTS:chase_object>)
set(CHASE_EXPORT_TARGETS chase)
if(BUILD_SHARED)
  add_library(chase_shared SHARED $<TARGET_OBJECTS:chase_object>)
  set_target_properties(chase_shared PROPERTIES OUTPUT_NAME chase)
  list(APPEND CHASE_EXPORT_TARGETS chase_shared)
endif()

message(STATUS
  "${PROJECT_NAME} ${PROJECT_VERSION}
   Chase_CFLAGS.....: ${CHASE_CFLAGS}
   OpenFlame_CFLAGS..: ${OPENFLAME_CFLAGS}"
  )

set(CHASE_CFLAGS "${OPENFLAME_CFLAGS};${CHASE_CFLAGS}")

target_include_directories(chase_object PUBLIC include)
target_link_libraries(chase_object PUBLIC Openflame::headers)

target_compile_options(chase_object PRIVATE ${CHASE_FLAGS})

install(TARGETS ${CHASE_EXPORT_TARGETS}
        EXPORT  ChaseTargets
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib/shared)

install(
  EXPORT      ChaseTargets
  DESTINATION lib/cmake/Chase
  FILE        ChaseTargets.cmake
  NAMESPACE   Chase::
  )

install(FILES include/chase.h DESTINATION include)

if(BUILD_DOCUMENTATION)
    add_subdirectory(doc)
endif()

if(BUILD_TESTING)
    add_subdirectory(test)
endif()

configure_file(config/chase.pc.in chase-static.pc @ONLY)
install(
  FILES       ${PROJECT_BINARY_DIR}/chase-static.pc
  DESTINATION lib/pkgconfig
  RENAME      chase.pc)

if(TARGET chase_shared)
  set(LOOM_LIBDIR "lib/shared")
  configure_file(config/chase.pc.in chase-shared.pc @ONLY)
  install(
    FILES       ${PROJECT_BINARY_DIR}/chase-shared.pc
    DESTINATION lib/shared/pkgconfig
    RENAME      chase.pc)
endif()

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
  "ChaseVersion.cmake" VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
# ChaseConfig.cmake 
configure_package_config_file(
  config/ChaseConfig.cmake.in
  ChaseConfig.cmake
  INSTALL_DESTINATION lib/cmake/Chase)
install(
  FILES
    ${PROJECT_BINARY_DIR}/ChaseConfig.cmake
    ${PROJECT_BINARY_DIR}/ChaseVersion.cmake
  DESTINATION
    lib/cmake/Chase)
