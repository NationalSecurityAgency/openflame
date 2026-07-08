cmake_minimum_required(VERSION 3.26.3 FATAL_ERROR)

include(CheckIncludeFile)
include(CheckTypeSize)
include(CheckSymbolExists)


function(ensure_headers_exist)
  foreach(header IN LISTS ARGN)
    string(MAKE_C_IDENTIFIER "HAVE_${header}" flag)
    string(TOUPPER "${flag}" flag)
    check_include_file(${header} ${flag})
    if(NOT ${flag})
      message(FATAL_ERROR "Missing required header ${header}.")
    endif()
  endforeach()
endfunction()


function(ensure_types_exist)
  foreach(type IN LISTS ARGN)
    string(MAKE_C_IDENTIFIER "HAVE_${type}" flag)
    string(TOUPPER "${flag}" flag)
    check_type_size(${type} ${flag})
    if(NOT ${flag})
      message(FATAL_ERROR "Missing required type ${type}.")
    endif()
  endforeach()
endfunction()


function(ensure_symbols_exist)
  cmake_parse_arguments(ensure_symbols "" "" "FILES;SYMBOLS" ${ARGN})

  if(NOT ensure_symbols_SYMBOLS)
    message(SEND_ERROR "ensure_symbols_exist() requires at least one symbol.")
    return()
  endif()

  foreach(symbol IN LISTS ensure_symbols_SYMBOLS)
    string(MAKE_C_IDENTIFIER "HAVE_${symbol}" flag)
    string(TOUPPER "${flag}" flag)
    check_symbol_exists(${symbol} "${ensure_symbols_FILES}" ${flag})
    if(NOT ${flag})
      message(FATAL_ERROR "Missing required symbol ${symbol}.")
    endif()
  endforeach()
endfunction()
