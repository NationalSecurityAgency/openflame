 # This file is processed by a cmake command which extracts all lines which
 # begin with a "#" (i.e., cmake comments) and writes them back with that
 # character stripped off. All other lines are removed. The output file is
 # intended to contain valid doxygen markdown. Any comments that should not be
 # included in the final mark down (such as this one) should begin with a
 # leading space.

# set_default_build_type {#set_default_build_type}
# ================================
#
# Default to the given build type if one is not already explicitly requested.
#
#
# Prototype
# ===================
#
#     set_default_build_type(<build type>)
#
# Valid build types are:
# - Debug
# - MinSizeRel
# - None
# - Release
# - RelWithDebInfo
#
# Examples
# ==================
#
# Set the default build type to exclude optimization and enable debugging
# symbols.
#
#     set_default_build_type(Debug)
#
cmake_minimum_required(VERSION 3.26.3)

macro(set_default_build_type type)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE ${type} CACHE STRING
            "Choose the type of build, options are: None Debug Release RelWithDebInfo MinSizeRel."
            FORCE)
    endif()
endmacro()
