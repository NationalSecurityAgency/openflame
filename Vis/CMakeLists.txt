cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

project(Vpvis LANGUAGES C VERSION 2.2.0)

find_package_or_target(Heap Heap::heap)
if(Heap_FOUND)
  set(HAVE_HEAP 1)
endif()

configure_file(vis.h.in ${CMAKE_CURRENT_BINARY_DIR}/vis.h)

set(source vpvis.c
        vis.c
        vis_analysis.c
        vis_color.c
        vis_draw.c
        vis_event.c
        vis_font.c
        vis_init.c
        vis_io.c
        vis_params.c
        vis_print.c
        vis_util.c
        vis_view.c)

find_package_or_target(Loom Loom::loom)

if (VPROF_ENABLE_VIS)
    if (NOT Loom_FOUND)
        message(FATAL_ERROR "VPROF_ENABLE_VIS requires Loom")
    endif()
    find_package(SDL REQUIRED)
    if (NOT SDL_FOUND)
        message(FATAL_ERROR "vpvis requires SDL")
    endif()

    add_executable(vpvis ${source} vprof_module.c)
    target_compile_options(vpvis PRIVATE "-O3" "-Wall" "-Wextra" "-std=gnu11" "-g")
    target_include_directories(vpvis PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_link_libraries(vpvis PRIVATE SDL vprof Openflame::headers MppUtil::Prof Loom::loom Heap::heap pthread m z)

    # Install visualizers
    install(TARGETS
                vpvis
            EXPORT Vis_Targets
            DESTINATION
                bin)
endif()

if (BUILD_DOCUMENTATION)
  add_subdirectory(doc)
endif()

message(STATUS
  "${PROJECT_NAME} ${PROJECT_VERSION}
   Prefix............: ${CMAKE_INSTALL_PREFIX}
   C Compiler........: ${CMAKE_C_COMPILER} ${COMPILE_OPTIONS} ${COMPILE_DEFINITIONS}
   Enable vprof vis..: ${VPROF_ENABLE_VIS}")
