cmake_minimum_required(VERSION 3.26.3)

function(git_branch_name OUT_VAR)
  execute_process(
    COMMAND git rev-parse --abbrev-ref HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    RESULT_VARIABLE STATUS
    OUTPUT_VARIABLE BRANCH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  if(${STATUS} EQUAL 0)
    set(${OUT_VAR} "${BRANCH}" PARENT_SCOPE)
  endif()
endfunction()

function(git_commit_hash OUT_VAR)
  execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    RESULT_VARIABLE STATUS
    OUTPUT_VARIABLE COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  if(${STATUS} EQUAL 0)
    set(${OUT_VAR} "${COMMIT}" PARENT_SCOPE)
  endif()
endfunction()
