## Copyright (c) 2024, Institute for Defense Analyses.
## 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
## 
## This material may be reproduced by or for the US Government
## pursuant to all applicable FAR and DFARS clauses.

## Process this file with automake to produce Makefile.in

dist_bin_SCRIPTS = cases.pl
dist_check_SCRIPTS = tester

SUBDIRS = doc

cases.1: cases.pl
	pod2man --release="`date +'%d %B %Y'`" --section=1 $^ > $@

cases.html: cases.pl
	pod2html --noindex $^ > $@

TESTS = tester

CLEANFILES = cases.1 cases.html pod2htmd.tmp pod2htmi.tmp

EXTRA_DIST = README.md INSTALL simplify.awk test.def test.h test.in test.out test.sub
