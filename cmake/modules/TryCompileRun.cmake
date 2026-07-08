# try_compile_run
#
# Ideally, we could use try_run, but it concatenates STDOUT and
# STDERR.  Here, we use try_compile and execute_process separately to
# capture STDOUT and STDERR steparately.

cmake_minimum_required(VERSION 3.26.3)

function(try_compile_run STDOUT STDERR SOURCE)

  # These EXE path needs to be in a different folder than the SRC path,
  # as try_compile cleans up the source directory after linking.
  set(TEST_SRC
    ${CMAKE_BINARY_DIR}${CMAKE_FILES_DIRECTORY}/CMakeTmp/src.c)
  set(TEST_EXE
    ${CMAKE_BINARY_DIR}${CMAKE_FILES_DIRECTORY}/CMakeOut/a.out)
  file(WRITE ${TEST_SRC} "${SOURCE}")

  foreach(flag IN ITEMS REQUIRED_INCLUDES DEFINITIONS LINK_OPTIONS LIBRARIES)
    set(TCR_${flag} "")
    if(CMAKE_REQUIRED_${flag})
      list(APPEND TCR_${flag} ${CMAKE_REQUIRED_${flag}})
    endif()
  endforeach()

  set(TRY_COMPILE_ARGS "")
  if(TCR_DEFINITIONS)
    list(APPEND TRY_COMPILE_ARGS COMPILE_DEFINITIONS ${TCR_DEFINITIONS})
  endif()
  if(TCR_LINK_OPTIONS)
    list(APPEND TRY_COMPILE_ARGS LINK_OPTIONS ${TCR_LINK_OPTIONS})
  endif()
  if(TCR_LIBRARIES)
    list(APPEND TRY_COMPILE_ARGS LINK_LIBRARIES ${TCR_LIBRARIES})
  endif()
  
  try_compile(
    DID_COMPILE
    ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${TEST_SRC}
    # CMAKE_FLAGS
    #   -DCMAKE_C_COMPILER:FILEPATH=${CMAKE_C_COMPILER}
    #   -DINCLUDE_DIRECTORIES:STRING="${TCR_REQUIRED_INCLUDES}"
    ${TRY_COMPILE_ARGS}
    OUTPUT_VARIABLE OUTVAR
    COPY_FILE ${TEST_EXE})

  if(DID_COMPILE)
    execute_process(
      COMMAND ${TEST_EXE}
      OUTPUT_VARIABLE OUTVAR
      ERROR_VARIABLE ERRVAR
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_STRIP_TRAILING_WHITESPACE)
  else()
    message(FATAL_ERROR "In try_compile_run, try_compile failed: ${OUTVAR}")
  endif()
  unset(DID_COMPILE CACHE)

  set(${STDOUT} "${OUTVAR}" PARENT_SCOPE)
  set(${STDERR} "${ERRVAR}" PARENT_SCOPE)
endfunction(try_compile_run)
