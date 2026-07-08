cmake_minimum_required(VERSION 3.26.3)

function (_print VAR)
  message ("${VAR} = ${${VAR}}")
endfunction (_print)

function (_check_compiler_flag COMPILER FLAG RESULT)
  set (STATUS 0)
  execute_process(
    COMMAND "${COMPILER}" "${FLAG}"
    RESULT_VARIABLE STATUS
    OUTPUT_QUIET
    ERROR_QUIET)
  if (STATUS EQUAL 0)
    set ("${RESULT}" 1 PARENT_SCOPE)
  else()
    set ("${RESULT}" 0 PARENT_SCOPE)
  endif()
endfunction (_check_compiler_flag)

function (_get_compiler_output COMPILER FLAG OUTPUT)
  execute_process(
    COMMAND "${COMPILER}" "${FLAG}"
    RESULT_VARIABLE STATUS
    OUTPUT_VARIABLE STDOUT
    ERROR_QUIET)
  set ("${OUTPUT}" "${STDOUT}" PARENT_SCOPE)
endfunction (_get_compiler_output)

function (_listify INPUT OUTPUT)
  string (STRIP "${${INPUT}}" INPUT)
  separate_arguments (INPUT)
  set ("${OUTPUT}" "${INPUT}" PARENT_SCOPE)
endfunction (_listify)

function (_filter_replace INPUT REGEX OUTPUT)
  set (TEMPLIST "${INPUT}")
  list (FILTER TEMPLIST INCLUDE REGEX "${REGEX}")
  string (REPLACE "${REGEX}" "" TEMPLIST "${TEMPLIST}")
  set ("${OUTPUT}" "${TEMPLIST}" PARENT_SCOPE)
endfunction (_filter_replace)

function (_build_library_list LIBNAMES LIBPATHS OUT_LIST OUT_FLAG)
  set ("${OUT_FLAG}" 1)
  foreach (LIB IN LISTS ${LIBNAMES})
    # NOTE: find_library will return the full path to the library
    # file.  For example, if ${LIB} expands to "foo", then ${${LIB}}
    # will expand to "/usr/lib64/libfoo.so" (if found) or
    # "foo-NOTFOUND" (if not found).
    find_library ("${LIB}" "${LIB}" PATHS ${LIBPATHS})
    # Check whether the library (e.g., "foo") was found.
    if ("${${LIB}}" STREQUAL "${LIB}-NOTFOUND")
      set ("${OUT_FLAG}" 0)
    else ()
      # Append to the output list the short library name (e.g.,
      # "foo"), not the full path to the library.
      list (APPEND "${OUT_LIST}" "${LIB}")
      math (EXPR RESULT "${${OUT_FLAG}} & 1")
      set ("${OUT_FLAG}" "${RESULT}")
    endif ()
  endforeach (LIB)
  set ("${OUT_LIST}" "${${OUT_LIST}}" PARENT_SCOPE)
  set ("${OUT_FLAG}" "${${OUT_FLAG}}" PARENT_SCOPE)
endfunction (_build_library_list)
