
cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

if(NOT POD_FOUND)
  message(FATAL_ERROR "Could not find POD.")
endif()

pod2manhtml(usort 7 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
pod2manhtml(usort_cleanup 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
pod2manhtml(usort_create 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
pod2manhtml(usort_destroy 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
pod2manhtml(usort_error_string 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
pod2manhtml(usort_get_scratch_size 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
pod2manhtml(usort_pack 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
pod2manhtml(usort_sort 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
pod2manhtml(usortx 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css usort)
