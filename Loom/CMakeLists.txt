cmake_minimum_required(VERSION 3.26 FATAL_ERROR)
if(POLICY CMP0144)
  cmake_policy(SET CMP0144 NEW)
endif()


project(Loom LANGUAGES C VERSION 3.0.1)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake/modules")

if (NOT DEFINED LOOM_CFLAGS)
  set(LOOM_CFLAGS "-Wall" CACHE STRING "Compiler flags for Loom sources")
else()
  set(LOOM_CFLAGS "-Wall;${LOOM_CFLAGS}" CACHE STRING "Compiler flags for Loom sources" FORCE)
endif()

# Used to configure OpenFlame module file
set(JEMALLOC_MODULE 0 PARENT_SCOPE)

set(LOOM_USE_JEMALLOC OFF CACHE BOOL "Specify whether Loom should use jemalloc")
if(LOOM_USE_JEMALLOC)
  find_package(Jemalloc COMPONENTS static REQUIRED MODULE)
  if(BUILD_SHARED)
    find_package(Jemalloc COMPONENTS static shared REQUIRED MODULE)
  endif()
  set(JEMALLOC_MODULE 1 PARENT_SCOPE)
endif()

set(CMAKE_THREAD_PREFER_PTHREAD ON)
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
list(APPEND LOOM_LINK_LIBRARIES Threads::Threads)

include(CheckCCompilerFlag)
include(CheckCSourceCompiles)
include(CheckSymbolExists)
include(CMakePushCheckState)

# Our macros
include(POD)
include(ConfigCheckHelpers)

ensure_headers_exist(stdint.h stdatomic.h)
ensure_types_exist("_Atomic uint64_t" __int128)

check_c_compiler_flag(-mcx16 HAVE_CX16)
if(HAVE_CX16)
  list(APPEND LOOM_COMPILE_OPTIONS -mcx16)
endif()

cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_FLAGS "${LOOM_COMPILE_OPTIONS}")
check_c_source_compiles("
#include <stdatomic.h>
_Atomic __int128 zero = 0;
int main(void) {
#if defined(__llvm__) || !defined(__GNUC__) || !defined(__x86_64__)
  return atomic_load(&zero);
#else
  return 0;  // in this case Loom uses in-line asm for 128-bit atomics
#endif
}
" LIBATOMIC_NOT_REQUIRED)
if(LIBATOMIC_NOT_REQUIRED)
  set(LIBATOMIC_REQUIRED FALSE)
else()
  set(LIBATOMIC_REQUIRED TRUE)
  if(BUILD_SHARED)
    find_package(Atomic COMPONENTS static shared)
  else()
    find_package(Atomic COMPONENTS static)
  endif()
endif()
cmake_pop_check_state()

cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_DEFINITIONS -D_GNU_SOURCE)
ensure_symbols_exist(SYMBOLS sched_getcpu sched_getaffinity sched_setaffinity FILES sched.h)
list(APPEND LOOM_COMPILE_DEFINITIONS -D_GNU_SOURCE)
cmake_pop_check_state()

cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_FLAGS "${LOOM_COMPILE_OPTIONS}")
check_c_source_compiles("
int main(void) {
  unsigned long long zero = 0;
  return __builtin_popcountll(zero);
}
" HAVE___BUILTIN_POPCOUNTLL)
cmake_pop_check_state()

configure_file(config.h.in config.h @ONLY)
list(APPEND LOOM_COMPILE_DEFINITIONS -DL1D_LINESIZE=64 -DHAVE_CONFIG_H)

set(loom_sources
  barrier.c common.c create.c execute.c loom.c parallel.c serial.c tangled.c
  queue/deque.c queue/fifo.c queue/mpdq.c hw/linux.c hw/parse.c)

add_library(loom_object OBJECT ${loom_sources})
set_target_properties(loom_object PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
target_include_directories(loom_object PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
  $<INSTALL_INTERFACE:include>)
target_compile_definitions(loom_object PUBLIC ${LOOM_COMPILE_DEFINITIONS})
target_compile_features(loom_object PRIVATE c_std_11)
target_compile_options(loom_object PUBLIC ${LOOM_COMPILE_OPTIONS})

add_library(loom STATIC $<TARGET_OBJECTS:loom_object>)
list(APPEND LOOM_EXPORT_TARGETS loom)
if(BUILD_SHARED)
  add_library(loom_shared SHARED $<TARGET_OBJECTS:loom_object>)
  set_target_properties(loom_shared PROPERTIES
    OUTPUT_NAME loom
    SOVERSION   7
    VERSION     7.0.0)
  list(APPEND LOOM_EXPORT_TARGETS loom_shared)
endif()

foreach(target IN LISTS LOOM_EXPORT_TARGETS)
  target_include_directories(${target} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:include>)
  target_link_libraries(${target} PUBLIC ${LOOM_LINK_LIBRARIES})
endforeach()
if(TARGET Atomic::static)
  target_link_libraries(loom PUBLIC Atomic::static)
endif()
if(TARGET loom_shared AND TARGET Atomic::shared)
  target_link_libraries(loom_shared PRIVATE Atomic::shared)
  get_target_property(LIBATOMIC_LOCATION Atomic::shared IMPORTED_LOCATION)
  get_filename_component(LIBATOMIC_PATH "${LIBATOMIC_LOCATION}" DIRECTORY)
  set_property(TARGET loom_shared APPEND
    PROPERTY BUILD_RPATH ${LIBATOMIC_PATH})
  set_property(TARGET loom_shared APPEND
    PROPERTY INSTALL_RPATH ${LIBATOMIC_PATH})
endif()

if(TARGET Jemalloc::static)
  target_link_libraries(loom PUBLIC Jemalloc::static)
endif()
if(TARGET loom_shared AND TARGET Jemalloc::shared)
  target_link_libraries(loom_shared PUBLIC Jemalloc::shared)
  get_target_property(JEMALLOC_LOCATION Jemalloc::shared IMPORTED_LOCATION)
  get_filename_component(JEMALLOC_PATH "${JEMALLOC_LOCATION}" DIRECTORY)
  set_property(TARGET loom_shared APPEND
    PROPERTY BUILD_RPATH ${JEMALLOC_PATH})
  set_property(TARGET loom_shared APPEND
    PROPERTY INSTALL_RPATH ${JEMALLOC_PATH})
endif()

add_library(Loom::loom ALIAS loom)
if(TARGET loom_shared)
  add_library(Loom::loom_shared ALIAS loom_shared)
endif()

if(BUILD_TESTING)
  add_subdirectory(check)
  add_subdirectory(check2)
endif()

message(STATUS
  "${PROJECT_NAME} ${PROJECT_VERSION}
   Prefix.............: ${CMAKE_INSTALL_PREFIX}
   multithreaded......: ${CMAKE_THREAD_LIBS_INIT}
   valgrind check.....: ${VALGRIND}
   CPPFLAGS...........: ${LOOM_COMPILE_DEFINITIONS}
   Loom_CFLAGS........: ${LOOM_COMPILE_OPTIONS}
   OpenFlame_CFLAGS...: ${OPENFLAME_CFLAGS}
   libatomic required.: ${LIBATOMIC_REQUIRED}
   using jemalloc.....: ${LOOM_USE_JEMALLOC}"
  )
# Append the OpenFlame compiler flags to the library flags
set(LOOM_CFLAGS "${OPENFLAME_CFLAGS};${LOOM_COMPILE_OPTIONS}")

install(
  TARGETS ${LOOM_EXPORT_TARGETS}
  EXPORT  LoomTargets
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib/shared
  )
install(
  EXPORT      LoomTargets
  DESTINATION lib/cmake/Loom
  NAMESPACE   Loom::)
install(
  FILES
    loom.h
    loomify.h
  DESTINATION
    include
  )
install(
  FILES
    cmake/modules/FindAtomic.cmake
    cmake/modules/FindJemalloc.cmake
  DESTINATION
    lib/cmake/Loom/modules
  )

if(LOOM_USE_JEMALLOC)
  set(LOOM_PC_DEPS "jemalloc")
endif()

if(CMAKE_USE_PTHREADS_INIT)
  set(LOOM_PC_LIBS "-pthread")
  set(LOOM_PC_CFLAGS "-pthread")
endif()

if(LIBATOMIC_REQUIRED)
  set(LOOM_PC_LIBS "${LOOM_PC_LIBS} -latomic")
endif()

set(LOOM_LIBDIR "lib")
configure_file(loom.pc.in loom-static.pc @ONLY)
install(
  FILES       ${PROJECT_BINARY_DIR}/loom-static.pc
  DESTINATION lib/pkgconfig
  RENAME      loom.pc)

if(TARGET loom_shared)
  set(LOOM_LIBDIR "lib/shared")
  configure_file(loom.pc.in loom-shared.pc @ONLY)
  install(
    FILES       ${PROJECT_BINARY_DIR}/loom-shared.pc
    DESTINATION lib/shared/pkgconfig
    RENAME      loom.pc)
endif()

if(BUILD_DOCUMENTATION)
  add_subdirectory(doc)
endif()

include(CMakePackageConfigHelpers)
write_basic_package_version_file("LoomVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
configure_package_config_file(LoomConfig.cmake.in LoomConfig.cmake
  INSTALL_DESTINATION lib/cmake/Loom)
install(
  FILES
    ${PROJECT_BINARY_DIR}/LoomConfig.cmake
    ${PROJECT_BINARY_DIR}/LoomVersion.cmake
  DESTINATION
    lib/cmake/Loom)
