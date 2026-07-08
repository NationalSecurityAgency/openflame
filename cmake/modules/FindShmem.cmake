# Find a shmem implementation and define an INTERFACE target "shmem"
#
# If successful, this module will define:
#   - HAVE_SHMEM_H
#   - HAVE_SHMEM
#   - * SHMEM_COMPILER
#   - * SHMEM_INCLUDE_PATH
#   - * SHMEM_LIBRARY_PATH
#   - * SHMEM_LIBRARIES
#
# NOTE: if a compiler driver that supports shmem (such as oshcc or
# Cray's cc) is used by the calling module, then a shmem interface
# target will be created, the shmem feature checks will be
# performed and SHMEM_FOUND will be TRUE, but the variables with a '*'
# will not be set. However, if the '*' variables are set, they
# will be cached internally.
#
# It will also query the implementation to detect the presence of
# several common OpenSHMEM functions and vendor extensions:
#   - HAVE_SHMEM_INIT
#   - HAVE_START_PES
#   - HAVE_SHMEM_GLOBAL_EXIT  (will add -D_SGI_SOURCE if required)

cmake_minimum_required(VERSION 3.26.3 FATAL_ERROR)

find_package(PkgConfig QUIET)

include(CheckCCompilerFlag)
include(CheckIncludeFile)
include(CheckLibraryExists)
include(CheckSymbolExists)
include(FindPackageHandleStandardArgs)
include(CMakePushCheckState)
include(TryCompileRun)
include(helper)

# Set CMP0075 so check_include_file[s] honors CMAKE_REQUIRED_LIBRARIES
cmake_policy(SET CMP0075 NEW)

function(debug)
  get_filename_component(filename ${CMAKE_CURRENT_LIST_FILE} NAME)
  list(GET ARGV 0 name)
  if (DEFINED ${name})
    message(DEBUG "${filename}> ${name}=${${name}}")
  else()
    message(DEBUG "${filename}> ${ARGN}")
  endif()
endfunction()

# If we're on a Cray MPP, look for and build a CrayPE target.
if(DEFINED ENV{CRAYPE_VERSION})
  find_package(CrayPE)
endif()

if(NOT (TARGET Shmem::shmem))

  # Check one: does CMAKE_C_COMPILER supports SHMEM already?
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_QUIET TRUE)
  check_include_file("shmem.h" HAVE_SHMEM_H)
  check_library_exists("" shmem_init "" HAVE_SHMEM)
  cmake_pop_check_state()
  if(HAVE_SHMEM_H AND HAVE_SHMEM)
    set(NATIVE_SHMEM TRUE CACHE BOOL "Internal value; do not modify")
  else()
    set(NATIVE_SHMEM FALSE CACHE BOOL "Internal value; do not modify")
  endif()
  mark_as_advanced(NATIVE_SHMEM)

  if(NATIVE_SHMEM)
    debug("Using native SHMEM")
    add_library(Shmem::shmem INTERFACE IMPORTED GLOBAL)
    # The following is a Cray PE 'cc'-specific flag that adds RPATH
    # entries for dynamic libraries.  We need to add this to the
    # Shmem::shmem target (vs. CrayPE) because the NATIVE_SHMEM mode
    # doesn't depend on the CrayPE target.
    check_c_compiler_flag("-add-rpath" flag_valid)
    if(flag_valid)
      if(${CMAKE_VERSION} VERSION_LESS 3.26)
        target_link_libraries(Shmem::shmem INTERFACE "-add-rpath")
      else()
        target_link_options(Shmem::shmem INTERFACE "-add-rpath")
      endif()
    endif()

  elseif(CrayPE_FOUND)
    # Check two: Can we find SHMEM if we link with the CrayPE target?
    debug("Using CrayPE")
    unset(HAVE_SHMEM_H)
    unset(HAVE_SHMEM)
    unset(HAVE_SHMEM_H CACHE)
    unset(HAVE_SHMEM   CACHE)
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_QUIET TRUE)
    set(CMAKE_REQUIRED_LIBRARIES CrayPE)
    check_include_file("shmem.h" HAVE_SHMEM_H)
    check_library_exists(sma shmem_init "" HAVE_SHMEM)
    cmake_pop_check_state()
    if(NOT (TARGET CrayPE))
      message(FATAL_ERROR "CrayPE library target not found")
    endif()
    if((TARGET CrayPE) AND (NOT HAVE_SHMEM))
      if (Shmem_FIND_REQUIRED)
        message(FATAL_ERROR "CrayPE found, but not Shmem; try 'module load cray-shmem'")
      endif()
    else()
      add_library(Shmem::shmem INTERFACE IMPORTED GLOBAL)
      target_link_libraries(Shmem::shmem INTERFACE CrayPE sma)
    endif()
    unset(HAVE_SHMEM_H)
    unset(HAVE_SHMEM)
    unset(HAVE_SHMEM_H CACHE)
    unset(HAVE_SHMEM   CACHE)

  else ()

    # Check two: can we find an OpenSHMEM compiler to query?
    set(_SHMEM_COMPILER_NAMES oshcc cc)
    set(_SHMEM_COMPILER_TEST_FLAGS "-showme:version" "-showme" "-show" "--cray-print-opts")
    foreach(_SHMEM_COMPILER IN LISTS _SHMEM_COMPILER_NAMES)
      foreach(_TEST_FLAG IN LISTS _SHMEM_COMPILER_TEST_FLAGS)
        _check_compiler_flag ("${_SHMEM_COMPILER}" "${_TEST_FLAG}" SUCCESS)
        if(SUCCESS)
          set(SHMEM_COMPILER "${_SHMEM_COMPILER}")
          set(TEST_FLAG "${_TEST_FLAG}")
          break()
        endif()
      endforeach(_TEST_FLAG)
      if(SUCCESS)
        break()
      endif()
    endforeach (_SHMEM_COMPILER)

    # If we found OSHMEM...
    if (("${SHMEM_COMPILER}" STREQUAL "oshcc") AND
        ("${TEST_FLAG}" STREQUAL "-showme:version"))
      debug("Using 'oshcc -showme:<tag>'")

      # Get include directories
      _get_compiler_output ("${SHMEM_COMPILER}" "-showme:incdirs" _INCDIRS)
      _listify (_INCDIRS SHMEM_INCLUDE_PATH)

      # Get link directories
      _get_compiler_output ("${SHMEM_COMPILER}" "-showme:libdirs" _LIBDIRS)
      _listify (_LIBDIRS SHMEM_LIBRARY_PATH)
      list(FILTER SHMEM_LIBRARY_PATH EXCLUDE REGEX "/usr/lib(64)?")

      # Get libraries
      _get_compiler_output ("${SHMEM_COMPILER}" "-showme:libs" _LIBS)
      _listify (_LIBS _LIBS)
      _build_library_list (_LIBS "${SHMEM_LIBRARY_PATH}"
        SHMEM_LIBRARIES HAVE_SHMEM)
    endif () # OSHMEM

    # If we found -showme (SOS, an old OSHMEM) or -show (MPT)...
    if (("${SHMEM_COMPILER}" STREQUAL "oshcc") AND
        (("${TEST_FLAG}" STREQUAL "-showme") OR ("${TEST_FLAG}" STREQUAL "-show")))
      debug("Using 'oshcc -show'")
      _get_compiler_output ("${SHMEM_COMPILER}" "${TEST_FLAG}" _FLAGS)
      _listify (_FLAGS _FLAGS)
      list (REMOVE_AT _FLAGS 0)

      # Get include directories
      _filter_replace ("${_FLAGS}" "-I" SHMEM_INCLUDE_PATH)

      # Get link directories
      _filter_replace ("${_FLAGS}" "-L" SHMEM_LIBRARY_PATH)

      # Get libraries
      _filter_replace ("${_FLAGS}" "-l" _LIBS)
      _build_library_list (_LIBS "${SHMEM_LIBRARY_PATH}"
        SHMEM_LIBRARIES HAVE_SHMEM)
    endif () # SOS, old OSHMEM, MPT

    if (SHMEM_COMPILER AND TEST_FLAG)
      # Check two succeeded, create the target
      debug(SHMEM_INCLUDE_PATH)
      debug(SHMEM_LIBRARY_PATH)
      debug(SHMEM_LIBRARIES)
      add_library(Shmem::shmem INTERFACE IMPORTED GLOBAL)
      target_include_directories(Shmem::shmem INTERFACE ${SHMEM_INCLUDE_PATH})
      target_link_directories(Shmem::shmem INTERFACE ${SHMEM_LIBRARY_PATH})
      target_link_libraries(Shmem::shmem INTERFACE ${SHMEM_LIBRARIES})
    else()
      # Check three: query the user's environment, under the assumption
      # they have a shmem environment module loaded.
      debug("Using user environment")
      find_path(SHMEM_INCLUDE_PATH shmem.h PATHS ENV CPATH)
      find_library(SHMEM_LIBRARIES sma shmem PATHS ENV LIBRARY_PATH)

      if (SHMEM_INCLUDE_PATH AND SHMEM_LIBRARIES)
        set(SHMEM_LIBRARY_PATH $ENV{LIBRARY_PATH})
        set(CMAKE_REQUIRED_INCLUDES ${SHMEM_INCLUDE_PATH})
        set(CMAKE_REQUIRED_LIBRARIES ${SHMEM_LIBRARIES})

        add_library(Shmem::shmem INTERFACE IMPORTED GLOBAL)
        target_include_directories(Shmem::shmem INTERFACE ${SHMEM_INCLUDE_PATH})
        target_link_libraries(Shmem::shmem INTERFACE ${SHMEM_LIBRARIES})
        target_compile_definitions(Shmem::shmem INTERFACE ${SHMEM_DEFINITIONS})

        # XXX HACK.  CMake won't set rpath for libraries it thinks are
        # system libraries (as determined by what's in LIBRARY_PATH, so
        # we need to do it ourselves.
        target_link_libraries(Shmem::shmem INTERFACE $ENV{COMM_LDFLAGS})

        if(NOT SHMEM_USABLE)
          # We've found a shmem library but it's not usable because we can't
          # find shmem_n_pes.  Check to see if we need to also link against
          # MPI
          find_library(SHMEM_ADDL_LIBRARIES mpi PATHS ENV LIBRARY_PATH)

          set(CMAKE_REQUIRED_LIBRARIES ${SHMEM_LIBRARIES})
          list(APPEND CMAKE_REQUIRED_LIBRARIES ${SHMEM_ADDL_LIBRARIES})
          check_symbol_exists(shmem_n_pes shmem.h SHMEM_REQUIRES_MPI)

          if(SHMEM_REQUIRES_MPI)
            set(HAVE_SHMEM 1)
            target_link_libraries(Shmem::shmem INTERFACE ${SHMEM_ADDL_LIBRARIES})
          endif()
        endif()
      endif()
    endif()
  endif()

endif(NOT (TARGET Shmem::shmem))

unset(HAVE_SHMEM_H)
unset(HAVE_SHMEM)
unset(HAVE_SHMEM_H CACHE)
unset(HAVE_SHMEM   CACHE)
if(TARGET Shmem::shmem)
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_LIBRARIES Shmem::shmem)
  check_include_file("shmem.h" HAVE_SHMEM_H)
  check_library_exists("" shmem_init "" HAVE_SHMEM)
  cmake_pop_check_state()
endif()

# If shmem has been found, let's try to get the vendor string and do
# some feature checks
if(HAVE_SHMEM_H AND HAVE_SHMEM)
  if(NOT (TARGET Shmem::shmem))
    message(FATAL_ERROR "shmem is not a TARGET!")
  endif()

  # Try to get the implementation's OpenSHMEM Specification version
  # and vendor string
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_LIBRARIES Shmem::shmem)
  try_compile_run(SHMEM_VERSION STDERR
    "
#include <stdio.h>
#include <shmem.h>
int main(void)
{
#if defined(SHMEM_MAJOR_VERSION) && defined(SHMEM_MINOR_VERSION)
  printf(\"%d.%d\\n\", SHMEM_MAJOR_VERSION, SHMEM_MINOR_VERSION);
#else
  printf(\"1.0\\n\");
#endif
  return 0;
}
")
  try_compile_run(SHMEM_VENDOR_STRING STDERR
    "
#include <stdio.h>
#include <shmem.h>
int main(void)
{
#if defined(SHMEM_VENDOR_STRING)
  printf(\"%s\\n\", SHMEM_VENDOR_STRING);
#endif
  return 0;
}
")
  cmake_pop_check_state()

  # Indicate that OpenSHMEM is available and any implementation details
  set(SHMEM_IMPL "Found OpenSHMEM")
  if (SHMEM_VERSION)
    set(SHMEM_VERSION ${SHMEM_VERSION} CACHE INTERNAL "OpenSHMEM Specification version" FORCE)
    string(APPEND SHMEM_IMPL " ${SHMEM_VERSION}")
  else()
    set(SHMEM_VERSION "1.0" CACHE INTERNAL "OpenSHMEM Specification version" FORCE)
  endif()
  if (SHMEM_VENDOR_STRING)
    string(APPEND SHMEM_IMPL ": ${SHMEM_VENDOR_STRING}")
  endif ()
  message(STATUS "${SHMEM_IMPL}")

  # Do our feature checks
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_LIBRARIES Shmem::shmem)

  # Make sure we know how to initialize shmem
  check_symbol_exists(shmem_init shmem.h HAVE_SHMEM_INIT)
  if(NOT HAVE_SHMEM_INIT)
    check_symbol_exists(start_pes shmem.h HAVE_START_PES)
  endif()

  # Check for shmem_global_exit, which may require -D_SGI_SOURCE
  check_symbol_exists(shmem_global_exit shmem.h HAVE_SGE)
  if(HAVE_SGE)
    set(HAVE_SHMEM_GLOBAL_EXIT 1)
  else()
    set(CMAKE_REQUIRED_DEFINITIONS "-D_SGI_SOURCE")
    check_symbol_exists(shmem_global_exit shmem.h HAVE_SHMEM_GLOBAL_EXIT)

    if(HAVE_SHMEM_GLOBAL_EXIT)
      target_compile_definitions(Shmem::shmem INTERFACE _SGI_SOURCE)
    endif()
  endif()
  cmake_pop_check_state()

  #if we have SHMEM and this is a SHMEM target, we may cache the variable set by this module.
  # We check to see if they a defined prior to caching to ensure consistency with the _Note_ in
  # the module description above
  if(SHMEM_LIBRARIES)
    set(SHMEM_LIBRARIES "${SHMEM_LIBRARIES}" CACHE INTERNAL "Libraries to link against" FORCE)
  endif()
  if(SHMEM_INCLUDE_PATH)
    set(SHMEM_INCLUDE_PATH "${SHMEM_INCLUDE_PATH}" CACHE INTERNAL "Path to include headers. " FORCE)
  endif()
  if(SHMEM_LIBRARY_PATH)
    set(SHMEM_LIBRARY_PATH "${SHMEM_LIBRARY_PATH}" CACHE INTERNAL "Path to SHMEM libraries." FORCE)
  endif()
  if(SHMEM_COMPILER)
    set(SHMEM_COMPILER "${SHMEM_COMPILER}" CACHE INTERNAL "SHMEM compiler to use" FORCE)
  endif()
endif()

# Remove implicit link directories under /opt/{local, cray, mellanox}.
# This helps preserve RPATH entries for libraries in these folders.
list(FILTER CMAKE_C_IMPLICIT_LINK_DIRECTORIES
  EXCLUDE REGEX "/opt/(local|cray|mellanox)")
list(FILTER CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES
  EXCLUDE REGEX "/opt/(local|cray|mellanox)")

find_package_handle_standard_args(Shmem
  REQUIRED_VARS
    HAVE_SHMEM_H
    HAVE_SHMEM
  VERSION_VAR
    SHMEM_VERSION)
