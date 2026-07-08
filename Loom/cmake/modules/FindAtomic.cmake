cmake_minimum_required(VERSION 3.26.3)

include(FindPackageHandleStandardArgs)

function(compiler_find_library VAR NAME)
  execute_process(
    COMMAND ${CMAKE_C_COMPILER} -print-file-name=${NAME}
    RESULT_VARIABLE STATUS
    OUTPUT_VARIABLE ${VAR}
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  if("${STATUS}" EQUAL 0)
    file(REAL_PATH "${${VAR}}" ${VAR})
  else()
    set(${VAR} "${VAR}-NOTFOUND")
  endif()
  set(${VAR} "${${VAR}}" PARENT_SCOPE)
endfunction()

set(all_components static shared)

if(NOT Atomic_FIND_COMPONENTS)
  set(Atomic_FIND_COMPONENTS ${all_components})
endif()

set(req_components ${Atomic_FIND_COMPONENTS})
list(REMOVE_ITEM req_components ${all_components})
if(NOT "${req_components}" STREQUAL "")
  message(FATAL_ERROR
    "Requested component(s) '${req_components}' not supported!")
endif()

foreach(type IN LISTS Atomic_FIND_COMPONENTS)
  string(TOUPPER ${type} TYPE)
  compiler_find_library(_libpath libatomic${CMAKE_${TYPE}_LIBRARY_SUFFIX})
  if(_libpath AND NOT TARGET Atomic::${type})
    add_library(Atomic::${type} ${TYPE} IMPORTED GLOBAL)
    set_target_properties(Atomic::${type} PROPERTIES
      IMPORTED_LOCATION ${_libpath})
  endif()
  if(TARGET Atomic::${type})
    set(Atomic_${type}_FOUND TRUE)
  endif()
endforeach()

find_package_handle_standard_args(Atomic HANDLE_COMPONENTS)
