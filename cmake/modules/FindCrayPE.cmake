# Query the Cray Programming Environment.  If successful:
# - Set CrayPE_FOUND to TRUE
# - Provide a CrayPE target for linking against Cray-specific
#   libraries (e.g., SHMEM, MPI).
# - Set CRAYPE_TARGET_ARCH to the compile target's architecture for
#   suitable use in a `-march=<target>` flag

cmake_minimum_required(VERSION 3.26.3 FATAL_ERROR)

include(FindPackageHandleStandardArgs)

function(debug)
  get_filename_component(filename ${CMAKE_CURRENT_LIST_FILE} NAME)
  list(GET ARGV 0 name)
  if (DEFINED ${name})
    message(DEBUG "${filename}> ${name}=${${name}}")
  else()
    message(DEBUG "${filename}> ${ARGN}")
  endif()
endfunction()

if((DEFINED ENV{CRAYPE_VERSION}) AND (NOT (TARGET CrayPE)))

  set(CRAYPE_COMPILE_OPTIONS "")
  set(CRAYPE_COMPILE_DEFINITIONS "")
  set(CRAYPE_INCLUDE_DIRECTORIES "")
  set(CRAYPE_LINK_DIRECTORIES "")
  set(CRAYPE_LINK_OPTIONS "")

  # For now, we only support dynamically linked builds.
  #
  # We also _do not_ use the '-add-rpath' flag to 'cc' due to a bug in
  # Cray PE 2.7.5.  Instead, we manually add RPATH entries.
  #
  # if(DEFINED ENV{CRAYPE_LINK_TYPE})
  #   if($ENV{CRAYPE_LINK_TYPE} STREQUAL "static")
  #     set(CRAYPE_CC_FLAGS "")
  #   else()
  #     set(CRAYPE_CC_FLAGS -add-rpath)
  #   endif()
  # else()
  # set(CRAYPE_CC_FLAGS -add-rpath)
  # endif()

  set(CHECK_CRAYPE_DIR ${PROJECT_BINARY_DIR}/CMakeFiles/CheckCrayPE)
  file(MAKE_DIRECTORY ${CHECK_CRAYPE_DIR})
  file(WRITE ${CHECK_CRAYPE_DIR}/input.c "#include <stdlib.h>
int main(void) {
  return EXIT_SUCCESS;
}
")

  execute_process(
    COMMAND
      env CRAYPE_LINK_TYPE=dynamic
      cc -craype-verbose ${CRAYPE_CC_FLAGS} input.c
    WORKING_DIRECTORY ${CHECK_CRAYPE_DIR}
    RESULT_VARIABLE CC_RC
    OUTPUT_VARIABLE CC_STDOUT
    ERROR_VARIABLE CC_STDERR)

  if (CC_RC)
    debug("'cc' returned ${CC_RC} with
STDOUT: ${CC_STDOUT}
STDERR: ${CC_STDERR}")
    message(FATAL_ERROR
      "Error attempting to find package 'CrayPE'; contact maintainers")

  else()
    # 'cc' returned 0 and produced some output; now we check it
    string(REPLACE " " ";" CC_STDOUT "${CC_STDOUT}")
    foreach(flag IN LISTS CC_STDOUT)
      string(REGEX MATCH "^-([A-Za-z]+)" prefix ${flag})
      if(prefix)
        debug("${flag}")
        if(${prefix} STREQUAL "-D")
          string(REGEX REPLACE "${prefix}" "" flag "${flag}")
          list(APPEND CRAYPE_COMPILE_DEFINITIONS "${flag}")

        elseif(${prefix} STREQUAL "-I")
          string(REGEX REPLACE "${prefix}" "" flag "${flag}")
          list(APPEND CRAYPE_INCLUDE_DIRECTORIES "${flag}")

        elseif(${prefix} STREQUAL "-L")
          string(REGEX REPLACE "${prefix}" "" flag "${flag}")
          list(APPEND CRAYPE_LINK_DIRECTORIES "${flag}")
          list(APPEND CRAYPE_LINK_OPTIONS "-Wl,-rpath,${flag}")

        elseif(${prefix} STREQUAL "-Wl")
          list(APPEND CRAYPE_LINK_OPTIONS "${flag}")

        elseif(${prefix} STREQUAL "-l")
          list(APPEND CRAYPE_LINK_OPTIONS "${flag}")

        elseif(${prefix} STREQUAL "-march")
          list(APPEND CRAYPE_COMPILE_OPTIONS "${flag}")
          list(APPEND CRAYPE_LINK_OPTIONS "${flag}")
          string(REPLACE "-march=" "" arch "${flag}")
          set(CRAYPE_TARGET_ARCH "${arch}" CACHE INTERNAL "Compile target architecture")

        else()
          list(APPEND CRAYPE_COMPILE_OPTIONS "${flag}")
          list(APPEND CRAYPE_LINK_OPTIONS "${flag}")
        endif()
      endif()
    endforeach()

    if ((NOT (DEFINED CACHE{CRAYPE_TARGET_ARCH}) AND (DEFINED ENV{CRAY_CPU_TARGET})))
      set(CRAYPE_TARGET_ARCH "$ENV{CRAY_CPU_TARGET}" CACHE INTERNAL
        "Compile target architecture")
    endif()

    debug(CRAYPE_COMPILE_OPTIONS)
    debug(CRAYPE_COMPILE_DEFINITIONS)
    debug(CRAYPE_INCLUDE_DIRECTORIES)
    debug(CRAYPE_LINK_DIRECTORIES)
    debug(CRAYPE_LINK_OPTIONS)
    debug(CRAYPE_TARGET_ARCH)

    add_library(CrayPE INTERFACE IMPORTED GLOBAL)
    target_compile_options(CrayPE INTERFACE ${CRAYPE_COMPILE_OPTIONS})
    target_compile_definitions(CrayPE INTERFACE ${CRAYPE_COMPILE_DEFINITIONS})
    target_include_directories(CrayPE INTERFACE ${CRAYPE_INCLUDE_DIRECTORIES})
    target_link_directories(CrayPE INTERFACE ${CRAYPE_LINK_DIRECTORIES})
    target_link_options(CrayPE INTERFACE ${CRAYPE_LINK_OPTIONS})
    set(CRAYPE_VERSION $ENV{CRAYPE_VERSION} CACHE STRING "Cray PE version")

  endif()
endif()

find_package_handle_standard_args(CrayPE
  REQUIRED_VARS
    CRAYPE_TARGET_ARCH
    CRAYPE_VERSION
  VERSION_VAR
    CRAYPE_VERSION)
