cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(Cases VERSION 2.3 LANGUAGES NONE)

# Our macros
include(POD)

if (BUILD_DOCUMENTATION)
  add_subdirectory(doc)
endif()

install(
  FILES cases.pl
  DESTINATION bin
  PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ             GROUP_EXECUTE
    WORLD_READ             WORLD_EXECUTE)

include(CMakePackageConfigHelpers)
include(add_test_detailed)

configure_package_config_file(CasesConfig.cmake.in CasesConfig.cmake
  INSTALL_DESTINATION lib/cmake/Cases)

install(
  FILES ${CMAKE_CURRENT_BINARY_DIR}/CasesConfig.cmake
  DESTINATION lib/cmake/Cases
  PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)

install(
  FILES       ${CMAKE_SOURCE_DIR}/cmake/modules/configure_file_with_cases.cmake
  DESTINATION lib/cmake/Cases/modules
  PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)

if(BUILD_TESTING)
  file(COPY cases.pl tester test.in test.out test.sub test.def test.h simplify.awk
    DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
  find_program(SH sh)
  add_test_detailed(test
                    ${SH} tester
                    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
endif()
