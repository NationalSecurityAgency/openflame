abssrcdir = $(shell realpath $(srcdir))
POD2HTMLFLAGS = --podroot=$(abssrcdir) --podpath=$(abssrcdir) \
  --htmlroot=$(docdir) --norecurse --noindex \
  --css="cases.css" --title="Cases Manual" 
POD2MANFLAGS = --center="OPENFLAME Documentation" --quotes=none \
  --release="Cases $(PACKAGE_VERSION)"

SOURCES = cases.pod

dist_man_MANS = man/man1/cases.1
dist_doc_DATA = html/cases.html cases.css

html/%.html: %.pod
	mkdir -p html && chmod u+w html 
	pod2html $(POD2HTMLFLAGS) --infile=$^ --outfile=$@
man/man1/%.1: %.pod
	mkdir -p man/man1 && chmod u+w man
	pod2man -s1 $(POD2MANFLAGS) $^ > $@

clean-local:
	rm -rf pod2htm?.tmp html man
