# Copyright (c) 2024, Institute for Defense Analyses.
# 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
# 
# This material may be reproduced by or for the US Government
# pursuant to all applicable FAR and DFARS clauses.

# Process this file with autoconf to produce a configure script.

AC_PREREQ(2.63)
AC_INIT([loom], [3.0.0], [author@example.com])
LT_PREREQ([2.2])
AC_CONFIG_MACRO_DIR([m4])
AC_CONFIG_SRCDIR([loom.c])
AC_CONFIG_HEADERS([config.h])
AM_INIT_AUTOMAKE([-Wall foreign color-tests])

# Configuration options.
AC_ARG_WITH([jemalloc],
        [AS_HELP_STRING([--with-jemalloc], [use jemalloc for fast allocation])],
        [], [with_jemalloc=no])
AC_ARG_ENABLE([valgrind],
        [AS_HELP_STRING([--enable-valgrind],
        [enable valgrind tests during 'make check' (default is no)])],
        [use_valgrind="$enableval"], [use_valgrind=no])
AS_IF([test "x$use_valgrind" == xyes], 
        [VALGRIND="valgrind"], 
        [VALGRIND=""])
AC_SUBST([VALGRIND])

# Checks for programs.
AC_PROG_CC
AC_PROG_INSTALL
AM_PROG_CC_C_O 
AC_PROG_CC_C99
AM_PROG_AR
LT_INIT

# Checks for headers and types.
AC_CHECK_HEADER([stdint.h], , 
    [AC_MSG_ERROR([Couldn't find stdint.h. Something is very wrong.])])
AC_CHECK_HEADER([stdatomic.h], ,
    [AC_MSG_ERROR([Couldn't find stdatomic.h. Update CC or CFLAGS and try again.])])
AC_CHECK_TYPES([_Atomic uint64_t], ,
    [AC_MSG_ERROR([_Atomic uint64_t doesn't work. Update CC or CFLAGS and try again.])],
    [[#include <stdatomic.h>
#include <stdint.h>]])

# Checks for libraries.
ACX_PTHREAD([LIBS="$PTHREAD_LIBS $LIBS"
             CFLAGS="$CFLAGS $PTHREAD_CFLAGS"
             CC="$PTHREAD_CC"], 
            [AC_MSG_ERROR([Cannot determine how to compile with pthreads])])
if test "x$with_jemalloc" = xyes; then
    AC_CHECK_HEADER([jemalloc/jemalloc.h], ,
        [AC_MSG_ERROR([Couldn't find jemalloc.h. Update CPPFLAGS and try again.])])
    AC_CHECK_LIB([m], [log], ,
        [AC_MSG_ERROR([Couldn't find libm. Something is very wrong.])])
    AC_CHECK_LIB([dl], [dlsym], ,
        [AC_MSG_ERROR([Couldn't find libdl. Something is very wrong.])])
    AC_CHECK_LIB([jemalloc], [je_malloc], ,
        [AC_MSG_ERROR([Couldn't find libjemalloc. Update LDFLAGS or omit --with-jemalloc.])])
fi

# Checks for functions.
AC_CHECK_FUNCS([sched_getcpu])
# pthread_getaffinity_np used in a check -- need to disable on old systems
AC_CHECK_LIB([pthread], [pthread_getaffinity_np], [have_getaffinity="yes"])
AM_CONDITIONAL([HAVE_GETAFFINITY], [test "x$have_getaffinity" = xyes])

AC_CONFIG_FILES([Makefile check/Makefile])
AC_OUTPUT

echo "
     $PACKAGE_NAME $PACKAGE_VERSION
     Prefix...........: $prefix
     Use jemalloc.....: $with_jemalloc
     Valgrind check...: $use_valgrind 
     C Compiler.......: $CC $CFLAGS $CPPFLAGS
     Linker...........: $CC $LDFLAGS $LIBS
"
