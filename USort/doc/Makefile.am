abssrcdir = $(shell realpath $(srcdir))
POD2HTMLFLAGS = --podroot=$(abssrcdir) --podpath=$(abssrcdir) \
  --htmlroot=$(docdir) --norecurse --noindex \
  --css="usort.css" --title="USort Manual" 
POD2MANFLAGS = --center="OPENFLAME Documentation" --quotes=none \
  --release="USort $(PACKAGE_VERSION)"

SOURCES = $(wildcard usort_*.pod)

dist_man_MANS = man/man7/usort.7 \
  man/man3/usort_cleanup.3 man/man3/usort_create.3 man/man3/usort_destroy.3 \
  man/man3/usort_error_string.3 man/man3/usort_get_scratch_size.3 \
  man/man3/usort_pack.3 man/man3/usort_sort.3 man/man3/usortx.3
dist_doc_DATA = html/usort.html \
  html/usort_cleanup.html html/usort_create.html html/usort_destroy.html \
  html/usort_error_string.html html/usort_get_scratch_size.html \
  html/usort_pack.html html/usort_sort.html html/usortx.html usort.css

html/%.html: %.pod
	mkdir -p html && chmod u+w html 
	pod2html $(POD2HTMLFLAGS) --infile=$^ --outfile=$@
man/man7/%.7: %.pod
	mkdir -p man/man7 && chmod u+w man
	pod2man -s7 $(POD2MANFLAGS) $^ > $@
man/man3/%.3: %.pod
	mkdir -p man/man3 && chmod u+w man
	pod2man -s3 $(POD2MANFLAGS) --name=$(shell basename $^ .pod) $^ > $@

clean-local:
	rm -rf pod2htm?.tmp html man
