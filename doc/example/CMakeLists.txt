# This is a short example showing how to link an executable to Actimer and
# MppUtil and enabling Mpp Profiling for the application.

cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(OpenflameExample)

find_package(MppUtil REQUIRED)
find_package(Actimer REQUIRED)

add_executable(example example.c)
target_link_libraries(example Actimer::actimer MppUtil::MppUtil)

if(TARGET MppUtil::Prof)
  add_executable(example_prof example.c)
  target_link_libraries(example_prof PRIVATE Actimer::actimer MppUtil::Prof)
  target_compile_definitions(example_prof PRIVATE MPP_PROFILE)
elseif()
  message(STATUS "MppUtil not configured for profiling.")
endif()


find_package(Loom REQUIRED)

add_executable(loom_example loom_example.c)
target_link_libraries(loom_example Loom::loom)

if(TARGET Loom::loom_shared)
  add_executable(loom_shared_example loom_example.c)
  target_link_libraries(loom_shared_example Loom::loom_shared)
endif()
