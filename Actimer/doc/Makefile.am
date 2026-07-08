abssrcdir = $(shell realpath $(srcdir))
POD2HTMLFLAGS = --podroot=$(abssrcdir) --podpath=$(abssrcdir) \
  --htmlroot=$(docdir) --norecurse --noindex \
  --css="actimer.css" --title="Actimer Manual" 
POD2MANFLAGS = --center="OPENFLAME Documentation" --quotes=none \
  --release="Actimer $(PACKAGE_VERSION)"

SOURCES = actimer.pod

dist_man_MANS = man/man7/actimer.7
dist_doc_DATA = html/actimer.html actimer.css

html/%.html: %.pod
	mkdir -p html && chmod u+w html 
	pod2html $(POD2HTMLFLAGS) --infile=$^ --outfile=$@
man/man7/%.7: %.pod
	mkdir -p man/man7 && chmod u+w man
	pod2man -s7 $(POD2MANFLAGS) $^ > $@

clean-local:
	rm -rf pod2htm?.tmp html man
