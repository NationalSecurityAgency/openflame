cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

install(FILES convey_v0.5.pdf
  DESTINATION share/doc/convey/pdf
  PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)

find_package(POD)
if (NOT POD_FOUND)
  message(STATUS "pod2man/pod2html not found, documentation won't build")
endif()

set(POD_SRCS_3
  biconvey_advance.pod
  biconvey_begin.pod
  biconvey_borrow.pod
  biconvey_free.pod
  biconvey_new.pod
  biconvey_pull.pod
  biconvey_push.pod
  biconvey_reset.pod
  convey_advance.pod
  convey_begin.pod
  convey_error_string.pod
  convey_features.pod
  convey_free.pod
  convey_new_elastic.pod
  convey_new.pod
  convey_parameter.pod
  convey_pull.pod
  convey_push.pod
  convey_reset.pod
  convey_set_codec.pod
  convey_statistic.pod
  convey_unpull.pod
  )


pod2manhtml(conveyors 7 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css convey)
pod2manhtml(biconveyors 7 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css convey)
foreach(pod_src ${POD_SRCS_3})
  get_filename_component(pod_basename ${pod_src} NAME_WE)
  pod2manhtml(${pod_basename} 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css convey)
endforeach()
