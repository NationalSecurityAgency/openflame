cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

find_package(POD)
if (NOT POD_FOUND)
  message(STATUS "pod2man/pod2html not found, documentation won't build")
endif()

pod2manhtml(micro64 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css headers)
pod2manhtml(bitops 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css headers)
pod2manhtml(multisort 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css headers)
pod2manhtml(xorspp 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css headers)
  
