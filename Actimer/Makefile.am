## Process this file with automake to produce Makefile.in

ACLOCAL_AMFLAGS = -I m4
AM_CFLAGS = -Wall -Wno-unused

## Things that will be built and/or installed:

lib_LIBRARIES = libactimer.a
include_HEADERS = actimer.h

pkgconfigdir   = $(libdir)/pkgconfig
pkgconfig_DATA = actimer.pc

check_PROGRAMS = tester standalone threadless
dist_check_SCRIPTS = grinder

SUBDIRS = doc

## How to build the library:

libactimer_a_SOURCES = actimer.c

actimer.o: CPPFLAGS += -DACTIMER_MODULE_NAME=libactimer -DACTIMER_MAIN -DACTIMER_LIBRARY
actimer.c: Makefile actimer.h
	cp $(srcdir)/actimer.h $@

CLEANFILES = actimer.c

## Testing

tester_SOURCES = tester.c minion.c tester.h actimer.h
tester_LDADD = libactimer.a
standalone_SOURCES = tester.c minion.c tester.h actimer.h
standalone_CPPFLAGS = -DACTIMER_MAIN
threadless_SOURCES = tester.c minion.c tester.h actimer.h
threadless_CPPFLAGS = -DACTIMER_MAIN -DACTIMER_PTHREADS=0

TESTS = tester standalone threadless
if HAVE_VALGRIND
  TESTS += grinder
endif

## Other bits

EXTRA_DIST = README
