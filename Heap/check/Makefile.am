AM_CFLAGS           = -I$(top_srcdir)

check_PROGRAMS      = abs-heap-index abs-heap    \
                      min-heap-index min-heap    \
                      max-heap-index max-heap    \
                      multi-heap                 \
		      min-flat max-flat abs-flat

check_SCRIPTS       = $(patsubst %,check-%,$(check_PROGRAMS))
dist_check_SCRIPTS  = $(srcdir)/make-check
TESTS               = $(check_SCRIPTS)

CLEANFILES          = $(check_SCRIPTS) 
CLEANFILES         += $(patsubst %,__%.*,$(check_PROGRAMS)) 

check-%: $(srcdir)/%.c $(srcdir)/make-check
	$(srcdir)/make-check $(srcdir)/$@ $(VALGRIND)
