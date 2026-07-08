cmake_minimum_required(VERSION 3.26.3)

if(STDOUT_MATCHES_JSON AND NOT PYTHON3_EXECUTABLE)
  message(FATAL_ERROR "Must supply a Python3 interpreter if using STDOUT_MATCHES_JSON condition")
endif()

# The current working directory isn't guaranteed to be in the user's PATH.
# Running the binary through find_program() may result in testing of, say,
# the beta instance of the program if the user's environment is configured
# to search "." last. And if "." is not searched, the program will not be
# found at all. Instead, assume that any absolute path is correct.
# Otherwise, assume all relative paths are relative to the current build
# subdirectory.
if(NOT IS_ABSOLUTE "${TEST_BINARY}")
  set(TEST_BINARY "${CMAKE_CURRENT_BINARY_DIR}/${TEST_BINARY}")
endif()
if(NOT EXISTS "${TEST_BINARY}")
  message(FATAL_ERROR "${TEST_BINARY} does not exist.")
endif()

# Decide whether we're going to capture stdout/stderr into a variable (to run
# regexes) or into a file (to do file-based comparisons).
if(STDOUT_PASS_REGEX OR STDOUT_FAIL_REGEX)
  list(APPEND execute_ARGS OUTPUT_VARIABLE test_STDOUT)
  if (STDOUT_MATCHES_JSON OR STDOUT_EQUALS_FILE)
    message(FATAL_ERROR "STDOUT_*_REGEX cannot be compiled with STDOUT_MATCHES_JSON or STDOUT_EQUALS_FILE")
  endif()
elseif(STDOUT_MATCHES_JSON OR STDOUT_EQUALS_FILE)
  string(RANDOM LENGTH 8 random_suffix)
  string(CONCAT test_STDOUT_FILE "add_test_detail.tmp." ${random_suffix})
  list(APPEND execute_ARGS OUTPUT_FILE ${test_STDOUT_FILE})
endif()
if(STDERR_PASS_REGEX OR STDERR_FAIL_REGEX)
  list(APPEND execute_ARGS ERROR_VARIABLE test_STDERR)
  if (STDERR_EQUALS_FILE)
    message(FATAL_ERROR "STDERR_*_REGEX cannot be compiled with STDERR_EQUALS_FILE")
  endif()
elseif(STDERR_EQUALS_FILE)
  string(RANDOM LENGTH 8 random_suffix)
  string(CONCAT test_STDERR_FILE "add_test_detail.tmp." ${random_suffix})
  list(APPEND execute_ARGS ERROR_FILE ${test_STDERR_FILE})
endif()

# Log our actual command
string(REPLACE ";" " " test_LAUNCHER_ARGS_LOGGED "${TEST_LAUNCHER_ARGS}")
string(REPLACE ";" " " test_BINARY_ARGS_LOGGED "${TEST_BINARY_ARGS}")
message(STATUS "\ntest command: ${TEST_LAUNCHER} ${test_LAUNCHER_ARGS_LOGGED} ${TEST_BINARY} ${test_BINARY_ARGS_LOGGED}\n")

# Run the binary.
execute_process(COMMAND
                ${TEST_LAUNCHER} ${TEST_LAUNCHER_ARGS} ${TEST_BINARY} ${TEST_BINARY_ARGS}
                RESULT_VARIABLE test_EXIT_STATUS
                ${execute_ARGS})

if(test_STDOUT)
  message(STATUS "stdout:\n${test_STDOUT}")
endif()
if(test_STDERR)
  message(STATUS "stderr:\n${test_STDERR}")
endif()

# Perform any requested checks.

if(EXIT_STATUS)
  if(EXIT_STATUS STREQUAL "NONZERO")
    if(test_EXIT_STATUS EQUAL "0")
      list(APPEND test_FAILURES "Expected non-zero exit status but got 0")
    endif()
  else()
    # Some HPC runtime environments may effectively convert any non-zero exit
    # to 137 or 143 by sending SIGKILL to "failed" processes, so treat it as acceptable
    # in case *any* non-zero result is considered success.
    if(NOT test_EXIT_STATUS EQUAL EXIT_STATUS AND NOT test_EXIT_STATUS EQUAL "137" AND NOT test_EXIT_STATUS EQUAL "143")
      list(APPEND test_FAILURES "Expected exit status ${EXIT_STATUS} but got ${test_EXIT_STATUS}")
    endif()
  endif()
else()
  if(NOT test_EXIT_STATUS EQUAL "0")
    list(APPEND test_FAILURES "Process exited with non-zero exit status: ${test_EXIT_STATUS}")
  endif()
endif()

if(STDOUT_MATCHES_JSON)
  execute_process(COMMAND
                  ${PYTHON3_EXECUTABLE} ${BIF3_JSON_TEST} ${STDOUT_MATCHES_JSON} ${test_STDOUT_FILE}
                  RESULT_VARIABLE json_EXIT_STATUS)
  if(NOT json_EXIT_STATUS EQUAL "0")
    list(APPEND test_FAILURES "stdout did not have equivalent JSON to file: ${STDOUT_MATCHES_JSON}")
  endif()
endif()

if(STDOUT_EQUALS_FILE)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E compare_files ${STDOUT_EQUALS_FILE} ${test_STDOUT_FILE}
    RESULT_VARIABLE compare_EXIT_STATUS)
  if(NOT compare_EXIT_STATUS EQUAL "0")
    list(APPEND test_FAILURES "stdout did not match contents of file: ${STDOUT_EQUALS_FILE}")
  endif()
endif()

if(STDOUT_PASS_REGEX)
  foreach(test_REGEX IN LISTS STDOUT_PASS_REGEX)
    if(NOT test_STDOUT MATCHES "${test_REGEX}")
      list(APPEND test_FAILURES "stdout did not match regular expression: ${test_REGEX}")
    endif()
  endforeach()
endif()

if(STDOUT_FAIL_REGEX)
  foreach(test_REGEX IN LISTS STDOUT_FAIL_REGEX)
    if(test_STDOUT MATCHES "${test_REGEX}")
      list(APPEND test_FAILURES "stdout unexpectedly matched regular expression: ${test_REGEX}")
    endif()
  endforeach()
endif()

if(STDERR_EQUALS_FILE)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E compare_files ${STDERR_EQUALS_FILE} ${test_STDERR_FILE}
    RESULT_VARIABLE compare_EXIT_STATUS)
  if(NOT compare_EXIT_STATUS EQUAL "0")
    list(APPEND test_FAILURES "stderr did not match contents of file: ${STDERR_EQUALS_FILE}")
  endif()
endif()

if(STDERR_PASS_REGEX)
  foreach(test_REGEX IN LISTS STDERR_PASS_REGEX)
    if(NOT test_STDERR MATCHES "${test_REGEX}")
      list(APPEND test_FAILURES "stderr did not match regular expression: ${test_REGEX}")
    endif()
  endforeach()
endif()

if(STDERR_FAIL_REGEX)
  foreach(test_REGEX IN LISTS STDERR_FAIL_REGEX)
    if(test_STDERR MATCHES "${test_REGEX}")
      list(APPEND test_FAILURES "stderr unexpectedly matched regular expression: ${test_REGEX}")
    endif()
  endforeach()
endif()

# Clean up files before exiting.
if(test_STDOUT_FILE)
  file(REMOVE ${test_STDOUT_FILE})
endif()
if(test_STDERR_FILE)
  file(REMOVE ${test_STDERR_FILE})
endif()

# Print out each test failure, and bail if there were any.
list(LENGTH test_FAILURES test_FAIL_COUNT)

if(test_FAIL_COUNT GREATER "0")
  foreach(failure IN LISTS test_FAILURES)
    message(STATUS ${failure})
  endforeach()

  # TODO: Figure out a better way to indicate a test failure without giving the line number of this file.
  message(FATAL_ERROR "${test_FAIL_COUNT} test conditions failed")
endif()

# vim: sw=2 ts=2
