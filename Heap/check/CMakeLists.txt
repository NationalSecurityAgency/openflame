cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

find_package(Python3 REQUIRED)
include(add_test_detailed)

if(ENABLE_VALGRIND)
  find_program(VALGRIND valgrind)
  if(NOT VALGRIND)
    message(
      WARNING
        "Valgrind requested, but valgrind was not found. Valgrind tests will be skipped"
      )
  endif()
endif()

foreach(test IN ITEMS
        abs-heap
        abs-heap-index
        min-heap-index
        min-heap
        max-heap-index
        max-heap
        multi-heap
        min-flat
        max-flat
        abs-flat)

  add_executable(${test} ${test}.c)
  target_include_directories(${test}
                             PRIVATE
                             $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>
                             $<INSTALL_INTERFACE:include>)

  add_custom_command(OUTPUT check-${test}
                     COMMAND ./make-check check-${test} ${VALGRIND}
                     DEPENDS ${test} ./make-check
                     WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
  add_custom_target(heap-check-${test} ALL DEPENDS check-${test})

  add_test_detailed(${test} check-${test} 1)

### 05/21/25 Temporaly disabled, running into odd issues when running inside a Rocky9 CI image
### Valgrind is having issues (truncating) parsing the #!/usr/bin/env python3 in the python test scripts
### Unsure if these tests are performing as intended. Need to revisit
### See Issue: https://gitlab.coi.nsa.ic.gov/openflame/openflame/-/issues/101

#  if(VALGRIND)
#    add_test_detailed(${test}-valgrind
#                      ${VALGRIND} --quiet --leak-check=full --error-exitcode=1
#                      ${CMAKE_CURRENT_BINARY_DIR}/check-${test} 2)
#
#    add_test_detailed(${test}-helgrind
#                      ${VALGRIND} --quiet --tool=helgrind --error-exitcode=1
#                      ${CMAKE_CURRENT_BINARY_DIR}/check-${test} 3)
#  endif()

endforeach()

