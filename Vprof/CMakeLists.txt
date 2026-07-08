cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(vprof LANGUAGES C VERSION 0.2.1
        DESCRIPTION "Trace Capturing Library")

option(VPROF_ENABLE_VIS "Enable vprof profiling visualization (default: OFF)" OFF)
option(VPROF_BUILD_EXAMPLES "Build example code" ON)

configure_file(vprof.h.in ${PROJECT_BINARY_DIR}/vprof.h)

set(vprof_src ${PROJECT_SOURCE_DIR}/vprof.c)

add_library(${PROJECT_NAME} ${vprof_src})
add_library(Vprof::${PROJECT_NAME} ALIAS ${PROJECT_NAME})

set(VPROF_CFLAGS PRIVATE "-std=gnu11" "-O3" "-g")

message(STATUS
  "${PROJECT_NAME} ${PROJECT_VERSION}
   Prefix...........: ${CMAKE_INSTALL_PREFIX}
   C Compiler.......: ${CMAKE_C_COMPILER} 
   vprof_CFLAGS.....: ${VPROF_CFLAGS}
   OpenFlame_CFLAGS.: ${OPENFLAME_CFLAGS}"
  )

# Append the OpenFlame compiler flags to the library flags
set(VPROF_CFLAGS "${OPENFLAME_CFLAGS};${VPROF_CFLAGS}")

target_compile_options(${PROJECT_NAME} PRIVATE ${VPROF_CFLAGS})
target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<INSTALL_INTERFACE:include>
        $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}>)

if (VPROF_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# Install library and header
install(
    TARGETS ${PROJECT_NAME}
    EXPORT VprofTargets
    ARCHIVE DESTINATION lib)

install(
    FILES ${PROJECT_BINARY_DIR}/vprof.h
    DESTINATION include)

# Install cmake files
install(
    EXPORT VprofTargets
    FILE VprofTargets.cmake
    NAMESPACE Vprof::
    DESTINATION lib/cmake/Vprof)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    ${PROJECT_BINARY_DIR}/VprofVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

configure_package_config_file(${PROJECT_SOURCE_DIR}/cmake/VprofConfig.cmake VprofConfig.cmake
    INSTALL_DESTINATION lib/cmake/Vprof)

install(FILES ${PROJECT_BINARY_DIR}/VprofConfig.cmake
              ${PROJECT_BINARY_DIR}/VprofVersion.cmake
        DESTINATION lib/cmake/Vprof)

if (BUILD_DOCUMENTATION)
    # Suppress expected warnings from Markdown cross-references to Vis, which
    # should work in GitLab but don't work in Doxygen
    set(DOXYGEN_WARN_LOGFILE ${CMAKE_CURRENT_BINARY_DIR}/doxygen.warn)
    set(DOXYGEN_USE_MDFILE_AS_MAINPAGE ${CMAKE_SOURCE_DIR}/Vprof/README.md)
    set(SOURCES_FOR_DOXYGEN ${vprof_src} ${CMAKE_BINARY_DIR}/Vprof/vprof.h
                            ${CMAKE_SOURCE_DIR}/Vprof/README.md)
    set(OPTIONS_FOR_DOXYGEN USE_STAMP_FILE)
    include(Doxygen)
    add_subdirectory(doc)
endif()

if (BUILD_TESTING)
    enable_testing()
    add_subdirectory(test)
endif()
