cmake_minimum_required(VERSION 3.26.3)

include(FindPackageHandleStandardArgs)

set(all_components static shared)

if(NOT Jemalloc_FIND_COMPONENTS)
  set(Jemalloc_FIND_COMPONENTS ${all_components})
endif()
set(req_components ${Jemalloc_FIND_COMPONENTS})
list(REMOVE_ITEM req_components ${all_components})

if(NOT "${req_components}" STREQUAL "")
  message(FATAL_ERROR
    "Requested component(s) '${req_components}' not supported!")
endif()

if(DEFINED Jemalloc_ROOT)
  set(_JEMALLOC_INC_HINTS "${Jemalloc_ROOT}/include")
  set(_JEMALLOC_LIB_HINTS "${Jemalloc_ROOT}/lib" "${Jemalloc_ROOT}/lib64")
# Otherwise, use header/library path environment variables to search.
else()
  set(_JEMALLOC_INC_HINTS "ENV" "CPATH")
  set(_JEMALLOC_LIB_HINTS "ENV" "LIBRARY_PATH")
endif()

find_path(JEMALLOC_INCLUDE_DIR
  NAMES jemalloc/jemalloc.h
  HINTS ${_JEMALLOC_INC_HINTS}
)

foreach(type IN LISTS Jemalloc_FIND_COMPONENTS)
  string(TOUPPER ${type} TYPE)
  find_library(JEMALLOC_${type}
    NAMES libjemalloc${CMAKE_${TYPE}_LIBRARY_SUFFIX}
    PATH_SUFFIXES
      shared
    HINTS 
      ${_JEMALLOC_LIB_HINTS} 
  )
  if(EXISTS "${JEMALLOC_INCLUDE_DIR}" AND EXISTS "${JEMALLOC_${type}}")
    set(Jemalloc_${type}_FOUND TRUE)
  else()
    set(Jemalloc_${type}_FOUND FALSE)
  endif()
endforeach()

if(DEFINED JEMALLOC_INCLUDE_DIR)
  set(HAVE_JEMALLOC_H TRUE)
endif()

if(NOT TARGET Threads::Threads)
  find_package(Threads REQUIRED)
endif()

find_package_handle_standard_args(Jemalloc
  REQUIRED_VARS
    JEMALLOC_INCLUDE_DIR
  HANDLE_COMPONENTS
  FAIL_MESSAGE
    "Could NOT find Jemalloc, try to set the path to a Jemalloc installation root in the variable Jemalloc_ROOT"
)

foreach(type IN LISTS Jemalloc_FIND_COMPONENTS)
  string(TOUPPER ${type} TYPE)
  if(Jemalloc_${type}_FOUND AND NOT TARGET Jemalloc::${type})
    add_library(Jemalloc::${type} ${TYPE} IMPORTED GLOBAL)
    set_target_properties(Jemalloc::${type} PROPERTIES
      IMPORTED_LOCATION "${JEMALLOC_${type}}"
      INTERFACE_INCLUDE_DIRECTORIES "${JEMALLOC_INCLUDE_DIR}"
      INTERFACE_LINK_LIBRARIES "Threads::Threads"
    )
  endif()
endforeach()
