#                                               -*- Autoconf -*-
# Process this file with autoconf to produce a configure script.

AC_PREREQ(2.69)
AC_INIT([actimer], [1.4.4], [author@example.com])
AC_CONFIG_SRCDIR([actimer.h])
AC_CONFIG_MACRO_DIR([m4])                      
AM_INIT_AUTOMAKE(foreign)

# Allow valgrind tests to be disabled
AC_ARG_ENABLE([valgrind],
              [AS_HELP_STRING([--disable-valgrind], [skip valgrind tests in make check])],
              [], [enable_valgrind="yes"])

# Check for programs
AC_PROG_CC
AC_PROG_CC_C99
AM_PROG_CC_C_O
AC_PROG_RANLIB
AS_IF([test "x$enable_valgrind" = xyes],
      [AC_CHECK_PROG([have_valgrind], [valgrind], [yes], [no])],
      [have_valgrind="no"])

AC_CHECK_HEADERS([bitops.h micro64.h], ,
    [AC_MSG_ERROR([Couldn't find bitops.h and/or micro64.h. Update CPPFLAGS and try again.])])

# Check for libraries
ACX_PTHREAD([LIBS="$PTHREAD_LIBS $LIBS"
             CFLAGS="$CFLAGS $PTHREAD_CFLAGS"
             CC="$PTHREAD_CC"
             AC_DEFINE(HAVE_PTHREAD,1,[Define if you have POSIX threads libraries and header files.]
)],
            [AC_MSG_ERROR([cannot determine how to compile with pthreads])])
AC_SEARCH_LIBS([clock_gettime], [rt], ,
    [AC_MSG_ERROR([Couldn't find clock_gettime. Something is wrong.])])

AM_CONDITIONAL([HAVE_VALGRIND], [test "x$have_valgrind" = xyes])
AC_CONFIG_FILES([Makefile actimer.pc doc/Makefile])
AC_OUTPUT

echo "
     $PACKAGE_NAME $PACKAGE_VERSION
     Prefix...........: $prefix
     C Compiler.......: $CC $CFLAGS $CPPFLAGS
     Linker...........: $LD $LDFLAGS $LIBS
     Valgrind.........: $have_valgrind
"
