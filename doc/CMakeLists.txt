cmake_minimum_required(VERSION 3.26 FATAL_ERROR)

set(SOURCES_FOR_DOXYGEN README.md INSTALL.md example)
set(DOXYGEN_EXAMPLE_PATH example)
set(DOXYGEN_USE_MDFILE_AS_MAINPAGE README.md)
include(Doxygen)

install(
  FILES ${CMAKE_SOURCE_DIR}/doc/openflame-perlpod.css
  DESTINATION share/doc/openflame/html
  PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
)
install(
  DIRECTORY   ${CMAKE_CURRENT_SOURCE_DIR}/example/
  DESTINATION share/doc/${PROJECT_NAME_LC}/example)
install(CODE  "execute_process(COMMAND mandb ${CMAKE_INSTALL_PREFIX}/share/man)")
