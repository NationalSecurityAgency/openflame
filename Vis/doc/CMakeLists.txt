cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

find_package(POD)
if (NOT POD_FOUND)
  message(STATUS "pod2man/pod2html not found, documentation won't be built")
endif()

pod2manhtml(vpvis 1 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css vpvis)
