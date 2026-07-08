#!/usr/bin/env bash

# Check for DEBUG messages in CMake files
grep DEBUG $(find .  -name 'CMakeLists.txt'                 \
                  -o -name '*.cmake'                        \
                  -o -name '*.cmake.in') |                  \
    grep -Fv 'message(DEBUG'
if [[ $? -ne 1 ]] ; then
    echo "$(basename $0): Error: DEBUG messages found"
    exit 1
fi

# If everything was successful...
exit 0
