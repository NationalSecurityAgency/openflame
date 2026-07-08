# Copyright (c) 2024, Institute for Defense Analyses.
# 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
# 
# This material may be reproduced by or for the US Government
# pursuant to all applicable FAR and DFARS clauses.

POD2HTMLFLAGS = --podroot=. --podpath=. --htmlroot=. --norecurse \
                --css="loom.css" --noindex --title="Loom Manual" 
POD2MANFLAGS = -c"HPC Documentation" -qnone

SOURCES = $(wildcard loom_*.pod) loomify.pod

all: loom.html $(patsubst %.pod,%.html,$(SOURCES)) \
     loom.7 $(patsubst %.pod,%.3,$(SOURCES))

html: loom.html $(patsubst %.pod,%.html,$(SOURCES))

%.html: %.pod
	pod2html $(POD2HTMLFLAGS) --infile=$^ --outfile=$@
%.7: %.pod
	pod2man -s7 $(POD2MANFLAGS) $^ > $@
%.3: %.pod
	pod2man -s3 $(POD2MANFLAGS) $^ > $@

loom.pdf: loom.tex
	pdflatex loom.tex
	pdflatex loom.tex

loom.tex: loom.pod $(SOURCES) loom-pre.tex loom-post.tex
	pod2latex -modify -full --prefile=loom-pre.tex --postfile=loom-post.tex \
                  -sections '!(COPYRIGHT|SEE ALSO)' -out loom.tex loom.pod $(SOURCES)

loom_doc.tgz: loom.pod $(SOURCES) loom.css loom-pre.tex loom-post.tex makefile
	tar -czf $@ $^

install: all
	cp *.3 man/man3/
	cp *.7 man/man7/

.PHONY: clean
clean:
	rm -f *.html pod2htm?.tmp *.3 *.7 loom_doc.tgz
	rm -f loom.aux loom.idx loom.log loom.pdf loom.tex loom.toc
