# Exposes `add_test_detailed` which wraps `add_test` to enable test
# parameters contingent multi-node or single-node environment.
#
# *PROTOTYPE*
# ============================================================================
#
#   add_test_detailed( <name> <binary> <args>
#                     [ RUN_SERIAL ]
#                     [ MULTITHREAD ]
#                     [ PARTITION <string-var> ]
#                     [ NODES <integer: non-zero> ]
#                     [ TASKS_PER_NODE <integer: non-zero | -1> ]
#                     [ TASKS <integer: non-zero> ]
#                     [ CPUS_PER_TASK <integer: non-zero | -1> ]
#                     [ TIMEOUT <integer: non-zero> ]
#                     [ EXIT_STATUS <integer> ]
#                     [ STDOUT_MATCHES_JSON <file name> ]
#                     [ STDOUT_EQUALS_FILE <file name> ]
#                     [ STDERR_EQUALS_FILE <file name> ]
#                     [ WORKING_DIRECTORY <directory name> ]
#                     [ DEPENDS <test name> ... <test name> ]
#                     [ FIXTURES_SETUP <fixture> ... <fixture> ]
#                     [ FIXTURES_REQUIRED <fixture> ... <fixture> ]
#                     [ FIXTURES_CLEANUP <fixture> ... <fixture> ]
#                     [ STDOUT_PASS_REGEX <regex> ]
#                     [ STDERR_PASS_REGEX <regex> ]
#                     [ STDOUT_FAIL_REGEX <regex> ]
#                     [ STDERR_FAIL_REGEX <regex> ]
#
# *DETAILS*
# ============================================================================
#
# This function will provide to methods of test execution contingent on the
# presence of Slurm. The presence of Slurm is used as an indicator of a
# distributed test environment (multiple compute nodes). A distributed
# environment is assessed to be the testing environment if and only if
# `srun` and `sinfo` are located via cmake function `find_program()`.
#
# If not in a distributed case all tests are executed as if ignoring the
# Slurm related arguments:
#   - MULTITHREAD        : Equivalent to `--hint=multithread`
#   - PARTITION          : Equivalent to `--partition`
#   - NODES          (A) : Equivalent to `--nodes`
#   - TASKS_PER_NODE (A) : Equivalent to `--ntasks`
#   - TASKS          (B) : Equivalent to `--ntasks`
#   - CPUS_PER_TASK  (B) : Equivalent to `--cpus-per-tasks`
#
# In the distributed case, these map nearly 1-1 to their equivalents expect
# in the following ways: If TASKS_PER_NODE or CPUS_PER_TASK is passed with
# the value `-1`, the maximum value is used instead. As an example, if
# slurm reports a compute node as having X cores, the value of CPUS_PER_TASK
# will be set to X.
#
# There is a constraint enforced on which distributed case arguments can be
# provided. That is, some are mutually exclusive. Above, arguments have been
# marked with the (ALPHA) where ALPHA identical among compatible arguments.
#
# As an example of this behavior, the following test invocation
# will have the behavior below:
#
# @code
#   add_test_detailed(test_name test_binary test_argument
#                     NODES 2
#                     TASKS_PER_NODE -1)
# @endcode
#
# In a test environment that does not have Slurm, this test will run as though
# the following has been used instead:
#
# @code
#   add_test(test_name test_binary test_argument)
# @endcode
#
# Which will emit the Test Command `test_binary test_argument`.
# When Slurm is detected the test will emit the following test command:
#
# @code
# srun --nodes 2 \
#      --ntasks $(( $(sinfo --noheader --format '%X') * $(sinfo --noheader --format '%Y') )) \
#      test_binary \
#      test_argument
# @endcode
#
# Note that the equation invocation used to populate the `--ntasks` field
# is the available sockets multiplied by the available cores per socket.
#
# It is a configuration error to specify `0` (zero) for Slurm related arguments
# in the distributed test environment case. It is a configuration error to
# provide more TASKS than a NODES nodes can support. It is a configuration
# error to specify more CPUS_PER_TASK than a single node can support.
# It is a run-time error to specify more NODES than a system may support
# or are available in an allocation provided by `salloc`.
#
# The following arguments will be set as properties on both tests: 
#
# * <tt>DEPENDS</tt>
# * <tt>FIXTURES_SETUP</tt>
# * <tt>FIXTURES_REQUIRED</tt>
# * <tt>FIXTURES_CLEANUP</tt>
# * <tt>REQUIRED_FILES</tt>
# * <tt>ENVIRONMENT</tt>
# * <tt>WORKING_DIRECTORY</tt>
# * <tt>RUN_SERIAL</tt>
#
# See CMake's documentation for set_tests_properties()
# for descriptions of these properties. If timeout is not provided and
# <tt>DEFAULT_CTEST_TIMEOUT</tt> is set to <i>ON</i> then a default of
# 5400 seconds will be used when the <tt>TIMEOUT</tt> is not supplied to
# the function.
#
# Note that the test name is now treated as a <i>variable</i> that is
# dereferenced. This is to cope with the fact that
# [add_test_detailed](@ref add_test_detailed) prepends the project name
# when defining the tests. For example, the following are equivalent:
#
# @code
#     add_test_detailed(mytest program arg1 arg2
#                       DEPENDS some_other_test)
# @endcode
# @code
#     add_test_detailed(mytest program arg1 arg2)
#     set_tests_properties(${mytest} PROPERTIES DEPENDS some_other_test)
# @endcode
#
# Consequently, care must be taken in specifying test names. The range of
# characters that may be used in a CMake variable name is surprisingly broad,
# but it's best to draw from the class [-_.a-zA-Z0-9]. If you want to use a
# test name you're unsure about, CMake provides a MAKE_C_IDENTIFIER facility
# that can help:
#
#     set(testname "$3.50") # Definitely not ok
#     string(MAKE_C_IDENTIFIER "${testname}" sanitized_testname) # "_3_50"
#     add_test_detailed("${sanitized_testname}" [...]) # Works
#     set_tests_properties("${${sanitized_testname}}" PROPERTIES TIMEOUT 30)
#
# The specified <tt>binary</tt> may be a relative or absolute path to an
# executable. If relative, the path is assumed to be relative to
# <tt>CMAKE_CURRENT_BINARY_DIR</tt>.
#
# You can add three different kinds of passing conditions to your test:
#
# * The exit status
# * The contents of stdout
# * The contents of stderr
#
# If you specify multiple passing conditions (e.g., a condition on the exit
# status and a condition on the contents of stdout), all of them must pass for
# the test to pass.
#
# To specify a requirement on the exit status, use the <tt>EXIT_STATUS</tt>
# argument and pass either an integer (the expected exit status of the test) or
# the string "NONZERO", which will pass if the test exits with any status other
# than 0. Note that this is roughly analogous to the CMake test property
# <tt>WILL_FAIL</tt>, except that it does not affect the ways the other test
# conditions are evaluated. If you do not specify <tt>EXIT_STATUS</tt>,
# [add_test_detailed](@ref add_test_detailed) assumes the command must exit
# 0 to succeed.
#
# There are two mechanisms to control the order in which tests are run. Use
# <tt>DEPENDS</tt> to control what order tests are run in <i>only</i>. If a test
# is excluded from running using <tt>ctest</tt>'s <tt>-E</tt> option (or not
# included using <tt>-R</tt>), it will not be run <i>even if</i> another test
# <tt>DEPENDS</tt> on it. Use <tt>FIXTURES_SETUP</tt>,
# <tt>FIXTURES_CLEANUP</tt>, and <tt>FIXTURES_REQUIRED</tt> to both control
# ordering and to cause <tt>SETUP</tt>/<tt>CLEANUP</tt> tests to run if they are
# <tt>REQUIRED</tt> by a test that is directly included in the run set. See
# CMake's documentation of the <tt>FIXTURES</tt> properties for a more detailed
# explanation.
#
# There are two flavors of output checking - comparing against another file on
# disk, and checking it for patterns (via regular expressions). For stdout,
# there are two checks that can compare against other files:
#
# * <tt>STDOUT_MATCHES_JSON</tt> compares the stdout of the test to a JSON file
#   on disk using a JSON-aware diffing tool, passing if they have identical
#   content (ignoring things like the order of object keys).
# * <tt>STDOUT_EQUALS_FILE</tt> compares the stdout of the test to a file on
#   disk, passing if they match exactly.
#
# If you use either of these options, you may not use
# <tt>STDOUT_PASS_REGEX</tt> or <tt>STDOUT_FAIL_REGEX</tt>.
#
# <tt>STDOUT_PASS_REGEX</tt> and <tt>STDOUT_FAIL_REGEX</tt> can be used to
# require one or more regular expressions to match (or not match, respectively)
# the stdout of the test. These options can be used together; if both are
# supplied, all <tt>STDOUT_PASS_REGEX</tt> regexes must match stdout and all
# <tt>STDOUT_FAIL_REGEX</tt> regexes must not match stdout in order for the
# test to pass. See examples below.
#
# The content of stderr may be checked nearly the same way as stdout, except
# there is no JSON-comparison option for stderr. Just like with stdout, you may
# not combine <tt>STDERR_EQUALS_FILE</tt> with <tt>STDERR_PASS_REGEX</tt> or
# <tt>STDERR_FAIL_REGEX</tt>, but you may combine <tt>STDERR_PASS_REGEX</tt>
# and <tt>STDERR_FAIL_REGEX</tt> together. Additionally, you may use one of the
# file-comparision options for stdout along with the regex options for stderr
# or vice versa.
#
# In rare cases where a test would like to read stdin instead of command line
# parameters, <tt>STDIN_FROM_FILE</tt> will allow a file to be passed as stdin
# to the test. There is currently no option to pass data to stdin without
# involving a file. 

cmake_minimum_required(VERSION 3.26.3)

function(add_test_detailed test_name binary)

  # Argument parsing.
  set(options
    RUN_SERIAL
    MULTITHREAD
  )
  set(single_value_args
    PARTITION
    NODES # srun -N
    TASKS_PER_NODE
    TASKS # srun -n
    CPUS_PER_TASK # srun -c
    TIMEOUT 
    EXIT_STATUS
    STDOUT_MATCHES_JSON
    STDOUT_EQUALS_FILE
    STDERR_EQUALS_FILE
    WORKING_DIRECTORY
  )
  set(multi_value_args
    DEPENDS
    FIXTURES_SETUP
    FIXTURES_REQUIRED
    FIXTURES_CLEANUP
    ENVIRONMENT
    REQUIRED_FILES
    STDOUT_PASS_REGEX
    STDERR_PASS_REGEX
    STDOUT_FAIL_REGEX
    STDERR_FAIL_REGEX
  )

  cmake_parse_arguments(TEST
    "${options}" "${single_value_args}" "${multi_value_args}" ${ARGN}
  )

  # Either NODES and TASKS_PER_NODE, or TASKS and CPUS_PER_TASK, but don't mix those groups.
  if((TEST_NODES OR TEST_TASKS_PER_NODE) AND (TEST_TASKS OR TEST_CPUS_PER_TASK))
    message(FATAL_ERROR "NODES and TASKS_PER_NODE can be used together. And TASKS and CPUS_PER_TASK can be used together. But you can't mix between those groups!")
  endif()

  # If none of NODES, TASKS_PER_NODE, TASKS and CPUS_PER_TASK are set, default to 1 node, 1 task, max(cpus-per-task)
  if(NOT (TEST_NODES OR TEST_TASKS_PER_NODE OR TEST_TASKS OR TEST_CPUS_PER_TASK))
    set(TEST_NODES 1)
    set(TEST_TASKS_PER_NODE 1)
    set(TEST_CPUS_PER_TASK -1)
  endif()

  set(LAUNCHER_ENV ${TEST_ENVIRONMENT})

  # Find sinfo and srun
  find_program(SINFO_PROG sinfo)
  find_program(SRUN_PROG srun)

  # Get information about node dimensions (cores/sockets/threads)
  if(SRUN_PROG AND SINFO_PROG)
    include(SlurmPlatformDetails)

    # MAX_TASKS_PER_NODE and MAX_CPUS_PER_TASK are really the same value, since to maximize one
    # of TASKS_PER_NODE or CPUS_PER_TASK, you set the other to 1.
    set(MAX_TASKS_PER_NODE ${CORES_PER_NODE})
    if(TEST_MULTITHREAD)
      set(MAX_TASKS_PER_NODE ${THREADS_PER_NODE})
    endif()
    set(MAX_CPUS_PER_TASK ${MAX_TASKS_PER_NODE})

    # If using CPUS_PER_TASK == -1, then we really want one task per node using the most cores possible.
    if(TEST_CPUS_PER_TASK AND ("${TEST_CPUS_PER_TASK}" EQUAL "-1"))
      set(TEST_CPUS_PER_TASK ${MAX_CPUS_PER_TASK})
    endif()

    # If using TASKS_PER_NODE == -1, then we really want one task per core using the most tasks possible.
    if(TEST_TASKS_PER_NODE AND ("${TEST_TASKS_PER_NODE}" EQUAL "-1"))
      set(TEST_TASKS_PER_NODE ${MAX_TASKS_PER_NODE})
    endif()

    # Error checking.
    if(TEST_TASKS_PER_NODE AND ("${TEST_TASKS_PER_NODE}" GREATER "${MAX_TASKS_PER_NODE}"))
      message(FATAL_ERROR "You can't have more task than cores (or threads if multithreading)")
    endif()
    if(TEST_CPUS_PER_TASK AND ("${TEST_CPUS_PER_TASK}" GREATER "${MAX_CPUS_PER_TASK}"))
      message(FATAL_ERROR "You can't have a single task span accross multiple nodes.")
    endif()

    if(DEFINED ENV{CRAYPE_VERSION})
      list(APPEND LAUNCHER_ENV "HUGETLB_VERBOSE=0")
    endif()

    set(SRUN_OPTIONS "--disable-status;--quiet;--partition=${TEST_PARTITION}")

    if(TEST_MULTITHREAD)
      list(APPEND SRUN_OPTIONS  --hint=multithread)
    endif()

    # Here we set nodes = ceil((tasks * cpus-per-tasks) / max_tasks). This has the
    # effect of condensing tasks to as few nodes as possible when both tasks
    # and cpus-per-task are defined.
    # By virtue of the checks above, if `TEST_TASKS` is set then `TEST_NODES`
    # is not. Thus setting it here is not a misconfiguration.
    if(TEST_TASKS AND TEST_CPUS_PER_TASK)
      math(EXPR TEST_NODES "((${TEST_TASKS} * ${TEST_CPUS_PER_TASK}) + (${MAX_TASKS_PER_NODE} - 1)) / ${MAX_TASKS_PER_NODE}")
    endif()

    # For the following 4 conditionals, if you get True for either of the first two,
    # you won't go into the next two. And vice versa. Condition checked above (after arg parsing).
    if(TEST_NODES)
      list(APPEND SRUN_OPTIONS  --nodes=${TEST_NODES})
    endif()
    if(TEST_TASKS_PER_NODE)
      math(EXPR TOTAL_TASKS "${TEST_NODES} * ${TEST_TASKS_PER_NODE}")
      list(APPEND SRUN_OPTIONS  --ntasks=${TOTAL_TASKS})
    endif()
    if(TEST_TASKS)
      list(APPEND SRUN_OPTIONS  --ntasks=${TEST_TASKS})
    endif()
    if(TEST_CPUS_PER_TASK)
      list(APPEND SRUN_OPTIONS  --cpus-per-task=${TEST_CPUS_PER_TASK})
    endif()

    set(LAUNCHER ${SRUN_PROG})
    set(LAUNCHER_ARGS ${SRUN_OPTIONS})

  else() # no srun
    set(LAUNCHER "")
    set(LAUNCHER_ARGS "")
  endif()

  # If binary is a target, get its path.
  if(TARGET ${binary})
    set(TEST_BINARY $<TARGET_FILE:${binary}>)
  else()
    set(TEST_BINARY "${binary}")
  endif()


  # Prepend the project name to the test name to disambiguate tests when this
  # project is grouped with others in the same test context.
  set("${test_name}" "${PROJECT_NAME}/${test_name}")
  set("${test_name}" "${PROJECT_NAME}/${test_name}" PARENT_SCOPE)

  find_file(TEST_HELPER_SCRIPT AddTestDetailedHelper.cmake ${CMAKE_MODULE_PATH})
  add_test(NAME "${${test_name}}"
           WORKING_DIRECTORY ${TEST_WORKING_DIRECTORY}
           COMMAND ${CMAKE_COMMAND}
           "-DTEST_BINARY=${TEST_BINARY}"
           "-DTEST_BINARY_ARGS=${TEST_UNPARSED_ARGUMENTS}"
           "-DTEST_LAUNCHER=${LAUNCHER}"
           "-DTEST_LAUNCHER_ARGS=${LAUNCHER_ARGS}"
           "-DEXIT_STATUS=${TEST_EXIT_STATUS}"
           "-DSTDOUT_MATCHES_JSON=${TEST_STDOUT_MATCHES_JSON}"
           "-DSTDOUT_EQUALS_FILE=${TEST_STDOUT_EQUALS_FILE}"
           "-DSTDERR_EQUALS_FILE=${TEST_STDERR_EQUALS_FILE}"
           "-DSTDOUT_PASS_REGEX=${TEST_STDOUT_PASS_REGEX}"
           "-DSTDERR_PASS_REGEX=${TEST_STDERR_PASS_REGEX}"
           "-DSTDOUT_FAIL_REGEX=${TEST_STDOUT_FAIL_REGEX}"
           "-DSTDERR_FAIL_REGEX=${TEST_STDERR_FAIL_REGEX}"
           -P ${TEST_HELPER_SCRIPT})

  # Set properties on the test.
  if(TEST_RUN_SERIAL)
    set_tests_properties("${${test_name}}"
      PROPERTIES RUN_SERIAL ON)
  endif()
  if(TEST_TIMEOUT)
    set_tests_properties("${${test_name}}"
      PROPERTIES TIMEOUT ${TEST_TIMEOUT})
  endif()
  if(TEST_DEPENDS)
    set_tests_properties("${${test_name}}"
      PROPERTIES DEPENDS "${TEST_DEPENDS} ")
  endif()
  if(TEST_FIXTURES_SETUP)
    set_tests_properties("${${test_name}}"
      PROPERTIES FIXTURES_SETUP "${TEST_FIXTURES_SETUP}")
  endif()
  if(TEST_FIXTURES_REQUIRED)
    set_tests_properties("${${test_name}}"
      PROPERTIES FIXTURES_REQUIRED "${TEST_FIXTURES_REQUIRED}")
  endif()
  if(TEST_FIXTURES_CLEANUP)
    set_tests_properties("${${test_name}}"
      PROPERTIES FIXTURES_CLEANUP "${TEST_FIXTURES_CLEANUP}")
  endif()
  if(LAUNCHER_ENV)
    set_tests_properties("${${test_name}}"
      PROPERTIES ENVIRONMENT "${LAUNCHER_ENV}")
  endif()
  if(TEST_REQUIRED_FILES)
    set_tests_properties("${${test_name}}"
      PROPERTIES REQUIRED_FILES "${TEST_REQUIRED_FILES}")
  endif()

endfunction()

