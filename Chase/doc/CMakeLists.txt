find_package(POD)
if (NOT POD_FOUND)
  message(STATUS "pod2man/pod2html not found, documentation won't build")
endif()

pod2manhtml(chase 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css chase)
