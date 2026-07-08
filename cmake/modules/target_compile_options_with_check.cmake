 # This file is processed by a cmake command which extracts all lines which
 # begin with a "#" (i.e., cmake comments) and writes them back with that
 # character stripped off. All other lines are removed. The output file is
 # intended to contain valid doxygen markdown. Any comments that should not be
 # included in the final mark down (such as this one) should begin with a
 # leading space.

cmake_minimum_required(VERSION 3.26.3 FATAL_ERROR)

include(CheckCCompilerFlag)
include(CheckCXXCompilerFlag)

# target_compile_options_with_check {#target_compile_options_with_check}
# ==============================
#
# Add a list of compilation options to a target (in the CMake sense of the
# word), checking each to make sure it is accepted.
#
# Prototype
# ===================
#
#     target_compile_options_with_check(
#       <target> <language> <scope>
#       <flag1> [flag2] [...]
#     )
#
# The scope must be one of INTERFACE, PUBLIC, or PRIVATE, and must be
# appropriate for the given target.
#
# The language may be either C or CXX. The language must be enabled for your
# project at the time this function is invoked. To add an option for both
# languages, call this function twice.
#
# The flag arguments will be passed to the C/C++ compiler verbatim, so must not
# contain generator expressions.
#
# Examples
# ==================
#
# Turn on pedantic warnings for all C compilation units in mylib, but not
# programs that link against it:
#
#     target_compile_options_with_check(mylib C PRIVATE -pedantic)
#
# See Also
# ============
#
# See the documentation for the CMake command target_compile_options() for more
# information about how this function works.

function(target_compile_options_with_check target language scope)
  foreach(flag ${ARGN})
    # Sanitize the flag name so it's safe to use as a #define.
    string(REGEX REPLACE "[+]" "x" flag_sanitized ${flag})
    string(MAKE_C_IDENTIFIER ${flag_sanitized} flag_sanitized)

    set(check_var have_${language}${flag_sanitized})

    if("${language}" STREQUAL "C")
      check_c_compiler_flag(${flag} ${check_var})
    elseif("${language}" STREQUAL "CXX")
      check_cxx_compiler_flag(${flag} ${check_var})
    else()
      message(SEND_ERROR "Unrecognized language \"${language}\"")
      return()
    endif()

    if(${check_var})
      target_compile_options(${target} ${scope}
        $<$<STREQUAL:$<COMPILE_LANGUAGE>,${language}>:${flag}>
      )
    endif()
  endforeach()
endfunction()
