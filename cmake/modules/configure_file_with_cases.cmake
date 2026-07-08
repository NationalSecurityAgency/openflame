cmake_minimum_required(VERSION 3.26.3)

# use cases.pl to generate source file arg2 from the template arg1
function(configure_file_with_cases arg1 arg2)
  # Handle relative/absolute paths
  if(NOT (IS_ABSOLUTE ${arg1}))
    set(srcfile "${CMAKE_CURRENT_SOURCE_DIR}/${arg1}")
  else()
    set(srcfile "${arg1}")
  endif()
  if(NOT (IS_ABSOLUTE ${arg2}))
    set(dstfile "${CMAKE_CURRENT_BINARY_DIR}/${arg2}")
  else()
    set(dstfile "${arg2}")
  endif()
  # Provide default arguments
  list(FIND ARGN NODEFAULT index)
  if(index EQUAL -1)
    list(INSERT ARGN 0 --preserve)
  else()
    list(REMOVE_ITEM ARGN NODEFAULT)
  endif()
  # Generate the new source file
  add_custom_command(
    OUTPUT ${dstfile}
    COMMAND ${Cases_EXECUTABLE} ${ARGN} ${srcfile} > ${dstfile}
    MAIN_DEPENDENCY ${srcfile}
    )
endfunction()
