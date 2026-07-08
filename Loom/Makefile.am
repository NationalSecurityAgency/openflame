# Copyright (c) 2024, Institute for Defense Analyses.
# 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
# 
# This material may be reproduced by or for the US Government
# pursuant to all applicable FAR and DFARS clauses.

## Process this file with automake to produce Makefile.in

ACLOCAL_AMFLAGS = -I m4
htmldir = $(docdir)/html
# pdfdir = $(docdir)/pdf

SUBDIRS = . check

## Things that will be built and/or installed:

include_HEADERS = loom.h loomify.h
lib_LTLIBRARIES = libloom.la
dist_man_MANS = doc/loom.7 doc/loom_affinity.3 \
    doc/loom_begin_serial.3 doc/loom_create.3 doc/loom_create_spmd.3  \
    doc/loom_default_threads.3 doc/loom_enqueue.3 doc/loom_execute.3 \
    doc/loom_get_result.3 doc/loomify.3 doc/loom_pattern.3 \
    doc/loom_post_result.3 doc/loom_split.3
dist_html_DATA = doc/loom.css doc/loom.html doc/loom_affinity.html \
    doc/loom_begin_serial.html doc/loom_create.html doc/loom_create_spmd.html  \
    doc/loom_default_threads.html doc/loom_enqueue.html doc/loom_execute.html \
    doc/loom_get_result.html doc/loomify.html doc/loom_pattern.html \
    doc/loom_post_result.html doc/loom_split.html
dist_doc_DATA = doc/loom_V1.pdf

## Source files:  (no amalgamation yet)

libloom_la_SOURCES = busy-wait.h configure.h hardware.h loom.h parallel.h private.h \
  barrier.c common.c create.c execute.c loom.c parallel.c serial.c tangled.c \
  queue/deque.h queue/fifo.h queue/mpdq.h hw/internal.h \
  queue/deque.c queue/fifo.c queue/mpdq.c hw/linux.c hw/parse.c
libloom_la_CPPFLAGS = -DL1D_LINESIZE=64
libloom_la_LDFLAGS = -version-info 7:0:0

## Distribution:

EXTRA_DIST = README.md
