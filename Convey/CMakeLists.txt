cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(Convey VERSION 0.8.2 LANGUAGES C
        DESCRIPTION "Conveyor Library")

# For autotools compatibility with generate_file
set(PACKAGE_NAME    ${PROJECT_NAME}    CACHE INTERNAL "")
set(PACKAGE_VERSION ${PROJECT_VERSION} CACHE INTERNAL "")

include(CMakePushCheckState)
include(FindPackageOrTarget)
include(CheckCSourceCompiles)

# OPENFLAME macros
include(POD)
include(ConfigCheckHelpers)
include(target_compile_options_with_check)
include(add_test_detailed)

option(CONVEY_WITH_MPP   "Build with MppUtil"        OFF)
option(CONVEY_WITH_SHMEM "Build with SHMEM"          OFF)
option(CONVEY_WITH_MPI   "Build with MPI"            OFF)
option(CONVEY_COMM_NONE  "Build without parallelism" OFF)
option(CONVEY_ENABLE_NONBLOCKING "Enable nonblocking puts" ON)
option(CONVEY_ENABLE_PROFILING "Enable profiling (requires MPP)" OFF)

set(CONVEY_BUFFER_SIZE 10000 CACHE STRING "")

set(CONVEY_CFLAGS "-Wno-parentheses;-Wno-unused;-Wwrite-strings"
  CACHE STRING "Compiler flags for Convey sources")
mark_as_advanced(FORCE CONVEY_CFLAGS)

# This variable is made for holding the compiler definitions.
set(DEFINITIONS "")

if(CONVEY_ENABLE_PROFILING AND NOT CONVEY_WITH_MPP)
  message(FATAL_ERROR "MPP required for profiling")
endif(CONVEY_ENABLE_PROFILING AND NOT CONVEY_WITH_MPP)

ensure_headers_exist(inttypes.h unistd.h stdalign.h)
ensure_types_exist(uint64_t int64_t)

# If no backend is selected, default to CONVEY_WITH_MPP
#
# This is the CMake default for Convey as part of OPENFLAME.  The
# standalone Convey package (via autotools) has a different default.
if(NOT(CONVEY_WITH_MPP OR CONVEY_WITH_SHMEM OR CONVEY_WITH_MPI OR CONVEY_COMM_NONE))
  set(CONVEY_WITH_MPP ON CACHE BOOL "Build with MppUtil" FORCE)
endif()

# Check MPP targets to look for shmem or mpi
if(CONVEY_WITH_MPP)
  find_package_or_target(Actimer Actimer::actimer REQUIRED)
  find_package_or_target(MppUtil MppUtil::MppUtil REQUIRED)
  if(CONVEY_ENABLE_PROFILING)
    if(NOT TARGET MppUtil::Prof)
      message(FATAL_ERROR
        "Missing MppUtil::Prof; MppUtil must be rebuilt with profiling."
        )
    endif(NOT TARGET MppUtil::Prof)
  endif()
  set(CONVEY_WITH_SHMEM ${MPP_USE_SHMEM} CACHE BOOL "Build with SHMEM" FORCE)
  set(CONVEY_WITH_MPI   ${MPP_USE_MPI}   CACHE BOOL "Build with MPI"   FORCE)
  if(CONVEY_WITH_SHMEM)
    set(PROG_MODEL MPP_UTIL/SHMEM)
  elseif(CONVEY_WITH_MPI)
    set(PROG_MODEL MPP_UTIL/MPI)
  else()
    set(PROG_MODEL MPP_UTIL)
  endif()
else()
  if(CONVEY_WITH_SHMEM)
    set(PROG_MODEL SHMEM)
    set(MPP_RAW_SHMEM TRUE)
    find_package(Shmem REQUIRED)
  elseif(CONVEY_WITH_MPI)
    set(PROG_MODEL MPI)
    set(MPP_RAW_MPI TRUE)
    find_package(MPI REQUIRED)
  else()
    set(PROG_MODEL None)
  endif()
endif()



cmake_push_check_state()

ensure_headers_exist(stdatomic.h)
set(CMAKE_EXTRA_INCLUDE_FILES stdatomic.h stdint.h)
check_type_size("_Atomic uint64_t" HAVE__ATOMIC_UINT64_T)
if(NOT HAVE__ATOMIC_UINT64_T)
  message(FATAL_ERROR "Atomic uint64_t is missing.")
endif()

cmake_reset_check_state()

set(CMAKE_REQUIRED_FLAGS "-march=${OPENFLAME_TARGET_ARCH}")
check_c_source_compiles("
#include <stdatomic.h>
#if ATOMIC_LLONG_LOCK_FREE
#endif
int main(void) {
  _Atomic long long foo;
  atomic_store(&foo, 1);
  return 0;
}
" HAVE_USABLE_ATOMICS)

check_c_source_compiles("
#include <x86intrin.h>
int main(void) {
  __m128i x = _mm_setzero_si128();
  x = _mm_alignr_epi8(x, x, 1);
  return _mm_cvtsi128_si64(x);
}
" HAVE_SSSE3)

check_c_source_compiles("
#include <x86intrin.h>
int main(void) {
  __m256i x = _mm256_setzero_si256();
  return _mm256_movemask_epi8(_mm256_add_epi32(x, x));
}
" HAVE_AVX2)

check_c_source_compiles("
#include <x86intrin.h>
int main(void) {
  return _pext_u64(0, 0);
}
" HAVE_BMI2)

cmake_pop_check_state()
unset(CMAKE_REQUIRED_FLAGS)

if(BUILD_DOCUMENTATION)
  set(SOURCES_FOR_DOXYGEN narrative.h convey.h convey_alc8r.h convey_codec.h biconvey.h)
  set(OPTIONS_FOR_DOXYGEN USE_STAMP_FILE)
  set(DOXYGEN_EXAMPLE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/examples)
  include(Doxygen)
  add_subdirectory(doc)
endif(BUILD_DOCUMENTATION)

check_symbol_exists(gethostname unistd.h HAVE_GETHOSTNAME)
check_symbol_exists(optreset    unistd.h HAVE_OPTRESET)

cmake_push_check_state()
set(CMAKE_REQUIRED_LIBRARIES m)
check_symbol_exists(sqrt "math.h" HAVE_MATH_LIB)
if(NOT HAVE_MATH_LIB)
  message(FATAL_ERROR "Math lib is missing.")
endif(NOT HAVE_MATH_LIB)
cmake_pop_check_state()

cmake_pop_check_state()

if(CONVEY_WITH_SHMEM)
  cmake_policy(SET CMP0075 NEW)
  cmake_push_check_state()
  list(APPEND CMAKE_REQUIRED_LIBRARIES Shmem::shmem)
  foreach(symbol IN ITEMS
          putmem_nbi
          free
          align
          ptr
          global_exit)
    string(TOUPPER ${symbol} UPPER_SYMBOL)
    check_symbol_exists(shmem_${symbol} "shmem.h" HAVE_SHMEM_${UPPER_SYMBOL})
  endforeach()
  foreach(symbol IN ITEMS
          alltoallv
          putmem_signal)
    string(TOUPPER ${symbol} UPPER_SYMBOL)
    check_symbol_exists(
      shmemx_${symbol} "shmem.h;shmemx.h" HAVE_SHMEMX_${UPPER_SYMBOL})
  endforeach()
  cmake_pop_check_state()
endif(CONVEY_WITH_SHMEM)

message(STATUS
  "${PROJECT_NAME} ${PROJECT_VERSION}
   Programming Model : ${PROG_MODEL}
   MPP Profiling.....: ${CONVEY_ENABLE_PROFILING}
   Convey_CFLAGS.....: ${CONVEY_CFLAGS}
   OpenFlame_CFLAGS..: ${OPENFLAME_CFLAGS}"
  )

# Append the OpenFlame compiler flags to the library flags
set(CONVEY_CFLAGS "${OPENFLAME_CFLAGS};${CONVEY_CFLAGS}")

if(CONVEY_WITH_MPP)
  set(HAVE_MPP_UTIL ${CONVEY_WITH_MPP})
endif(CONVEY_WITH_MPP)

list(APPEND DEFINITIONS HAVE_CONFIG_H=1)
set(ENABLE_PROFILING   ${CONVEY_ENABLE_PROFILING})
set(ENABLE_NONBLOCKING ${CONVEY_ENABLE_NONBLOCKING})
configure_file(config.h.in config.h)

#
# End autoconf section
#

#
# Start Automake Section
#
find_package(Cases REQUIRED)
configure_file_with_cases(accel.c accel_x.c -E ${CMAKE_CURRENT_SOURCE_DIR})
set(CODELET_SRCS accel_x.c)

include_directories($<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
                    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
                    $<INSTALL_INTERFACE:${CMAKE_INSTALL_PREFIX}>)
add_library(convey
            biconvey.c
            bisimple.c
            bitensor.c
            circle.c
            codata.c
            common.c
            convey.c
            elastic.c
            packer.c
            porter.c
            simple.c
            squeeze.c
            tensor.c
            trivial.c
            ${CODELET_SRCS})

target_compile_definitions(convey PRIVATE ${DEFINITIONS})
target_compile_options(convey PUBLIC ${CONVEY_CFLAGS})
target_compile_options_with_check(convey C PRIVATE ${CONVEY_CFLAGS})
target_link_options(convey PUBLIC ${CONVEY_CFLAGS})

if(CONVEY_WITH_SHMEM)
  target_sources(convey PRIVATE putport.c)
endif(CONVEY_WITH_SHMEM)

if(CONVEY_WITH_MPI)
  target_sources(convey PRIVATE mpiport.c)
endif(CONVEY_WITH_MPI)

if(CONVEY_WITH_MPP)
  target_link_libraries(convey PUBLIC MppUtil::MppUtil)
  if(CONVEY_ENABLE_PROFILING)
    target_link_libraries(convey PUBLIC MppUtil::Prof)
  endif(CONVEY_ENABLE_PROFILING)
else()
  if(CONVEY_WITH_SHMEM)
    target_sources(convey PRIVATE mpp2shmem.c)
    target_link_libraries(convey PUBLIC Shmem::shmem)
  elseif(CONVEY_WITH_MPI)
    target_sources(convey PRIVATE mpp2mpi.c)
    target_link_libraries(convey PUBLIC MPI::MPI_C)
  else()
    target_sources(convey PRIVATE mpp2nil.c)
  endif()
endif()

set(REQUIREMENTS "")
if(CONVEY_WITH_MPP)
  set(REQUIREMENTS "mpp_utilV4, actimer")
endif()
set(prefix     ${CMAKE_INSTALL_PREFIX})
set(libdir     ${CMAKE_INSTALL_PREFIX}/lib)
set(includedir ${CMAKE_INSTALL_PREFIX}/include)
configure_file(convey.pc.in convey.pc @ONLY)
install(
  FILES       ${CMAKE_CURRENT_BINARY_DIR}/convey.pc
  PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
  DESTINATION lib/pkgconfig)

install(TARGETS convey
        EXPORT ConveyTargets
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib/share)

install(
  EXPORT      ConveyTargets
  NAMESPACE   Convey::
  FILE        ConveyTargets.cmake
  DESTINATION lib/cmake/${PROJECT_NAME})

if(BUILD_TESTING)
  add_executable(alltoallv alltoallv.c a2a_align.c a2a_apps.c a2a_basic.c)
  target_compile_definitions(alltoallv PRIVATE ${DEFINITIONS})
  target_compile_options_with_check(alltoallv C PRIVATE
    ${CONVEY_CFLAGS} -Wno-deprecated-declarations)
  target_sources(alltoallv PRIVATE alltoallv.h bolite.h convey.h)
  target_link_libraries(alltoallv convey m)

  foreach(example IN ITEMS histo gather bigather meld)
    add_executable(${example} examples/${example}.c)
    target_compile_definitions(${example} PRIVATE ${DEFINITIONS})
    target_compile_options_with_check(${example} C PRIVATE
      ${CONVEY_CFLAGS} -Wno-deprecated-declarations)
    target_sources(${example} PRIVATE examples/example.h bolite.h convey.h)
    target_link_libraries(${example} convey)
  endforeach()
  target_link_libraries(histo m)
  set_target_properties(histo  PROPERTIES OUTPUT_NAME histogram)
  set_target_properties(gather PROPERTIES OUTPUT_NAME indexgather)

  # Parallel test where Slurm is required
  if(SRUN_PROG AND SINFO_PROG)
    math(EXPR CONVEY_TEST_TASKS "(${TOTAL_TASKS} / 24) * 24")
  else()
    set(CONVEY_TEST_TASKS 24)
  endif()
  # The following tests require 24*n tasks
  add_test_detailed(histogram histo TASKS ${CONVEY_TEST_TASKS})
  add_test_detailed(indexgather gather TASKS ${CONVEY_TEST_TASKS})
  add_test_detailed(bigather bigather TASKS ${CONVEY_TEST_TASKS})

  set(ALLTOALL_BIN alltoallv)
  foreach(test IN ITEMS test_simple test_tensor test_elastic)
    configure_file(${test}.in ${test})
    add_test_detailed(${test} ${test} TASKS ${CONVEY_TEST_TASKS} TIMEOUT 75)
  endforeach()

  # Rounding down to the next power of 2
  function(flp_two input_value output_variable)
    set(x ${input_value})
     math(EXPR x "${x} | (${x} >>  1)")
     math(EXPR x "${x} | (${x} >>  2)")
     math(EXPR x "${x} | (${x} >>  4)")
     math(EXPR x "${x} | (${x} >>  8)")
     math(EXPR x "${x} | (${x} >> 16)")
     math(EXPR x "${x} - (${x} >>  1)")
    set(${output_variable} ${x} PARENT_SCOPE)
  endfunction()

  # Parallel test where Slurm is required
  if(SRUN_PROG AND SINFO_PROG)
    # Meld require NPES ==2^N
    # Calculate the nearest (lower) power of 2 for Meld test
    flp_two(${TOTAL_TASKS} MELD_TASKS)
  else()
    set(CONVEY_TEST_TASKS 16)
  endif()
  add_test_detailed(meld meld TASKS ${MELD_TASKS} TIMEOUT 30) # meld requires NPES == 2^N
endif()

install(
  FILES
    biconvey.h
    biconvey_impl.h
    convey.h
    convey_alc8r.h
    convey_codec.h
    convey_impl.h
  DESTINATION
    include)

include(CMakePackageConfigHelpers)
write_basic_package_version_file("${PROJECT_NAME}Version.cmake"
                                 VERSION
                                 ${PROJECT_VERSION}
                                 COMPATIBILITY
                                 SameMajorVersion)
configure_package_config_file(${PROJECT_NAME}Config.cmake.in
                              ${PROJECT_NAME}Config.cmake
                              INSTALL_DESTINATION
                              lib/cmake/${PROJECT_NAME})
install(
  FILES
    ${PROJECT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
    ${PROJECT_BINARY_DIR}/${PROJECT_NAME}Version.cmake
  DESTINATION
    lib/cmake/${PROJECT_NAME})
