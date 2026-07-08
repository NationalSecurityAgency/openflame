cmake_minimum_required(VERSION 3.26.3)

include(FindPackageHandleStandardArgs)

find_program(Cases_EXECUTABLE cases.pl HINTS ${CMAKE_SOURCE_DIR}/Cases)

if(Cases_EXECUTABLE)
  include(configure_file_with_cases)
endif()

find_package_handle_standard_args(Cases DEFAULT_MSG Cases_EXECUTABLE)
