AM_CFLAGS           = -I$(top_srcdir)
LDADD               = $(top_builddir)/libloom.la
AM_LDFLAGS          = -static

check_PROGRAMS      = init-0 init-1 spmd-0 spmd-1 exists-0 \
                      default-threads-0 default-threads-1 \
                      accessors-0 enqueue-parallel-0 enqueue-serial-0 \
                      auto-drain-0 auto-free-0 post-0 post-1 \
                      get-result-0 pi global \
                      tree-0 tree-1 prefix-reduce-0 luid-0 reduce-0 \
                      reduce-1 sibling-0 sibling-1 \
                      corp-0 corp-1 drain-0 free-0 poll-0 version \
                      relay pge broadcast-0 cache-0 cache-1 cache-2 \
		      bind-0 poll-1

check_SCRIPTS       = check-init-0 check-init-1 check-spmd-0 check-spmd-1 check-exists-0 \
                      check-default-threads-0 check-default-threads-1 \
                      check-accessors-0 check-enqueue-parallel-0 check-enqueue-serial-0 \
                      check-auto-drain-0 check-auto-free-0 check-post-0 check-post-1 \
                      check-get-result-0 check-pi check-global \
                      check-tree-0 check-tree-1 check-prefix-reduce-0 check-luid-0 \
                      check-reduce-0 check-reduce-1 check-sibling-0 check-sibling-1 \
                      check-corp-0 check-corp-1 check-drain-0 check-free-0 check-poll-0 check-version \
                      check-relay check-pge check-broadcast-0 check-cache-0 check-cache-1 check-cache-2 \
		      check-bind-0 check-poll-1

if HAVE_GETAFFINITY
check_PROGRAMS     += bind-1 
check_SCRIPTS      += check-bind-1
endif

AM_CFLAGS          += -D'N(X)=X'

EXTRA_DIST          = simple_timer.h

dist_check_SCRIPTS  = $(srcdir)/generate.py
TESTS               = $(check_SCRIPTS)
CLEANFILES          = $(check_SCRIPTS) $(pkgconfig_DATA)

check-%: $(srcdir)/generate.py
	$(srcdir)/generate.py $(srcdir)/$@ $(VALGRIND)
