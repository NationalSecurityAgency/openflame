cmake_minimum_required(VERSION 3.26.3)

find_program(POD2MAN_EXE NAMES pod2man)
find_program(POD2HTML_EXE NAMES pod2html)

# Handle the QUIETLY and REQUIRED arguments and set POD2HTML_FOUND to true
include(FindPackageHandleStandardArgs)

find_package_handle_standard_args(POD DEFAULT_MSG POD2MAN_EXE POD2HTML_EXE)
mark_as_advanced(POD2MAN_EXE POD2HTML_EXE)
