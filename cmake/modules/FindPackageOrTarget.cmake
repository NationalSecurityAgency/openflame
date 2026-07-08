cmake_minimum_required(VERSION 3.26.3)

function(find_package_or_target PACKAGE TARGET)
  # Check for the optional REQUIRED flag
  set(PACKAGE_REQUIRED "")
  foreach(ARG IN LISTS ARGN)
    if($ARG STREQUAL REQUIRED)
      set(PACKAGE_REQUIRED "REQUIRED")
      list(REMOVE_ITEM ARGN REQUIRED)
      break()
    endif()
  endforeach()
  # First, check for TARGET
  if(TARGET ${TARGET})
    set(${PACKAGE}_FOUND 1 PARENT_SCOPE)
  else()
    # Otherwise, check for PACKAGE
    find_package(${PACKAGE} ${PACKAGE_REQUIRED})
  endif()
endfunction()
