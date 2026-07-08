#                                               -*- Autoconf -*-
# Process this file with autoconf to produce a configure script.
AC_PREREQ(2.69)
AC_INIT([usort], [2.2.1], [author@example.com])
AC_CONFIG_MACRO_DIR([m4])
AC_CONFIG_SRCDIR([usort.c])
AC_CONFIG_HEADERS([config.h])
AM_INIT_AUTOMAKE(foreign)

# Configure options
AC_ARG_ENABLE([profiling],
              AS_HELP_STRING([--enable-profiling],
                             [add support for profiling (requires actimer)]),
              [], [enable_profiling=no])
AC_ARG_ENABLE([parallel],
	      AS_HELP_STRING([--disable-parallel],
                             [disable multithreading so loom is not needed]),
              [], [enable_parallel=yes])
AC_ARG_ENABLE([planning],
	      AS_HELP_STRING([--disable-planning],
                             [disable planning so libasp is not needed]),
              [], [enable_planning=yes])
AC_ARG_VAR([PERL], [Perl interpreter])
AC_ARG_VAR([CASES], [Perl script for preprocessing source code])
AC_ARG_VAR([CACHEKB], [Amount of top-level processor cache per core in KB.])

# Check for programs
AC_PROG_CC
AC_PROG_CC_C99
AM_PROG_CC_C_O
AC_PATH_PROG([PERL], [perl])
if ! test "$PERL" ; then
    AC_MSG_ERROR([Perl not found; use PERL=... or update PATH])
fi
if ! test "$CASES" ; then
    CASES='$(srcdir)/cases.pl'
fi

# Special check for Pthreads
ACX_PTHREAD([LIBS="$PTHREAD_LIBS $LIBS"
             CFLAGS="$CFLAGS $PTHREAD_CFLAGS"
             CC="$PTHREAD_CC"],
            [AC_MSG_ERROR([cannot determine how to compile with pthreads])])

# Check for types
AC_CHECK_TYPE(uint32_t, [],
              [AC_MSG_ERROR([unable to compile because uint32_t is not defined])],
              [[#include <stdint.h>]])
AC_CHECK_TYPE(uint64_t, [],
              [AC_MSG_ERROR([unable to compile because uint64_t is not defined])],
              [[#include <stdint.h>]])

# Check pointer size and structure size!
AC_CHECK_SIZEOF([void *])
if test "$ac_cv_sizeof_void_p" -gt 8 ; then
    AC_MSG_ERROR([unable to compile because pointers are more than 8 bytes])
fi
AC_CHECK_SIZEOF([struct item], , [[#include <stdint.h>
struct item { uint32_t item; };]])
if test "$ac_cv_sizeof_struct_item" -ne 4 ; then
    AC_MSG_ERROR([unable to compile because structures are weirdly padded])
fi

# Check for system headers, libraries, and functions
AC_HEADER_STDC
AC_C_CONST
AC_C_RESTRICT
AC_CHECK_HEADERS([inttypes.h unistd.h])
AC_HEADER_STDBOOL
AC_CHECK_FUNC([posix_memalign], ,
    [AC_MSG_ERROR([Couldn't find posix_memalign. Update CFLAGS?])])
AC_CHECK_LIB([m], [fmax], ,
    [AC_MSG_ERROR([Couldn't find the math library (libm). Something is very wrong.])])

# Check for other dependencies
AC_CHECK_HEADERS([bitops.h micro64.h], , [CPPFLAGS="$CPPFLAGS -I$srcdir/include"])
if test "x$enable_profiling" = xyes; then
    AC_CHECK_HEADERS([sys/time.h], ,
        [AC_MSG_ERROR([Couldn't find sys/time.h, needed by actimer.])])
    AC_CHECK_HEADERS([actimer.h], ,
        [AC_MSG_ERROR([Couldn't find actimer.h. Update CPPFLAGS and try again.])],
        [#define ACTIMER_MODULE_NAME conftest
#define ACTIMER_MAIN])
    AC_CHECK_LIB([actimer], [actimer_summarize], ,
        [AC_MSG_ERROR([Couldn't find the actimer library. Update LDFLAGS and try again.])])
fi
if test "x$enable_parallel" = xyes; then
    AC_CHECK_HEADERS([loom.h], ,
        [AC_MSG_ERROR([Couldn't find loom.h. Update CPPFLAGS or --disable-parallel.])])
    AC_CHECK_LIB([loom], [loom_thread_id], ,
        [AC_MSG_ERROR([Couldn't find the loom library. Update LDFLAGS or --disable-parallel.])])
fi

# A special argument we need!
if ! test "$CACHEKB" ; then
    CACHEKB=1024
fi
AC_DEFINE_UNQUOTED(CACHE_KB, $CACHEKB, [Amount of processor cache per core in KB.])

# Produce some things
AS_IF([test "x$acx_pthread_ok" = xyes],
    [AC_DEFINE([HAVE_PTHREAD], [1], [Define if you have POSIX threads libraries and header files])])
AS_IF([test "x$enable_profiling" = xyes],
    [AC_DEFINE([ENABLE_PROFILING], [1], [Define to enable profiling of plans])])
AS_IF([test "x$enable_parallel" = xyes],
    [AC_DEFINE([ENABLE_PARALLEL], [1], [Define to enable multithreading via loom])])
AM_CONDITIONAL([ENABLE_PARALLEL], [test "x$enable_parallel" = xyes])
AC_CONFIG_FILES([Makefile usort.pc doc/Makefile])
AC_OUTPUT

echo "
     $PACKAGE_NAME $PACKAGE_VERSION
     Profiling........: $enable_profiling
     Parallelism......: $enable_parallel
     Prefix...........: $prefix
     C Compiler.......: $CC $CFLAGS $CPPFLAGS
     Linker...........: $LD $LDFLAGS $LIBS
     Cases script.....: $PERL $CASES
     Cache, KiB/core..: $CACHEKB
"
