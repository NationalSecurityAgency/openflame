cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

find_package(POD)
if (NOT POD_FOUND)
  message(STATUS "pod2man/pod2html not found, documentation won't build")
endif()

set(POD_SRCS_3
  loom_affinity.pod
  loom_begin_serial.pod
  loom_create.pod
  loom_create_spmd.pod
  loom_default_threads.pod
  loom_enqueue.pod
  loom_execute.pod
  loom_get_result.pod
  loom_pattern.pod
  loom_post_result.pod
  loom_split.pod
  loomify.pod
)

foreach(pod_src ${POD_SRCS_3})
  set(FULL_PATH_POD_SRCS_3 ${FULL_PATH_POD_SRCS_3} ${CMAKE_CURRENT_SOURCE_DIR}/${pod_src})
endforeach()

add_custom_target(loom-doc)

if (BUILD_DOCUMENTATION)
  find_program(POD2MAN_EXE NAMES pod2man)
  find_program(POD2HTML_EXE NAMES pod2html)
  find_program(POD2LATEX_EXE NAMES pod2latex)
  find_program(PDFLATEX_EXE NAMES pdflatex)
  if (NOT POD2MAN_EXE OR NOT POD2HTML_EXE)
    message(STATUS "pod2man/pod2html not found, documentation won't be built")
  endif()

  if (POD2LATEX_EXE AND PDFLATEX_EXE)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/pdf)
    add_custom_command(
      WORKING_DIRECTORY
        ${CMAKE_CURRENT_BINARY_DIR}/pdf
      OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/pdf/loom.pdf
      COMMAND
        ${POD2LATEX_EXE} -modify -full
        --prefile=${CMAKE_CURRENT_SOURCE_DIR}/loom-pre.tex
        --postfile=${CMAKE_CURRENT_SOURCE_DIR}/loom-post.tex
        -out ${CMAKE_CURRENT_BINARY_DIR}/pdf/loom.tex
        ${CMAKE_CURRENT_SOURCE_DIR}/loom.pod ${FULL_PATH_POD_SRCS_3}
      COMMAND
        ${PDFLATEX_EXE} -interaction=batchmode
        -output-directory=${CMAKE_CURRENT_BINARY_DIR}/pdf
        ${CMAKE_CURRENT_BINARY_DIR}/pdf/loom.tex
        1>/dev/null
      COMMAND
        ${PDFLATEX_EXE} -interaction=batchmode
        -output-directory=${CMAKE_CURRENT_BINARY_DIR}/pdf
        ${CMAKE_CURRENT_BINARY_DIR}/pdf/loom.tex
        1>/dev/null
      DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/loom.pod
        ${FULL_PATH_POD_SCRS_3}
      )

    add_custom_target(loom-doc-pdf ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/pdf/loom.pdf)
    add_dependencies(loom-doc loom-doc-pdf)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/pdf/loom.pdf
      DESTINATION share/doc/loom/pdf
      PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)

  else()
    if( NOT POD2LATEX_EXE)
      message(STATUS "pod2latex not found.  PDF won't be built.")
    endif()
    if( NOT PDFLATEX_EXE )
      message(STATUS "pdflatex not found. PDF won't be built.")
    endif()
  endif()

  pod2manhtml(loom 7 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css loom)
  foreach(pod_src ${POD_SRCS_3})
    get_filename_component(pod_basename ${pod_src} NAME_WE)
    pod2manhtml(${pod_basename} 3 ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css loom)
  endforeach()

  install(FILES loom_V1.pdf
    DESTINATION share/doc/loom/pdf
    PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)

endif()
