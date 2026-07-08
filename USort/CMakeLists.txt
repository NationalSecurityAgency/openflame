cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(USort VERSION 2.2.1 LANGUAGES C)

include(CheckTypeSize)
include(CheckSymbolExists)
include(CheckIncludeFile)
include(CMakePushCheckState)

# Our macros
include(POD)
include(FindPackageOrTarget)
include(add_test_detailed)

if(BUILD_SHARED)
  set(CMAKE_INSTALL_RPATH ${CMAKE_INSTALL_PREFIX}/lib/shared)
  set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
endif()
#
# This section covers autoconf like things
#

option(USORT_ENABLE_PROFILING "Add support for profiling (requires actimer)" OFF)
option(USORT_ENABLE_PARALLEL "Build mult-threaded. (default ON)" ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_C_FLAGS)
  set(CMAKE_C_FLAGS "-O2 -g")
endif()

set(USORT_CACHEKB 1024 CACHE STRING "Cache, KiB/core")

find_package_or_target(Openflame Openflame::headers REQUIRED)

if(USORT_ENABLE_PROFILING)
  find_package_or_target(Actimer Actimer::actimer REQUIRED)
endif()

if(USORT_ENABLE_PARALLEL)
  find_package_or_target(Loom Loom::loom REQUIRED)
else()
  message(STATUS "Parallel usort disabled.")
endif()


if(BUILD_DOCUMENTATION)
  add_subdirectory(doc)
endif(BUILD_DOCUMENTATION)

set(CMAKE_THREAD_PREFER_PTHREAD ON)
find_package(Threads)

if(INSTALL_USORT_BITOPS)
  install(
    FILES
      ${CMAKE_CURRENT_SOURCE_DIR}/include/bitops.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/micro64.h
    DESTINATION include)
endif(INSTALL_USORT_BITOPS)

check_type_size(uint32_t UINT32_T)
if(NOT HAVE_UINT32_T)
       message(FATAL_ERROR "missing uint32_t")
endif()

check_type_size(uint64_t UINT64_T)
if(NOT HAVE_UINT64_T)
  message(FATAL_ERROR "missing uint64_t ${UINT64_T}")
endif()


check_type_size("void*" PTR)
if(NOT HAVE_PTR  OR PTR GREATER 8)
  message(FATAL_ERROR "Unable to build, pointer is larger then 8 bytes")
endif()

file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/test_struct.h "#include \"stdint.h\"
typedef struct{uint32_t t;} test_struct;")

cmake_push_check_state()
set(CMAKE_REQUIRED_INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_EXTRA_INCLUDE_FILES "test_struct.h")

check_type_size("test_struct" TEST_STRUCT)
file(REMOVE ${CMAKE_CURRENT_BINARY_DIR}/test_struct.h)


if (NOT HAVE_TEST_STRUCT OR NOT TEST_STRUCT EQUAL 4)
  message(FATAL_ERROR "Unable to build. Struct has weird padding.")
endif()

cmake_pop_check_state()

check_symbol_exists(posix_memalign "stdlib.h" HAVE_POSIX_MEMALIGN)

if(NOT HAVE_POSIX_MEMALIGN)
  message(FATAL_ERROR "Can't find posix_memalign ${HAVE_POSIX_MEMALIGN}")
endif()

check_library_exists(m fmax "math.h" HAVE_LIBM)
if(NOT HAVE_LIBM)
  message(FATAL_ERROR "Can't find libm")
endif()


check_include_file(inttypes.h HAVE_INTTYPES_H)

if(NOT HAVE_INTTYPES_H)
  message(FATAL_ERROR "Can't find inttypes.h")
endif()

check_include_file(unistd.h HAVE_UNISTD_H)

if(NOT HAVE_UNISTD_H)
  message(FATAL_ERROR "Can't find unistd.h")
endif()

set(USORT_CFLAGS "-Wno-parentheses;-Wno-unused;-Wno-unused-function;-Wno-shift-op-parentheses;")

message(STATUS
  "${PROJECT_NAME} ${PROJECT_VERSION}
   Profiling........: ${USORT_ENABLE_PROFILING}
   Parallelism......: ${USORT_ENABLE_PARALLEL}
   Loom.............: ${Loom_FOUND}
   Prefix...........: ${CMAKE_INSTALL_PREFIX}
   C Compiler.......: ${CMAKE_C_COMPILER} ${COMPILE_OPTIONS} ${COMPILE_DEFINITIONS}
   Cache, KiB/core..: ${USORT_CACHEKB}
   Using pthreads...: ${CMAKE_USE_PTHREADS_INIT}
   USort_CFLAGS.....: ${USORT_CFLAGS}
   OpenFlame_CFLAGS.: ${OPENFLAME_CFLAGS}"
  )

# Append the OpenFlame compiler flags to the library flags
set(USORT_CFLAGS "${OPENFLAME_CFLAGS};${USORT_CFLAGS}")

set(CODELET_SOURCE
  c_bipart c_count c_cull c_index c_near c_pack c_pare
  c_radex c_rpass c_sample c_split c_trim c_upass)

set(EXPANDED_CODELETS    "")
set(PRE_EXPANDED_SOURCES memperm counts)
set(LEGACY_SOURCES       usort)
set(CODELET_HEADERS      lowlevel)
set(EXPANDED_HEADERS     "")


find_package(Cases REQUIRED)
configure_file_with_cases(usort.c usort_x.c)

set(EXPANDED_SOURCES "")
foreach(CODELET ${PRE_EXPANDED_SOURCES})
  message(STATUS "Making ${CODELET}")
  configure_file_with_cases(${CODELET}.c ${CODELET}_x.c)
  list(APPEND EXPANDED_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/${CODELET}_x.c)
endforeach()

set(CODELET_SOURCES "")
foreach (CODELET ${CODELET_SOURCE})
  configure_file_with_cases(${CODELET}.c ${CODELET}_x.c)
  list(APPEND CODELET_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/${CODELET}_x.c)
endforeach()

foreach (CODELET ${CODELET_HEADERS})
  message(STATUS "Codelet header ${CODELET}")
  configure_file_with_cases(${CODELET}.h ${CODELET}_x.h)
  list(APPEND EXPANDED_HEADERS ${CMAKE_CURRENT_BINARY_DIR}/${CODELET}_x.h)
endforeach()

set(_tmp ${EXPANDED_SOURCES})
list(TRANSFORM _tmp REPLACE ${CMAKE_CURRENT_BINARY_DIR}/ "")
message(STATUS "Generated: ${_tmp}")

set_source_files_properties( ${EXPANDED_SOURCES}
  PROPERTIES GENERATED TRUE)

set(REGULAR_SOURCES
  api.c cpu.c execute.c mask.c partition.c plan.c
  p_deal.c sorter.c task.c t_almost.c t_cent.c t_legacy.c
  t_nosort.c t_part.c t_precount.c t_presort.c t_radix.c
  t_split.c t_uniform.c)

add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/USORT.c
  COMMAND cat
  ARGS
    ${REGULAR_SOURCES} ${EXPANDED_SOURCES}
    > ${CMAKE_CURRENT_BINARY_DIR}/USORT.c
  DEPENDS
    ${REGULAR_SOURCES}
    ${EXPANDED_SOURCES}
  WORKING_DIRECTORY
    ${CMAKE_CURRENT_SOURCE_DIR}
  )

set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/USORT.c
  PROPERTIES GENERATED TRUE)

set(ENABLE_PARALLEL ${USORT_ENABLE_PARALLEL})
set(ENABLE_PROFILING ${USORT_ENABLE_PROFILING})
set(HAVE_PTHREAD ${CMAKE_USE_PTHREADS_INIT})
configure_file(config.h.in config.h)

# Create an "object library," which will provide the compiled objects
# for both static and shared libraries, and utest (if enabled)

add_library(usort_object OBJECT
  ${CODELET_SOURCES}
  ${CMAKE_CURRENT_BINARY_DIR}/USORT.c
  ${CMAKE_CURRENT_BINARY_DIR}/usort_x.c
  )
target_sources(usort_object PRIVATE ${EXPANDED_HEADERS})

set_target_properties(usort_object PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_compile_definitions(usort_object
  PRIVATE PRIVATE=static
  PRIVATE HAVE_CONFIG_H=1
  )
target_compile_options(usort_object PRIVATE ${USORT_CFLAGS})

target_include_directories(usort_object
  PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
  $<INSTALL_INTERFACE:include>
  )

target_link_libraries(usort_object PRIVATE Openflame::headers)

if(CMAKE_USE_PTHREADS_INIT)
endif(CMAKE_USE_PTHREADS_INIT)
target_compile_features(usort_object PUBLIC c_std_99)
list(APPEND USORT_LINK_LIBRARIES Threads::Threads)

if(USORT_ENABLE_PROFILING)
  list(APPEND USORT_LINK_LIBRARIES Actimer::actimer)
endif()

target_link_libraries(usort_object PUBLIC ${USORT_LINK_LIBRARIES})
if(USORT_ENABLE_PARALLEL)
  target_link_libraries(usort_object PUBLIC Loom::loom)
endif()

# Create static and shared libraries, as specified

add_library(usort STATIC $<TARGET_OBJECTS:usort_object>)
target_link_libraries(usort PUBLIC ${USORT_LINK_LIBRARIES})
target_compile_options(usort PRIVATE ${USORT_CFLAGS})
if(USORT_ENABLE_PARALLEL)
  target_link_libraries(usort PUBLIC Loom::loom)
endif()
set(USORT_EXPORT_TARGETS usort)
if(BUILD_SHARED)
  add_library(usort_shared SHARED $<TARGET_OBJECTS:usort_object>)
  set_target_properties(usort_shared PROPERTIES OUTPUT_NAME usort)
  target_link_libraries(usort_shared PUBLIC ${USORT_LINK_LIBRARIES})
  target_compile_options(usort_shared PRIVATE ${USORT_CFLAGS})
  if(USORT_ENABLE_PARALLEL)
    target_link_libraries(usort_shared PUBLIC Loom::loom_shared)
  endif()
  list(APPEND USORT_EXPORT_TARGETS usort_shared)
endif()
foreach(target IN LISTS USORT_EXPORT_TARGETS)
  target_include_directories(${target}
    PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:include>
    )
endforeach()

install(TARGETS ${USORT_EXPORT_TARGETS}
  EXPORT USortTargets
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib/shared
  )
install(EXPORT USortTargets
  DESTINATION lib/cmake/USort
  NAMESPACE USort::
  FILE USortTargets.cmake
)

add_library(USort::usort ALIAS usort)

# Create utest
#
# Here, we build utest based on all the same sources that produce
# usort. We elide static linkage of private symbols, as utest needs
# some usort-internal symbols.

if(BUILD_TESTING)
  add_executable(utest utest.c testing.c
    ${REGULAR_SOURCES} ${EXPANDED_SOURCES} ${CODELET_SOURCES})
  target_sources(utest PRIVATE ${EXPANDED_HEADERS})

  target_include_directories(utest
    PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    )

  target_compile_definitions(utest PRIVATE HAVE_CONFIG_H=1)
  target_compile_options(utest PRIVATE ${USORT_CFLAGS})

  target_link_libraries(utest Openflame::headers)
  if(CMAKE_USE_PTHREADS_INIT)
    target_link_libraries(utest Threads::Threads)
  endif()
  if(USORT_ENABLE_PARALLEL)
    target_link_libraries(utest Loom::loom)
  endif()
  add_executable(xtester xtester.c)
  file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/regression
    DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(xtester Openflame::headers usort rt )
  target_compile_options(xtester PRIVATE ${USORT_CFLAGS})
  add_test_detailed(xtester xtester)
  add_test_detailed(regression regression)
endif(BUILD_TESTING)

if(USORT_ENABLE_PARALLEL)
  add_executable(ubench ubench.c testing.c)
  target_compile_definitions(ubench PRIVATE HAVE_CONFIG_H=1)
  target_compile_options(ubench PRIVATE ${USORT_CFLAGS})
  if(BUILD_TESTING)
    target_include_directories(utest
      PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>)
  endif()
  target_link_libraries(ubench Openflame::headers usort)
  install(TARGETS ubench DESTINATION bin)
endif()

install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/usort.h
  DESTINATION include
  )


set(prefix      ${CMAKE_INSTALL_PREFIX})
set(exec_prefix ${CMAKE_INSTALL_PREFIX}/bin)
set(libdir      ${CMAKE_INSTALL_PREFIX}/lib)
set(includedir  ${CMAKE_INSTALL_PREFIX}/include)

configure_file(usort.pc.in usort.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/usort.pc
  DESTINATION lib/pkgconfig)

if(BUILD_SHARED)
  set(libdir      ${CMAKE_INSTALL_PREFIX}/lib/shared)
  configure_file(usort.pc.in usort_shared.pc @ONLY)
  install(
    FILES ${CMAKE_CURRENT_BINARY_DIR}/usort_shared.pc
    DESTINATION lib/shared/pkgconfig
    RENAME usort.pc)
endif()

include(CMakePackageConfigHelpers)
write_basic_package_version_file("${PROJECT_NAME}Version.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
configure_package_config_file(${PROJECT_NAME}Config.cmake.in
  ${PROJECT_NAME}Config.cmake
  INSTALL_DESTINATION lib/cmake/USort)
install(
  FILES
    ${PROJECT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
    ${PROJECT_BINARY_DIR}/${PROJECT_NAME}Version.cmake
  DESTINATION
    lib/cmake/USort)



