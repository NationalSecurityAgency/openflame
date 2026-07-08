cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

# Add the path to our find modules
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules")

# CMake provided macros
include(CheckSymbolExists)
include(CheckIncludeFiles)
include(CheckPrototypeDefinition)
include(CMakePushCheckState)
include(FindPackageOrTarget)

# Our macros
include(POD)
include(SetDefaultBuildType)
include(target_compile_options_with_check)
include(GitUtils)
include(TryCompileRun)
include(add_test_detailed)

# Proxy for determining if we're building on a Cray MPP
if (DEFINED ENV{PE_ENV})
  set(CRAY_MPP TRUE)
endif()

project(MppUtil VERSION 4.5.0)
git_branch_name(MPP_UTIL_GIT_BRANCH)
git_commit_hash(MPP_UTIL_GIT_COMMIT)

# Library configuration options
option(MPP_SINGLE_NODE "Build in single node mode" OFF)
option(MPP_USE_SHMEM   "Build with SHMEM support" OFF)
option(MPP_USE_MPI     "Build with MPI support" OFF)
if((MPP_USE_SHMEM AND MPP_USE_MPI) OR
    (MPP_SINGLE_NODE AND MPP_USE_SHMEM) OR
    (MPP_SINGLE_NODE AND MPP_USE_MPI))
  message(FATAL_ERROR
    "Only one of MPP_USE_SHMEM(=${MPP_USE_SHMEM}), "
    "MPP_USE_MPI(=${MPP_USE_MPI}), "
    "or MPP_SINGLE_NODE(=${MPP_SINGLE_NODE}) can be ON")
endif()

option(MPP_ENABLE_SORTNP        "Build mpp_sortnp() functions (default: ON)" ON)
option(MPP_ENABLE_LUSTRE        "Support striping using lustre (default: ON)" ON)
option(MPP_ENABLE_PROFILING     "Enable runtime profiling (default: ON)" ON)
option(MPP_PEDANTIC_TESTS       "Build pedantic mpp_util tests (default: OFF)" OFF)
option(MPP_REQUIRE_THREADSAFETY "Require threadsafe comms (default: OFF)" OFF)

mark_as_advanced(FORCE MPP_CFLAGS)

find_package(Cases REQUIRED)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/src")
configure_file_with_cases(src/atomic.c src/atomic_x.c)
configure_file_with_cases(src/broadcast.c src/broadcast_x.c)
configure_file_with_cases(src/getput.c src/getput_x.c)
configure_file_with_cases(src/reduce.c src/reduce_x.c)
configure_file_with_cases(src/scan.c src/scan_x.c)
configure_file_with_cases(src/wait.c src/wait_x.c)

set(MppUtil_srcs
  a2a_tune.c 
  alloc.c    alltoall.c balance.c  barrier.c buffered.c checkpoint.c
  comm.c     debug.c    event.c    file.c    hash.c     id.c
  init.c     jobs.c     lock.c     math.c    mprint.c   profile.c
  report.c   scratch.c  thread.c   timer.c

  dynamic_strings/string.c
  dynamic_strings/int_list.c

  atomic_x.c
  broadcast_x.c
  getput_x.c
  reduce_x.c
  scan_x.c
  wait_x.c)
list(TRANSFORM MppUtil_srcs PREPEND "src/")

find_package(Threads REQUIRED)
find_package_or_target(Actimer Actimer::actimer REQUIRED)
find_package_or_target(Vprof Vprof::vprof REQUIRED)

set(mpp_util_targets MppUtil)
if (MPP_ENABLE_PROFILING)
  set(PC_PROF_LIBS "-lvprof")
  list(APPEND mpp_util_targets Prof)
endif()

# The list of all the targets we're going to export
set(export_set ${mpp_util_targets})

if (MPP_ENABLE_SORTNP)
  # SortNP requires loom and usort
  find_package_or_target(Loom Loom::loom REQUIRED)
  find_package_or_target(USort USort::usort REQUIRED)
else()
  # Without SortNP, still see if we can find the same dependencies, but
  # they're no longer required.
  find_package_or_target(Loom Loom::loom)
  find_package_or_target(USort USort::usort)
endif()

cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_DEFINITIONS -D_GNU_SOURCE)
check_symbol_exists(sched_getaffinity sched.h    HAVE_SCHED_GETAFFINITY)
check_symbol_exists(CPU_ZERO          sched.h    HAVE_CPU_ZERO)
check_symbol_exists(CPU_EQUAL         sched.h    HAVE_CPU_EQUAL)
check_symbol_exists(backtrace         execinfo.h HAVE_BACKTRACE)
cmake_pop_check_state()

# Properties common to both mpp_util and mpp_util_prof
foreach(_target IN LISTS mpp_util_targets)
  add_library(${_target} STATIC ${MppUtil_srcs})
  target_link_libraries(${_target} PUBLIC Actimer::actimer rt m)

  if(HAVE_SCHED_GETAFFINITY)
    target_compile_definitions(${_target} PRIVATE _GNU_SOURCE)
  endif()

  target_compile_definitions(${_target} PRIVATE _BSD_SOURCE)
  target_compile_definitions(${_target} PRIVATE _DEFAULT_SOURCE)

  target_include_directories(${_target} PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/Vprof>
    $<INSTALL_INTERFACE:include>
    )

  # Require support for restrict and variadic_macros.
  target_compile_features(${_target} PUBLIC  c_restrict  c_variadic_macros)

  # Set warnings for building the libraries.
  target_compile_options_with_check(${_target} C   PRIVATE ${MPP_CFLAGS})
  target_compile_options_with_check(${_target} CXX PRIVATE ${MPP_CFLAGS})
endforeach()

set_target_properties(MppUtil PROPERTIES OUTPUT_NAME "mpp_utilV4")

if (MPP_ENABLE_PROFILING)
  set_target_properties(Prof PROPERTIES OUTPUT_NAME "mpp_utilV4_prof")
  # Profile library specific dependencies/definitions
  target_link_libraries(Prof PUBLIC Vprof::vprof)
  target_compile_definitions(Prof PRIVATE MPP_WITH_PROFILING=1)
endif()

if(MPP_ENABLE_SORTNP)
  add_library(SortNP src/sortnp.c)
  set_target_properties(SortNP PROPERTIES OUTPUT_NAME "mpp_utilV4_sortnp")
  target_compile_definitions(SortNP PRIVATE ENABLE_SORTNP)
  target_include_directories(SortNP PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
    $<INSTALL_INTERFACE:include>)
  target_link_libraries(SortNP PUBLIC
    Openflame::headers
    MppUtil
    Actimer::actimer
    Loom::loom
    USort::usort
    )
  list(APPEND export_set SortNP)
  set(PC_SORTNP_DEPS "loom usort")
endif()

# If the user explicitly wants either SHMEM or MPI, then find them or
# die trying.  If not, then the default is to try to locate the SHMEM
# libraries and fall back to a single node (desktop) build if they're
# not found.
if(NOT MPP_SINGLE_NODE)
  if(MPP_USE_SHMEM)
    find_package(Shmem REQUIRED)
  elseif(MPP_USE_MPI)
    find_package(MPI REQUIRED)
  else()
    find_package(Shmem)
    if(NOT Shmem_FOUND)
      message(STATUS "Shmem not found; configuring for single node")
      set(MPP_USE_SHMEM OFF CACHE STRING "Build with SHMEM support" FORCE)
      set(MPP_SINGLE_NODE ON CACHE STRING "Build in single node mode" FORCE)
    else()
      set(MPP_USE_SHMEM ON CACHE STRING "Build with SHMEM support" FORCE)
    endif()
  endif()
endif()
if(MPP_SINGLE_NODE)
  set(MPP_NO_MIMD TRUE)
  set(MPPUTIL_NETWORK_BACKEND "Single_Node" PARENT_SCOPE)
endif()

if(MPP_USE_SHMEM)
  foreach(_target IN LISTS mpp_util_targets)
    target_compile_features(${_target} PRIVATE c_std_11)
    target_compile_features(${_target} PUBLIC c_std_99)
    target_link_libraries(${_target} PUBLIC Shmem::shmem)
  endforeach()

  if(HAVE_SHMEM_H)
    set(MPP_SHMEM_H TRUE)
    set(MPPUTIL_NETWORK_BACKEND "SHMEM: ${SHMEM_VERSION}" PARENT_SCOPE)
  endif()

  # Export our dependence on shmem
  # TODO: remove this and the FindShmem module if/when vendors provide a
  # ShmemConfig.cmake file with their distributions
  # list(APPEND export_set shmem)

  # Make sure that our feature checks will link in the shmem libraries
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_LIBRARIES Shmem::shmem)
  check_symbol_exists(shmem_clear_lock      shmem.h MPP_SHMEM_LOCK)
  check_symbol_exists(shmem_put64_nbi       shmem.h HAVE_SHMEM_NBI)
  check_symbol_exists(shmem_put64_nb        shmem.h HAVE_SHMEM_NB)
  check_symbol_exists(shmem_addr_accessible shmem.h HAVE_SHMEM_ADDR_ACCESSIBLE)
  check_symbol_exists(shmem_ptr             shmem.h HAVE_SHMEM_PTR)
  check_symbol_exists(SHMEM_THREAD_MULTIPLE shmem.h HAVE_SHMEM_THREAD_MULTIPLE)
  check_symbol_exists(globalexit            shmem.h HAVE_GLOBALEXIT)

  # Set MPP_SHMEM_NB (for public header) if either NB or NBI is available
  if(HAVE_SHMEM_NB OR HAVE_SHMEM_NBI)
    set(MPP_SHMEM_NB 1)
  else()
    set(MPP_SHMEM_NB 0)
  endif()

  check_symbol_exists(shmem_init_thread shmem.h HAVE_SHMEM_INIT_THREAD)
  if (HAVE_SHMEM_INIT_THREAD)
    check_prototype_definition(shmem_init_thread
      "int shmem_init_thread(int requested, int *provided)"
      "0"
      "shmem.h"
      HAVE_SHMEM_INIT_THREAD_STD)

    if (NOT HAVE_SHMEM_INIT_THREAD_STD)
      check_prototype_definition(shmem_init_thread
        "int shmem_init_thread(int required)"
        "0"
        "shmem.h"
        HAVE_SHMEM_INIT_THREAD_CRAY)
    endif()

    if (NOT HAVE_SHMEM_INIT_THREAD_STD AND NOT HAVE_SHMEM_INIT_THREAD_CRAY)
      message(FATAL_ERROR
        "Failed to disambiguate shmem_thread_init. Contact author.")
    else()
      # HAVE_THREADSAFE_COMMS is a TEMPORARY fix for 1.4-compliant SHMEM
      # implementations and Cray SHMEM (which has thread-hot extensions).
      # This change *assumes* that an implementation supporting concurrent,
      # multithreaded communication will be initialized with and provide
      # SHMEM_THREAD_MULTIPLE.
      set(HAVE_THREADSAFE_COMMS 1)
    endif()
  endif()

  # Threading functions
  check_symbol_exists(shmem_thread_register shmem.h
    HAVE_SHMEM_THREAD_REGISTER)
  check_symbol_exists(shmem_thread_unregister shmem.h
    HAVE_SHMEM_THREAD_UNREGISTER)

  # Check for common OpenSHMEM extensions in shmemx.h
  check_include_files("shmem.h;shmemx.h" HAVE_SHMEMX_H)
  if (HAVE_SHMEMX_H)
    check_symbol_exists(shmemx_local_npes  shmemx.h HAVE_SHMEMX_LOCAL_NPES)
    check_symbol_exists(shmemx_local_ptr   shmemx.h HAVE_SHMEMX_LOCAL_PTR)
    check_symbol_exists(shmemx_int64_swap  shmemx.h HAVE_SHMEMX_INT64_SWAP)
    check_symbol_exists(shmemx_init_thread shmemx.h HAVE_SHMEMX_INIT_THREAD)
    check_symbol_exists(shmemx_alltoall    shmemx.h HAVE_SHMEMX_ALLTOALL)
    check_symbol_exists(shmemx_thread_register shmemx.h
      HAVE_SHMEMX_THREAD_REGISTER)
    check_symbol_exists(shmemx_thread_unregister shmemx.h
      HAVE_SHMEMX_THREAD_UNREGISTER)
    check_symbol_exists(SHMEMX_THREAD_MULTIPLE shmemx.h
      HAVE_SHMEMX_THREAD_MULTIPLE)
    check_symbol_exists(shmemx_init_thread shmemx.h HAVE_SHMEMX_INIT_THREAD)
    if (HAVE_SHMEMX_INIT_THREAD)
      check_prototype_definition(shmemx_init_thread
        "int shmemx_init_thread(int required)"
        "0"
        "shmemx.h"
        HAVE_SHMEMX_INIT_THREAD_CRAY)

      if (NOT HAVE_SHMEMX_INIT_THREAD_CRAY)
        check_prototype_definition(shmemx_init_thread
          "void shmemx_init_thread(int required, int *provided)"
          ""
          "shmemx.h"
          HAVE_SHMEMX_INIT_THREAD_SOS)
      endif()

      if (NOT HAVE_SHMEMX_INIT_THREAD_CRAY AND NOT HAVE_SHMEMX_INIT_THREAD_SOS)
        message(FATAL_ERROR
          "Failed to disambiguate shmemx_thread_init. Contact author.")
      endif()
    endif()
  endif()
  cmake_pop_check_state()

  if (MPP_REQUIRE_THREADSAFETY AND
      NOT (HAVE_SHMEM_INIT_THREAD OR HAVE_SHMEMX_INIT_THREAD))
    message(FATAL_ERROR
      "Threadsafe version cannot be built (missing shmem[x]_init_thread)")
  endif()

elseif(MPP_USE_MPI)
  foreach(_target IN LISTS mpp_util_targets)
    target_link_libraries(${_target} PUBLIC MPI::MPI_C)
  endforeach()
  set(MPPUTIL_NETWORK_BACKEND "MPI: ${MPI_C_VERSION}" PARENT_SCOPE)
endif()

if (MPP_ENABLE_PROFILING AND MPP_ENABLE_LUSTRE AND (MPP_USE_SHMEM OR MPP_USE_MPI))
  find_package(Lustre)
  if (Lustre_FOUND)
    target_link_libraries(Prof PUBLIC lustreapi)
    list(APPEND export_set lustreapi)
    string(APPEND PC_PROF_LIBS "-llustreapi ")
  endif()
endif()

check_include_file(regex.h HAVE_REGEX_H)

check_symbol_exists(alarm      unistd.h   HAVE_ALARM)
check_symbol_exists(madvise    sys/mman.h HAVE_MADVISE)
check_symbol_exists(mmap       sys/mman.h HAVE_MMAP)
check_symbol_exists(nanosleep  time.h     HAVE_NANOSLEEP)

check_symbol_exists(regcomp "sys/types.h;regex.h" HAVE_REGCOMP)
check_symbol_exists(regexec "sys/types.h;regex.h" HAVE_REGEXEC)
check_symbol_exists(regfree "sys/types.h;regex.h" HAVE_REGFREE)

find_package(OpenSSL COMPONENTS Crypto)

configure_file(config/config.h.in     include/config.h)
configure_file(config/mpp_utilV4.h.in include/mpp_utilV4.h)

if(MPP_ENABLE_SORTNP)
  add_executable(mpp4_sortnp test/test_sortnp.c)
  target_compile_options_with_check(mpp4_sortnp C PRIVATE ${MPP_CFLAGS})
  target_compile_definitions(mpp4_sortnp PRIVATE _POSIX_C_SOURCE=200809L)
  target_link_libraries(mpp4_sortnp SortNP MppUtil)
  target_include_directories(mpp4_sortnp PUBLIC include)
endif()

message(STATUS
  "${PROJECT_NAME} ${PROJECT_VERSION}
   Single node.......: ${MPP_SINGLE_NODE}
   Use SHMEM.........: ${MPP_USE_SHMEM}
   Use MPI...........: ${MPP_USE_MPI}
   Enable SortNP.....: ${MPP_ENABLE_SORTNP}
   Enable Lustre.....: ${MPP_ENABLE_LUSTRE}
   Enable Profiling..: ${MPP_ENABLE_PROFILING}
   MPP_CFLAGS........: ${MPP_CFLAGS}
   OpenFlame_CFLAGS..: ${OPENFLAME_CFLAGS}"
  )

# Append the OpenFlame compiler flags to the library flags
set(MPP_CFLAGS "${OPENFLAME_CFLAGS};${MPP_CFLAGS}")

if(Loom_FOUND)
  foreach(_target IN LISTS mpp_util_targets)
    target_link_libraries(${_target} PUBLIC Loom::loom)
  endforeach()
  install(FILES include/mpp_utilV4_loom.h DESTINATION include)
  if(BUILD_TESTING)
    add_executable(mpp4_loom test/test_loom.c)
    target_compile_options_with_check(mpp4_loom C PRIVATE ${MPP_CFLAGS})
    target_link_libraries(mpp4_loom MppUtil Loom::loom)
  endif()
else()
  message(STATUS "Loom not found.  Loom test program will not be built")
endif()

install(FILES ${PROJECT_BINARY_DIR}/include/mpp_utilV4.h
  include/mpp_utilV4_profile.h
  include/mpp_utilV4_pthread.h
  DESTINATION include)
install(FILES util/pe2node.pl util/node-rank.pl
  DESTINATION bin
  PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
              GROUP_READ             GROUP_EXECUTE
              WORLD_READ             WORLD_EXECUTE)

# Export and install the Shmem and CrayPE libraries (if applicable)
# for CMake users

if(Shmem_FOUND AND (TARGET Shmem::shmem))
  foreach(prop IN ITEMS
      COMPILE_DEFINITIONS
      COMPILE_FEATURES
      COMPILE_OPTIONS
      INCLUDE_DIRECTORIES
      LINK_DIRECTORIES
      LINK_LIBRARIES
      LINK_OPTIONS)
    get_target_property(SHMEM_${prop} Shmem::shmem INTERFACE_${prop})
  endforeach()
endif()

configure_file(cmake/modules/ShmemConfig.cmake.in ShmemConfig.cmake @ONLY)
configure_file(cmake/modules/ShmemTargets.cmake.in ShmemTargets.cmake @ONLY)
install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/ShmemConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/ShmemTargets.cmake
  DESTINATION lib/cmake/Shmem)
install(
  FILES
    ${CMAKE_SOURCE_DIR}/cmake/modules/FindShmem.cmake
    ${CMAKE_SOURCE_DIR}/cmake/modules/TryCompileRun.cmake
    ${CMAKE_SOURCE_DIR}/cmake/modules/helper.cmake
  DESTINATION lib/cmake/Shmem/modules)

if(CrayPE_FOUND AND (TARGET CrayPE))
  foreach(prop IN ITEMS
      COMPILE_DEFINITIONS
      COMPILE_FEATURES
      COMPILE_OPTIONS
      INCLUDE_DIRECTORIES
      LINK_DIRECTORIES
      LINK_LIBRARIES
      LINK_OPTIONS)
    get_target_property(CRAYPE_{prop} CrayPE INTERFACE_${prop})
  endforeach()
  configure_file(cmake/modules/CrayPEConfig.cmake.in CrayPEConfig.cmake @ONLY)
  configure_file(cmake/modules/CrayPETargets.cmake.in CrayPETargets.cmake @ONLY)
  install(
    FILES
      ${CMAKE_CURRENT_BINARY_DIR}/CrayPEConfig.cmake
      ${CMAKE_CURRENT_BINARY_DIR}/CrayPETargets.cmake
    DESTINATION lib/cmake/CrayPE)
  install(
    FILES
      ${CMAKE_SOURCE_DIR}/cmake/modules/FindCrayPE.cmake
    DESTINATION lib/cmake/CrayPE/modules)
endif()

# Export and install our interface for CMake users
install(TARGETS ${export_set}
  EXPORT MppUtilTargets
  LIBRARY DESTINATION lib
  ARCHIVE DESTINATION lib
  INCLUDES DESTINATION include)

foreach(_target IN LISTS mpp_util_targets)
  add_library(MppUtil::${_target} ALIAS ${_target})
endforeach()
install(EXPORT MppUtilTargets
  FILE MppUtilTargets.cmake
  NAMESPACE MppUtil::
  DESTINATION lib/cmake/MppUtil)

include(CMakePackageConfigHelpers)
write_basic_package_version_file("MppUtilVersion.cmake"
  VERSION ${MppUtil_VERSION}
  COMPATIBILITY SameMajorVersion)
configure_file(cmake/modules/MppUtilConfig.cmake.in MppUtilConfig.cmake @ONLY)

install(
  FILES
    ${PROJECT_BINARY_DIR}/MppUtilConfig.cmake
    ${PROJECT_BINARY_DIR}/MppUtilVersion.cmake
  DESTINATION
    lib/cmake/MppUtil)

install(
  FILES
    ${CMAKE_SOURCE_DIR}/cmake/modules/FindShmem.cmake
    ${CMAKE_SOURCE_DIR}/cmake/modules/FindCrayPE.cmake
  DESTINATION
    lib/cmake/modules)

# Create mpp_utilV4.pc and, as needed, mpp_utilV4_prof.pc.
set(COMM_LDFLAGS $ENV{COMM_LDFLAGS})
get_target_property(PC_PTHREAD_LIBS Threads::Threads INTERFACE_LINK_LIBRARIES)
if(NOT PC_PTHREAD_LIBS)
  set(PC_PTHREAD_LIBS "")
endif()

if (MPP_USE_SHMEM AND SHMEM_LIBRARIES)
  set(PC_SHMEM_LIBS "")
  foreach (lib IN LISTS SHMEM_LIBRARIES)
    string(APPEND PC_SHMEM_LIBS "-l${lib} ")
  endforeach()
endif()
if (MPP_USE_MPI AND MPI_C_LIBRARIES)
  set(PC_MPI_LIBS "")
  foreach (lib IN LISTS MPI_C_LIBRARIES)
    if (EXISTS ${lib})
      string(APPEND PC_MPI_LIBS "${lib} ")
    else()
      string(APPEND PC_MPI_LIBS "-l${lib} ")
    endif()
  endforeach()
endif()

# Configure and install the pkg-config file for pkg-config users
configure_file(config/mpp_utilV4.pc.in mpp_utilV4.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/mpp_utilV4.pc
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
        DESTINATION lib/pkgconfig)
if (MPP_ENABLE_PROFILING)
  configure_file(config/mpp_utilV4_prof.pc.in mpp_utilV4_prof.pc @ONLY)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/mpp_utilV4_prof.pc
          PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
          DESTINATION lib/pkgconfig)
endif()
if (MPP_ENABLE_SORTNP)
  configure_file(config/mpp_utilV4_sortnp.pc.in mpp_utilV4_sortnp.pc @ONLY)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/mpp_utilV4_sortnp.pc
          PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
          DESTINATION lib/pkgconfig)
endif()

# Utility applications
add_executable(mppcksum src/mppcksum.c src/fletcher64.c)
add_executable(mppcp src/mppcp.c)
add_executable(mpp4_stragglers test/test_stragglers.c)
add_executable(mppbcast src/mppbcast.c)
add_executable(mpp4_do_tasks src/do_tasks.c)

foreach(app IN ITEMS mppcp mpp4_stragglers mppbcast mpp4_do_tasks)
  target_compile_options_with_check(${app} C PRIVATE ${MPP_CFLAGS})
  target_link_libraries(${app} MppUtil)
endforeach()
# Suppress deprecation warnings for SHA-256 in mppcksum 
set(MPP_CFLAGS_QUIET "${MPP_CFLAGS};-Wno-deprecated-declarations")
target_compile_options_with_check(mppcksum C PRIVATE ${MPP_CFLAGS_QUIET})
target_link_libraries(mppcksum MppUtil)

if (OpenSSL_FOUND)
  target_link_libraries(mppcksum OpenSSL::Crypto)
  # Static OpenSSL on MPPs doesn't automatically pull in -ldl
  if (CRAY_MPP)
    target_link_libraries(mppcksum dl)
  endif()
endif()

install(TARGETS mppbcast mppcp mppcksum mpp4_stragglers mpp4_do_tasks RUNTIME DESTINATION bin)

if (BUILD_DOCUMENTATION)
  add_subdirectory(doc)
endif()

# Build the test programs if desired
if (BUILD_TESTING)

  # Builds tests named 'mpp4_<name>' from source files named 'test_<name>.c'
  foreach(_TEST_PROG IN ITEMS file exit collect startup
      marathon barriers wait alltoall alltoallv atomics jobs threadsafety
      jobs2 int_list debug_barrier)
    add_executable(mpp4_${_TEST_PROG} test/test_${_TEST_PROG}.c)
    target_include_directories(mpp4_${_TEST_PROG} PUBLIC include/)
    target_compile_options_with_check(mpp4_${_TEST_PROG} C PRIVATE ${MPP_CFLAGS})
    target_link_libraries(mpp4_${_TEST_PROG} MppUtil)
  endforeach()

  add_executable(mpp4_test test/test_main.c)
  target_compile_options_with_check(mpp4_test C PRIVATE
    ${MPP_CFLAGS} -Wno-format-zero-length)
  target_link_libraries(mpp4_test MppUtil)

  if (MPP_ENABLE_PROFILING)
    add_executable(mpp4_profile test/test_profile.c)
    target_link_libraries(mpp4_profile Prof)
    add_executable(mpp4_test_prof test/test_main.c)
    target_compile_options_with_check(mpp4_test_prof C PRIVATE
      ${MPP_CFLAGS} -Wno-format-zero-length)
    target_link_libraries(mpp4_test_prof Prof)
  endif()

  add_executable(mpp4_cpp test/test_cpp.cpp)
  target_compile_options_with_check(mpp4_cpp CXX PRIVATE ${MPP_CFLAGS})
  target_link_libraries(mpp4_cpp MppUtil)

  # We don't want to use the deprecated MPI-C++ bindings if we're building
  # this test with an MPI backend
  if (MPI_FOUND)
    target_compile_definitions(mpp4_cpp PRIVATE OMPI_SKIP_MPICXX)
  endif()

  enable_testing()

  # The following tests determine success/failure status based on exit codes.
  # Success is defined by CMake as a zero exit code; failure, nonzero.
  set(SMA_SYMMETRIC_SIZE "2147483648")
  if(MPP_SINGLE_NODE) # If have srun, this will use srun, else will be an empty string.
    set(NODES 1)
    set(TASKS_PER_NODE 1)
    set(ENVIRONMENT_VARIABLES "")
  else()
    set(NODES ${TESTING_NODES})
    set(TASKS_PER_NODE ${TESTING_PES_PER_NODE})
    set(ENVIRONMENT_VARIABLES "SMA_SYMMETRIC_SIZE=${SMA_SYMMETRIC_SIZE};SHMEM_SYMMETRIC_SIZE=${SMA_SYMMETRIC_SIZE}")
  endif()

  # Single-thread PE tests
  add_test_detailed(startup3            $<TARGET_FILE:mpp4_startup> 3
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(startup5            $<TARGET_FILE:mpp4_startup> 5
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(basic_functionality $<TARGET_FILE:mpp4_test>
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(threadsafety        $<TARGET_FILE:mpp4_threadsafety>
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(alltoall:small1     $<TARGET_FILE:mpp4_alltoall> -a 1 -n 5  -i 1k
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(alltoall:autotune   $<TARGET_FILE:mpp4_alltoall> -a 1 -n 4k -i 1k
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(alltoall:vendor1    $<TARGET_FILE:mpp4_alltoall> -a 0 -n 5  -i 1k -c 1
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(alltoallv           $<TARGET_FILE:mpp4_alltoallv>
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(profile1            $<TARGET_FILE:mpp4_profile>
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES} VPROF_DETAIL=0 VPROF_SUMMARY=1
                    STDOUT_PASS_REGEX "PE0_module.*prof_PE0_sample.*PROF_OP_ALLOC.*VPROF_SYNC_START")
  add_test_detailed(debug_barrier_0     $<TARGET_FILE:mpp4_debug_barrier> 0
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    # this just needs to run to completion
                    EXIT_STATUS 0)
  # Test debug barrier failure cases only when using multiple nodes
  if (NOT MPP_SINGLE_NODE)
    add_test_detailed(debug_barrier_1     $<TARGET_FILE:mpp4_debug_barrier> 1
                      NODES ${NODES}
                      TASKS_PER_NODE ${TASKS_PER_NODE}
                      STDOUT_PASS_REGEX
                        "PE  *0: debug_barrier_fcn> ERROR\\(4\\)"
                        "PE  *1: debug_barrier_fcn> ERROR\\(2\\)"
                        "PE  *1: debug_barrier_fcn> ERROR\\(4\\)"
                        "PE  *2: debug_barrier_fcn> ERROR\\(2\\)"
                        "PE  *0: debug_barrier_fcn> inconsistent with next PE 1"
                        "PE  *1: debug_barrier_fcn> inconsistent with prev PE 0"
                        "PE  *1: debug_barrier_fcn> inconsistent with next PE 2"
                        "PE  *2: debug_barrier_fcn> inconsistent with prev PE 1"
                      EXIT_STATUS 1)
    add_test_detailed(debug_barrier_2     $<TARGET_FILE:mpp4_debug_barrier> 2
                      NODES ${NODES}
                      TASKS_PER_NODE ${TASKS_PER_NODE}
                      STDOUT_PASS_REGEX
                        "PE  *0: debug_barrier_fcn> ERROR\\(4\\)"
                        "PE  *1: debug_barrier_fcn> ERROR\\(2\\)"
                        "PE  *8: debug_barrier_fcn> ERROR\\(4\\)"
                        "PE  *9: debug_barrier_fcn> ERROR\\(2\\)"
                        "PE  *0: debug_barrier_fcn> inconsistent with next PE 1"
                        "PE  *1: debug_barrier_fcn> inconsistent with prev PE 0"
                        "PE  *8: debug_barrier_fcn> inconsistent with next PE 9"
                        "PE  *9: debug_barrier_fcn> inconsistent with prev PE 8"
                      EXIT_STATUS 1)
  endif()
  # These tests deadlock with MPI
  if (MPP_USE_SHMEM)
    add_test_detailed(debug_barrier_3     $<TARGET_FILE:mpp4_debug_barrier> 3
                      NODES ${NODES}
                      TASKS_PER_NODE ${TASKS_PER_NODE}
                      STDOUT_PASS_REGEX
                        "PE  *1: debug_barrier_fcn> ERROR\\(1\\)"
                        "PE  *1: debug_barrier_fcn> ERROR\\(3\\)"
                        "PE  *1: debug_barrier_fcn> exiting since prev PE 0 did not set prev_id"
                        "PE  *1: debug_barrier_fcn> exiting since next PE 2 did not set next_id"
                      EXIT_STATUS 1)
    add_test_detailed(debug_barrier_4     $<TARGET_FILE:mpp4_debug_barrier> 4
                      NODES ${NODES}
                      TASKS_PER_NODE ${TASKS_PER_NODE}
                      STDOUT_PASS_REGEX
                        "PE  *1: debug_barrier_fcn> ERROR\\(1\\)"
                        "PE  *8: debug_barrier_fcn> ERROR\\(3\\)"
                        "PE  *1: debug_barrier_fcn> exiting since prev PE 0 did not set prev_id"
                        "PE  *8: debug_barrier_fcn> exiting since next PE 9 did not set next_id"
                      EXIT_STATUS 1)
  endif()

  if(NOT MPP_USE_MPI)
    add_test_detailed(alltoall:vendor2
      $<TARGET_FILE:mpp4_alltoall> -a 0 -i 1k -c 1 -n 4k
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  endif()

  if(MPP_USE_SHMEM AND (SHMEM_VERSION VERSION_LESS 1.3))
    set_tests_properties(${alltoall:vendor1} ${alltoall:vendor2}
      PROPERTIES WILL_FAIL TRUE)
  endif()

  if (MPP_ENABLE_SORTNP AND (NOT MPP_USE_MPI))
    add_test_detailed(sortnp
      $<TARGET_FILE:mpp4_sortnp> -m 96m
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  endif()

  # Global-exit tests
  add_test_detailed(exit2 $<TARGET_FILE:mpp4_exit> 2
                    EXIT_STATUS 99
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  add_test_detailed(exit7 $<TARGET_FILE:mpp4_exit> 7
                    EXIT_STATUS 1
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT ${ENVIRONMENT_VARIABLES})

  # Pedantic tests: These tests generally have issues on multiple SHMEM
  # implementations, which makes them ill-suited for general testing.
  if(MPP_PEDANTIC_TESTS)
    # Implementations that rely solely on PMI[2]_Abort to implement
    # shmem_global_exit will fail this test, as PMI[2]_Abort ignores
    # a zero-valued exit code.  Implementations that use PMIx_Abort
    # generally work, as do implementations designed specifically to
    # handle this case.
    add_test_detailed(exit6 $<TARGET_FILE:mpp4_exit> 6
                      NODES ${NODES}
                      TASKS_PER_NODE ${TASKS_PER_NODE}
                      ENVIRONMENT ${ENVIRONMENT_VARIABLES})
  endif()

  # Threaded PE tests
  if(Loom_FOUND AND (NOT MPP_USE_MPI))
    if(MPP_SINGLE_NODE)
      set(TASKS 1)
    else()
      set(TASKS ${NODES})
    endif()
    set(CPUS_PER_TASK -1)

    add_test_detailed(loom $<TARGET_FILE:mpp4_loom>
                      TASKS ${TASKS}
                      CPUS_PER_TASK ${CPUS_PER_TASK}
                      ENVIRONMENT ${ENVIRONMENT_VARIABLES})

    if (MPP_ENABLE_SORTNP)
      add_test_detailed(sortnp_mt $<TARGET_FILE:mpp4_sortnp> -m 96m
                        TASKS ${TASKS}
                        CPUS_PER_TASK ${CPUS_PER_TASK}
                        ENVIRONMENT ${ENVIRONMENT_VARIABLES})
    endif()
  endif()
endif()
