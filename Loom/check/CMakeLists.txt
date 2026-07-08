cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

find_package(Python3 REQUIRED)
include(add_test_detailed)

set(check_PROGRAMS
  accessors-0
  affinity-0
  auto-drain-0
  auto-free-0
  bind-0
  bind-1
  broadcast-0
  cache-0
  cache-1
  cache-2
  corp-0
  corp-1
  default-threads-0
  default-threads-1
  drain-0
  enqueue-parallel-0
  enqueue-serial-0
  exists-0
  free-0
  get-result-0
  global
  init-0
  init-1
  luid-0
  pge
  pi
  poll-0
  poll-1
  post-0
  post-1
  prefix-reduce-0
  reduce-0
  reduce-1
  relay
  sibling-0
  sibling-1
  spmd-0
  spmd-1
  tree-0
  tree-1
  version)

check_symbol_exists(random_r "stdlib.h" HAVE_RANDOM_R)
check_symbol_exists(rand_r "stdlib.h" HAVE_RAND_R)
if(NOT HAVE_RANDOM_R AND NOT HAVE_RAND_R)
  message(WARNING "No random number generation facility detected, skipping test 'pi'")
  list(REMOVE_ITEM check_PROGRAMS "pi")
endif()

add_custom_target(loom-tests)
add_definitions("-D'N(X)=X'")
foreach(check ${check_PROGRAMS})
    if(ENABLE_VALGRIND)
      set(valgrind valgrind)
    else()
      set(valgrind "")
    endif()
    add_executable(${check} ${check}.c)
    target_link_libraries(${check} loom)

    add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/check-${check}
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/generate.py ${CMAKE_CURRENT_BINARY_DIR}/check-${check} ${valgrind})
    add_custom_target(loom-test-${check} ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/check-${check})

    add_test_detailed(check-${check}
                      ${CMAKE_CURRENT_BINARY_DIR}/check-${check}
                      WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
                      ENVIRONMENT LOOM_OVERSUBSCRIBE=1
    )
    add_dependencies(loom-tests loom-test-${check} ${check})
endforeach()

if(TARGET pi)
  target_compile_definitions(pi
    PRIVATE
      $<$<BOOL:${HAVE_RANDOM_R}>:HAVE_RANDOM_R=1>
      $<$<BOOL:${HAVE_RAND_R}>:HAVE_RAND_R=1>
  )
endif()
