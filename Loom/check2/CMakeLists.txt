cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

include(add_test_detailed)

set(loom_tests
  basic
  begin
  bug
  cache
  depth
  dualqueue
  flood
  forest
  fuzz
  hello
  leaky
  pingpong
  recurse
  s_depth
  s_teams
  scan
  split0
  split1
  split2
  steal
  tasks
  teams
  tree
  twotasks
  warpid)

foreach(test IN LISTS loom_tests)
  add_executable(${test} ${test}.c)
  target_link_libraries(${test} Loom::loom)
  add_test_detailed(check2-${test}
                    ${test}
                    ENVIRONMENT LOOM_OVERSUBSCRIBE=1
                    TASKS 1          # Single Process
                    CPUS_PER_TASK -1 # Using all available cores.
  )
endforeach()

# The following tests abort, and CMake treats a process that dies by a
# signal as distinct from one that exits normally with a nonzero
# status. Thus, the WILL_FAIL property is not sufficient here.
# Instead, we use a shell wrapper that checks for an expected return
# status.

file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/check-rc.sh
  DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
set(CHECK_RC ${CMAKE_CURRENT_BINARY_DIR}/check-rc.sh)

foreach(test IN ITEMS fail noend)
  add_executable(${test} ${test}.c)
  target_link_libraries(${test} Loom::loom)
  add_test_detailed(check2-${test}
                    ${CHECK_RC} -s 6 $<TARGET_FILE:${test}>
                    ENVIRONMENT LOOM_OVERSUBSCRIBE=1
  )
endforeach()
