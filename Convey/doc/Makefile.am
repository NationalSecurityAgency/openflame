abssrcdir = $(shell realpath $(srcdir))
POD2HTMLFLAGS = --podroot=$(abssrcdir) --podpath=$(abssrcdir) \
  --htmlroot=$(docdir) --norecurse --noindex \
  --css="convey.css" --title="Conveyor Manual" 
POD2MANFLAGS = --center="OPENFLAME Documentation" --quotes=none \
  --release="Convey $(PACKAGE_VERSION)"

SOURCES = $(wildcard convey_*.pod) $(wildcard biconvey_*.pod)

dist_man_MANS = man/man7/conveyors.7 man/man7/biconveyors.7 \
  man/man3/biconvey_advance.3 man/man3/biconvey_begin.3 \
  man/man3/biconvey_borrow.3 man/man3/biconvey_free.3 \
  man/man3/biconvey_new.3 man/man3/biconvey_pull.3 \
  man/man3/biconvey_push.3 man/man3/biconvey_reset.3 \
  man/man3/convey_advance.3 man/man3/convey_begin.3 \
  man/man3/convey_error_string.3 man/man3/convey_features.3 \
  man/man3/convey_free.3 man/man3/convey_new_elastic.3 \
  man/man3/convey_new.3 man/man3/convey_parameter.3 \
  man/man3/convey_pull.3 man/man3/convey_push.3 \
  man/man3/convey_reset.3 man/man3/convey_set_codec.3 \
  man/man3/convey_statistic.3 man/man3/convey_unpull.3
dist_doc_DATA = html/conveyors.html html/biconveyors.html \
  html/biconvey_advance.html html/biconvey_begin.html \
  html/biconvey_borrow.html html/biconvey_free.html \
  html/biconvey_new.html html/biconvey_pull.html \
  html/biconvey_push.html html/biconvey_reset.html \
  html/convey_advance.html html/convey_begin.html \
  html/convey_error_string.html html/convey_features.html \
  html/convey_free.html html/convey_new_elastic.html \
  html/convey_new.html html/convey_parameter.html \
  html/convey_pull.html html/convey_push.html \
  html/convey_reset.html html/convey_set_codec.html \
  html/convey_statistic.html html/convey_unpull.html \
  convey.css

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
