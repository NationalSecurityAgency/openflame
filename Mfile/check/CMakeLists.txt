cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

find_package(Python3 REQUIRED)
include(add_test_detailed)

foreach(test IN ITEMS size open read-write slice truncate)
  file(COPY check-mfile-${test} DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
  add_executable(mfile-${test} mfile-${test}.c)
  target_link_libraries(mfile-${test} mfile)
  target_include_directories(mfile-${test} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

  add_test_detailed(${test} check-mfile-${test})
endforeach()

