include (add_test_detailed)

add_executable(chase-test test-chase.c)

target_link_libraries(chase-test chase Openflame::headers)
target_include_directories(chase-test PRIVATE
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/include>
    )

set(NODES 1)
set(TASKS_PER_NODE 1)
set(ENVIRONMENT_VARIABLES "")

add_test_detailed(chase-functions chase-test
    NODES ${NODES}
    TASKS_PER_NODE ${TASKS_PER_NODE}
    STDERR_FAIL_REGEX "ERROR"
    )

