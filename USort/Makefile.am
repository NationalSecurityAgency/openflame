## Process this file with automake to produce Makefile.in

ACLOCAL_AMFLAGS = -I m4
AM_CFLAGS = -Wall -Wno-parentheses -Wno-unused
# -Wunused-variable

## Things that will be built and/or installed:

lib_LTLIBRARIES = libusort.la
include_HEADERS = usort.h
bin_PROGRAMS = utest
if ENABLE_PARALLEL
  bin_PROGRAMS += ubench
endif
check_PROGRAMS = xtester

pkgconfigdir = $(libdir)/pkgconfig
pkgconfig_DATA = usort.pc

SUBDIRS = doc

## Intermediate files produced by cases.pl...

codelet_sources = c_bipart_x.c c_count_x.c c_cull_x.c c_index_x.c c_near_x.c \
  c_pack_x.c c_pare_x.c c_radex_x.c c_rpass_x.c c_sample_x.c \
  c_split_x.c c_trim_x.c c_upass_x.c
codelet_headers = lowlevel_x.h
expanded_sources = memperm_x.c counts_x.c
legacy_sources = usort_x.c


EXTRA_DIST = $(codelet_sources:%_x.c=%.c) $(codelet_headers:%_x.h=%.h) \
  $(expanded_sources:%_x.c=%.c) $(expanded_headers:%_x.h=%.h) \
  $(legacy_sources:%_x.c=%.c) cases.pl
CLEANFILES = $(expanded_sources) $(expanded_headers) \
  $(codelet_sources) $(codelet_headers) $(legacy_sources) USORT.c

PERL = @PERL@
CASES = @CASES@
%_x.c: %.c $(expanded_headers) $(codelet_headers)
	$(PERL) $(CASES) -p $< > $@
%_x.h: %.h
	$(PERL) $(CASES) < $< > $@

## The pieces of usort:

regular_headers = legacy.h noloom.h noloomify.h memperm.h partition.h private.h usort.h
regular_sources = api.c cpu.c execute.c mask.c partition.c plan.c p_deal.c sorter.c task.c \
  t_almost.c t_cent.c t_legacy.c t_nosort.c \
  t_part.c t_precount.c t_presort.c t_radix.c t_split.c t_uniform.c

libusort_la_SOURCES = $(regular_headers)
nodist_libusort_la_SOURCES = $(codelet_headers) $(codelet_sources) $(legacy_sources) USORT.c
libusort_la_CPPFLAGS = -DPRIVATE=static $(AM_CPPFLAGS)
libusort_la_LDFLAGS = -version-info 2:0:0

USORT.c: Makefile $(regular_sources) $(expanded_sources)
	cat $(regular_sources:%.c=$(srcdir)/%.c) $(expanded_sources) > USORT.c

## Building the testers:

xtester_SOURCES = xtester.c
xtester_LDADD = libusort.la
utest_SOURCES = utest.c testing.c $(regular_headers) $(regular_sources)
nodist_utest_SOURCES = $(codelet_headers) $(codelet_sources) \
  $(expanded_headers) $(expanded_sources)
ubench_SOURCES = ubench.c testing.c
ubench_LDADD = libusort.la

## Checking the build:

TESTS = regression xtester

## Other bits

EXTRA_DIST += regression INSTALL README include/bitops.h include/micro64.h
