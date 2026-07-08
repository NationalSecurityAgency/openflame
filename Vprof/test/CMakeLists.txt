cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

find_package(OpenMP)
include(add_test_detailed)

if(OpenMP_FOUND)
    add_executable(test_vprof test_vprof.c) 
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${OpenMP_C_FLAGS}")
    target_link_libraries(test_vprof ${PROJECT_NAME})
    target_compile_options(test_vprof PRIVATE "-std=gnu11" "-O2" "-g" "-Wall" "-Wextra")
    target_include_directories(test_vprof PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/..")


    set(NODES 1)
    set(TASKS_PER_NODE 1)
    set(ENVIRONMENT_VARIABLES "")

    add_test_detailed(test_vprof test_vprof
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    STDERR_FAIL_REGEX "ERROR"
                    )

    add_test_detailed(test_vprof_summary test_vprof
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT "VPROF_DETAIL=1;VPROF_SUMMARY=1;VPROF_DISABLE_DATA=1"
                    STDOUT_PASS_REGEX "test_vprof_module_name:"
                    STDERR_FAIL_REGEX "ERROR"
                    )

    add_test_detailed(test_vprof_disabled test_vprof
                    NODES ${NODES}
                    TASKS_PER_NODE ${TASKS_PER_NODE}
                    ENVIRONMENT VPROF_DETAIL=-1
                    STDERR_FAIL_REGEX "ERROR"
                    )
endif()
