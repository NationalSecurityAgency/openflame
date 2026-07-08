cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(
  actimer
  VERSION 1.4.5
  LANGUAGES C
)

# Setting C standard to build this library
set(CMAKE_C_STANDARD 99)

# OPENFLAME macros
include(add_test_detailed)
include(FindPackageOrTarget)
include(POD)

find_package(Threads)
find_package_or_target(Openflame Openflame::headers REQUIRED)

configure_file(actimer.h actimer.c COPYONLY)

add_library(actimer STATIC actimer.c)
set(warnings -Wall -Wno-unused)
target_compile_options(actimer PRIVATE ${warnings})

target_include_directories(
  actimer
  PUBLIC $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>
         $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}> $<INSTALL_INTERFACE:include>)

target_compile_definitions(
  actimer PRIVATE ACTIMER_MODULE_NAME=libactimer ACTIMER_MAIN ACTIMER_LIBRARY
  PACKAGE_VERSION="${PROJECT_VERSION}")

target_link_libraries(actimer PUBLIC Openflame::headers rt Threads::Threads)

message(STATUS
  "${PROJECT_NAME} ${PROJECT_VERSION}
   Actimer_CFLAGS....: ${ACTIMER_CFLAGS}
   OpenFlame_CFLAGS..: ${OPENFLAME_CFLAGS}"
  )

# Append the OpenFlame compiler flags to the library flags
set(ACTIMER_CFLAGS "${OPENFLAME_CFLAGS};${ACTIMER_CFLAGS}")

if(BUILD_TESTING)
  if(ENABLE_VALGRIND)
    find_program(VALGRIND valgrind)

    # Helgrind appears not to understand musl's pthreads implementation. It
    # flags a trivial C program with an empty main as erroneous if it is
    # compiled with -pthread. The only relevant bug report, open as of
    # 2024-01-04, appears to be #382083, specifically comment 3:
    # https://bugs.kde.org/show_bug.cgi?id=382083#c3
    if(LIBC_IS_MUSL)
      set(ENABLE_HELGRIND NO)
      message(WARNING "musl libc detected; omitting Helgrind tests")
    else()
      set(ENABLE_HELGRIND YES)
    endif()
  endif()

  add_executable(tester tester.c minion.c)
  target_compile_options(tester PRIVATE ${warnings})
  target_link_libraries(tester actimer)

  add_executable(standalone tester.c minion.c)
  target_compile_options(standalone PRIVATE ${warnings})
  target_compile_definitions(standalone PRIVATE ACTIMER_MAIN)
  target_link_libraries(standalone Openflame::headers rt Threads::Threads)

  add_executable(threadless tester.c minion.c)
  target_compile_options(threadless PRIVATE ${warnings})
  target_compile_definitions(threadless PRIVATE ACTIMER_MAIN ACTIMER_PTHREADS=0)
  target_link_libraries(threadless Openflame::headers rt)

  foreach(testprog tester standalone threadless)
    add_test_detailed(${testprog} ${testprog})

    if(VALGRIND)
      add_test_detailed(${testprog}-valgrind
        ${VALGRIND} --quiet --leak-check=full --error-exitcode=1
        ${CMAKE_CURRENT_BINARY_DIR}/${testprog}
      )

      if(ENABLE_HELGRIND)
        add_test_detailed(${testprog}-helgrind
          ${VALGRIND} --quiet --tool=helgrind --error-exitcode=1
          ${CMAKE_CURRENT_BINARY_DIR}/${testprog}
        )
      endif()
    endif()
  endforeach()
endif()

if (BUILD_DOCUMENTATION)
  add_subdirectory(doc)
endif()

# Set variables for the pkg-config file These are only here to allow the
# autotools and CMake builds to co-exist. If the autotools build ever goes away
# then these variables could just be baked into the pkg-config file.
set(PTHREAD_CFLAGS "")
set(prefix ${CMAKE_INSTALL_PREFIX})
set(exec_prefix ${CMAKE_INSTALL_PREFIX}/bin)
set(libdir ${CMAKE_INSTALL_PREFIX}/lib)
set(includedir ${CMAKE_INSTALL_PREFIX}/include)

get_target_property(PTHREAD_LIBS Threads::Threads INTERFACE_LINK_LIBRARIES)
if(NOT PTHREAD_LIBS)
  set(PTHREAD_LIBS "")
endif()
configure_file(actimer.pc.in actimer.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/actimer.pc DESTINATION lib/pkgconfig)

# ## Distribution set(ARCHIVE_NAME ${PROJECT_NAME}-${PROJECT_VERSION}.tar.gz)
# add_custom_target(actimer-dist WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
# COMMAND git archive --format=tar.gz -o
# ${CMAKE_CURRENT_BINARY_DIR}/${ARCHIVE_NAME} --prefix=${PROJECT_NAME}/ HEAD)

# Installation
install(
  TARGETS actimer
  EXPORT ActimerTargets
  ARCHIVE DESTINATION lib)

add_library(Actimer::actimer ALIAS actimer)
install(
  EXPORT ActimerTargets
  FILE ActimerTargets.cmake
  NAMESPACE Actimer::
  DESTINATION lib/cmake/Actimer)

install(FILES actimer.h DESTINATION include)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
  "ActimerVersion.cmake"
  VERSION ${Actimer_VERSION}
  COMPATIBILITY SameMajorVersion)
configure_package_config_file(ActimerConfig.cmake.in ActimerConfig.cmake
                              INSTALL_DESTINATION lib/cmake/Actimer)
install(FILES ${PROJECT_BINARY_DIR}/ActimerConfig.cmake
              ${PROJECT_BINARY_DIR}/ActimerVersion.cmake
        DESTINATION lib/cmake/Actimer)
