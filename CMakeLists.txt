cmake_minimum_required(VERSION 3.26 FATAL_ERROR)
cmake_policy(SET CMP0075 NEW)

# Do not allow in-source builds
if(CMAKE_CURRENT_BINARY_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  message(FATAL_ERROR "In source builds are not supported.")
endif()

# Check for OPENFLAME module in environment
if(DEFINED ENV{OPENFLAME_PREFIX})
  message(FATAL_ERROR
    "OPENFLAME module appears to be loaded; "
    "unload before building OPENFLAME")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules")
include(SetDefaultBuildType)

# Build for release with debug symbols by default
set_default_build_type(RelWithDebInfo)

# Enable position-independent code by default
#
# This enables client shared libraries that link to static libraries
# in OPENFLAME
set(CMAKE_POSITION_INDEPENDENT_CODE ON CACHE BOOL
 "Build with position-independent code")

project(Openflame VERSION 4.1.0)
set(PROJECT_VERSION_EXT "" CACHE STRING "Version extension (pre, rc1, ...)" FORCE)
set(PROJECT_VERSION_FULL "${PROJECT_VERSION}${PROJECT_VERSION_EXT}" CACHE INTERNAL
  "Full project version including extension" FORCE)

# CTest provides option(BUILD_TESTING)
include(CTest)

option(BUILD_SHARED "Build shared libraries" ON)
option(BUILD_DOCUMENTATION "Build documentation" OFF)
option(ENABLE_VALGRIND "Use Valgrind for tests." ON)

if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/share)
    set(PREBUILT_DOCUMENTATION ON)
endif()

set(MODULE_INSTALL_PREFIX "modules/openflame" CACHE PATH
  "Directory to install modulefiles")

if(NOT MODULEFILE_VERSION)
    set(MODULEFILE_VERSION "${PROJECT_VERSION_FULL}" CACHE STRING
      "Modulefile version; typically matches PROJECT_VERSION_FULL, or is passed in during build")
endif()

if(BUILD_TESTING)
  enable_testing()

  # Find sinfo and srun
  find_program(SINFO_PROG sinfo)
  find_program(SRUN_PROG srun)

  if(SRUN_PROG AND SINFO_PROG)
    include(SlurmPlatformDetails)

    # Variables containing the resources available for testing
    # TESTING_NODES and TESTING_PES_PER_NODE are user overwriteable at configure time

    set(TESTING_NODES "16" CACHE STRING
      "Number of nodes to submit parallel ctests to when Slurm is present, default is 16")
    set(TESTING_PES_PER_NODE "${CORES_PER_NODE}" CACHE STRING
      "Number of PEs/node to submit parallel ctests to when Slurm is present, default is all")
    # Total tasks/cores available for testing (not necessarily all cores)
    math(EXPR TOTAL_TASKS "${TESTING_PES_PER_NODE} * ${TESTING_NODES}")

    set(SLURM_PARTITION "" CACHE STRING
      "Partition to submit ctests to when Slurm is present,
        if none given, it will be the default queue.")
    set(TEST_DRIVER "test_driver.py" CACHE STRING
      "Driver program used to execute tests in the presence of Slurm." FORCE)
    set(TEST_DRIVER_PATH "${PROJECT_SOURCE_DIR}/${TEST_DRIVER}" CACHE PATH
      "Path to driver program used to execute tests in the presence of Slurm." FORCE)
  endif()
endif()

# Cache Git branch and version
include(GitUtils)
git_branch_name(GIT_BRANCH)
git_commit_hash(GIT_COMMIT)
if(DEFINED GIT_BRANCH)
  set(OPENFLAME_GIT_BRANCH ${GIT_BRANCH} CACHE INTERNAL
    "OPENFLAME source git branch" FORCE)
endif()
if(DEFINED GIT_COMMIT)
  set(OPENFLAME_GIT_COMMIT ${GIT_COMMIT} CACHE INTERNAL
    "OPENFLAME source git commit" FORCE)
endif()

# Configure a header with version and Git information
set(OPENFLAME_VERSION ${PROJECT_VERSION_FULL})
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/openflame.h)
  install(
    FILES ${CMAKE_CURRENT_SOURCE_DIR}/openflame.h
    DESTINATION include)
else()
  configure_file(openflame.h.in openflame.h)
  install(
    FILES ${CMAKE_CURRENT_BINARY_DIR}/openflame.h
    DESTINATION include)
endif()

# Attempt to detect if this platform uses musl libc.
# This is currently only used to decide whether or not to include Actimer's
# helgrind tests, but may prove to be useful for conditional compilation e.g.
execute_process(
  COMMAND ${CMAKE_C_COMPILER} -dumpmachine
  OUTPUT_VARIABLE compiler_target OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE c_compiler_dumpmachine_result
)
if(c_compiler_dumpmachine_result)
  message(WARNING "Unable to dump compiler target; assuming glibc")
  set(LIBC_IS_GNU TRUE CACHE INTERNAL "")
  set(LIBC_IS_MUSL FALSE CACHE INTERNAL "")
else()
  if(compiler_target MATCHES "musl")
    set(LIBC_IS_GNU FALSE CACHE INTERNAL "")
    set(LIBC_IS_MUSL TRUE CACHE INTERNAL "")
  else()
    set(LIBC_IS_GNU TRUE CACHE INTERNAL "")
    set(LIBC_IS_MUSL FALSE CACHE INTERNAL "")
  endif()
endif()

if (NOT DEFINED OPENFLAME_CFLAGS)
    set(OPENFLAME_CFLAGS "-Wall;-falign-loops=64")
endif()
# Target arch for (-march)
if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")

  find_package(CrayPE QUIET)
  if(CrayPE_FOUND)
    set(OPENFLAME_TARGET_ARCH_DEFAULT "${CRAYPE_TARGET_ARCH}")
  elseif(CONVEY_TARGET_ARCH)
    message(DEPRECATION "CONVEY_TARGET_ARCH is deprecated; use OPENFLAME_TARGET_ARCH")
    set(OPENFLAME_TARGET_ARCH_DEFAULT "${CONVEY_TARGET_ARCH}")
  else()
    set(OPENFLAME_TARGET_ARCH_DEFAULT "native")
  endif()

  set(OPENFLAME_TARGET_ARCH "${OPENFLAME_TARGET_ARCH_DEFAULT}" CACHE STRING "CPU architecture to target")

  # Test and set the -march compiler flag
  include(CheckCCompilerFlag)
  CHECK_C_COMPILER_FLAG("-march=${OPENFLAME_TARGET_ARCH}" COMPILER_SUPPORTS_ARCH)
  if(COMPILER_SUPPORTS_ARCH)
      set(OPENFLAME_CFLAGS "${OPENFLAME_CFLAGS};-march=${OPENFLAME_TARGET_ARCH}")
  else()
      message(FATAL_ERROR "-march=${OPENFLAME_TARGET_ARCH} not supported by ${CMAKE_C_COMPILER}; check OPENFLAME_TARGET_ARCH")
  endif()
endif()

# This list of OPENFLAME projects must respect the partial order of
# dependencies between libraries.
set(OPENFLAME_PROJECTS
  headers
  Actimer
  Cases
  Chase
  Heap
  Mfile
  Loom
  Vprof
  USort
  MppUtil
  Convey
  Vis
  CACHE STRING
  "List of projects to create"
)

message(
  STATUS
    "${PROJECT_NAME} ${PROJECT_VERSION_FULL}
   Install prefix....: ${CMAKE_INSTALL_PREFIX}
   Module prefix.....: ${MODULE_INSTALL_PREFIX}
   C Compiler........: ${CMAKE_C_COMPILER}
   C++ Compiler......: ${CMAKE_CXX_COMPILER}
   Build shared......: ${BUILD_SHARED}
   Build docs........: ${BUILD_DOCUMENTATION}
   Build tests.......: ${BUILD_TESTING}
   Enable valgrind...: ${ENABLE_VALGRIND}
   Target arch.......: ${OPENFLAME_TARGET_ARCH}
   OpenFlame CFlags..: ${OPENFLAME_CFLAGS}
   Slurm Partition...: ${SLURM_PARTITION}
   Testing Nodes.....: ${TESTING_NODES}
   Testing PEs/node..: ${TESTING_PES_PER_NODE}"
  )

foreach(project IN ITEMS ${OPENFLAME_PROJECTS})
  add_subdirectory(${project})
endforeach()

#
# Configure and install modulefile and modulefile_shared
#

configure_file(modulefile.in modulefile @ONLY)
install(
  FILES       ${CMAKE_CURRENT_BINARY_DIR}/modulefile
  DESTINATION ${MODULE_INSTALL_PREFIX}
  RENAME      ${MODULEFILE_VERSION})

if(BUILD_SHARED)
  configure_file(modulefile_shared.in modulefile_shared @ONLY)
  install(
    FILES       ${CMAKE_CURRENT_BINARY_DIR}/modulefile_shared
    DESTINATION ${MODULE_INSTALL_PREFIX}
    RENAME      ${MODULEFILE_VERSION}_shared)
endif()

#
# Documentation
#
if(PREBUILT_DOCUMENTATION AND NOT BUILD_DOCUMENTATION)
  # Install the pre-built documentation
  install(
    DIRECTORY share
    DESTINATION ${CMAKE_INSTALL_PREFIX}
    FILE_PERMISSIONS
      OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
    DIRECTORY_PERMISSIONS
      OWNER_READ OWNER_WRITE OWNER_EXECUTE
      GROUP_READ             GROUP_EXECUTE
      WORLD_READ             WORLD_EXECUTE
    )
elseif(BUILD_DOCUMENTATION)
  # (Re)build documentation if requested.
  add_subdirectory(doc)
endif()

# Install cmake modules files making them available to downstream users.
install(
  FILES
    ${CMAKE_SOURCE_DIR}/cmake/modules/SlurmPlatformDetails.cmake
  DESTINATION lib/cmake/Slurm/modules)

#
# Provide a "dist" target to create a distribution tarball
# (i.e., source with prebuilt documentation)
#

set(CPACK_SOURCE_IGNORE_FILES
  "${CMAKE_BINARY_DIR}"
  "\#*\#"
  "\\\\.git"
  "\\\\.gitignore"
  "DartConfiguration.tcl"
  "doxygen.stamp"
  "~$"
  "/CMakeFiles/" )

set(CPACK_SOURCE_GENERATOR TGZ)
set(CPACK_GENERATOR TGZ)

include(CPack)

if(BUILD_DOCUMENTATION)
  # If available, verify the git tag in CI_COMMIT_TAG (from the GitLab
  # CI runner) matches the *full* project version string
  if(DEFINED ENV{CI_COMMIT_TAG} AND NOT $ENV{CI_COMMIT_TAG} STREQUAL ${PROJECT_VERSION_FULL})
    message(FATAL_ERROR
      "PROJECT_VERSION_FULL (=${PROJECT_VERSION_FULL}) does not match "
      "the CI commit tag (=$ENV{CI_COMMIT_TAG})")
  endif()

  # Set the distribution tarball name to the full project version string
  set(DIST_PREFIX ${PROJECT_NAME}-${PROJECT_VERSION_FULL})

  # Set the CPack tarball prefix; this uses CPACK_PACKAGE_VERSION,
  # which does *not* include PROJECT_VERSION_TWEAK, but only
  # PROJECT_VERSION_{MAJOR, MINOR, PATCH}.
  set(CPACK_PREFIX ${PROJECT_NAME}-${CPACK_PACKAGE_VERSION})

  # Create the distribution tarball
  set(TMP_DIST_DIR CPackTmpDist)
  add_custom_target(dist
    DEPENDS package package_source
    COMMAND rm -rf ${TMP_DIST_DIR}
    COMMAND mkdir ${TMP_DIST_DIR}
    COMMAND
      tar -C ${TMP_DIST_DIR} -x
          -f ${CPACK_PREFIX}-${CMAKE_SYSTEM_NAME}.tar.gz
    COMMAND
      tar -C ${TMP_DIST_DIR} -x -f ${CPACK_PREFIX}-Source.tar.gz
    COMMAND
      mv ${TMP_DIST_DIR}/${CPACK_PREFIX}-${CMAKE_SYSTEM_NAME}/share
         ${TMP_DIST_DIR}/${CPACK_PREFIX}-${CMAKE_SYSTEM_NAME}/include/openflame.h
         ${TMP_DIST_DIR}/${CPACK_PREFIX}-Source
    COMMAND
      mv ${TMP_DIST_DIR}/${CPACK_PREFIX}-Source
         ${TMP_DIST_DIR}/${DIST_PREFIX}-Dist
    COMMAND
      tar -C ${TMP_DIST_DIR} -c -z -f ${DIST_PREFIX}-Dist.tar.gz
          ${DIST_PREFIX}-Dist
    COMMAND rm -rf ${TMP_DIST_DIR}
    COMMENT "Create package ${DIST_PREFIX}-Dist.tar.gz"
    )
endif()

