# Before including this module, you must set SOURCES_FOR_DOXYGEN, and
# for each Doxygen tag FOO, you can override the default value by setting
# the CMake variable DOXYGEN_FOO.  The tags PROJECT_NAME, PROJECT_VERSION,
# and PROJECT_BRIEF will be set automatically using values from the latest
# project() command (PROJECT_BRIEF comes from DESCRIPTION).

cmake_minimum_required(VERSION 3.26)

# the next line should invoke FindDoxygen.cmake
find_package(Doxygen REQUIRED OPTIONAL_COMPONENTS dot mscgen dia)

string(TOLOWER ${PROJECT_NAME} PROJECT_NAME_LC)
# the next command suppresses transcripts
set(DOXYGEN_QUIET YES)
# the next command suppresses warnings about undocumented things
set(DOXYGEN_EXTRACT_ALL YES)

# OPTIONS_FOR_DOXYGEN can be set to "USE_STAMP_FILE" if all the sources
# are files rather than directories.  WORKING_DIRECTORY is redundant here.
doxygen_add_docs(${PROJECT_NAME_LC}_doxygen ${SOURCES_FOR_DOXYGEN}
                 ALL ${OPTIONS_FOR_DOXYGEN}
                 WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

install(
  DIRECTORY   ${CMAKE_CURRENT_BINARY_DIR}/html
  DESTINATION share/doc/${PROJECT_NAME_LC}
  DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_EXECUTE OWNER_WRITE
    GROUP_READ GROUP_EXECUTE
    WORLD_READ WORLD_EXECUTE
  FILE_PERMISSIONS
    OWNER_READ OWNER_WRITE
    GROUP_READ
    WORLD_READ
)
