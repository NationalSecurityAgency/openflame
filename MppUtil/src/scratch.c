#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG 5    // debug verbosity, 0=max
// routines which provide for symmetric scratch space
// this is space in the library which is intended to
// be reused across various calls
// NONE of this is thread-safe, as it's only intended
// to be used by collective routines, which cannot be multithreaded

// for now we just use static space in the library
// but the API allows for use of shmalloc in the future

#define STATIC_NBYTES (1L<<18)
#define ALIGN         64

#define PRO_UNLOCKED  0x53ce86bb478dab7auL
#define EPI_UNLOCKED  0x815505ecdefc859auL
#define PRO_LOCKED    0xe98196f64791f69fuL
#define EPI_LOCKED    0x67827cdbabfa13a1uL


static struct {
  ssize_t     nbytes;       // 0 iff not initialized (or destroyed)
  bool        is_static;    // static vs. symm. heap allocation
  bool        is_avail;
  const char *filename;
  int         line_no;
  void       *raw_buf;     // includes prolog(/epilog)
  void       *buf;         // aligned space after prolog
} scratch = { 0, true, false, "_none_", 0, NULL, NULL };

enum canary_e {
  canary_init, canary_lock, canary_unlock, canary_destroy
};

static void
canary_ctl (enum canary_e op)
{
  ulong *prolog = NULL;
  ulong *epilog = NULL;

  if (NULL == scratch.buf || scratch.nbytes <= 0) {
    mprint(MY_PROC, 0, "ERROR: cannot set canaries, bad buf - %p, %ld\n",
            scratch.buf,  scratch.nbytes);
    mpp_exit(1);
  }

  prolog  = (ulong *)scratch.buf;
  prolog -= 1;  // one ulong before

  epilog  = (ulong *)scratch.buf;
  epilog += scratch.nbytes / sizeof(ulong);  // next ulong

  int nerr = 0;

  switch (op) {
  case canary_init:
    if (0 != *prolog) {
      mprint(MY_PROC, 0, "ERROR: prolog non-zero (%016lx)\n", *prolog);
      nerr++;
    }
    if (0 != *epilog) {
      mprint(MY_PROC, 0, "ERROR: epilog non-zero (%016lx)\n", *epilog);
      nerr++;
    }
    if (0 == nerr) {
      *prolog = PRO_UNLOCKED;
      *epilog = EPI_UNLOCKED;
    }
    break;

  case canary_lock:
    if (PRO_UNLOCKED != *prolog) {
      mprint(MY_PROC, 0, "ERROR: prolog not unlocked (%016lx)\n", *prolog);
      nerr++;
    }
    if (EPI_UNLOCKED != *epilog) {
      mprint(MY_PROC, 0, "ERROR: epilog not unlocked (%016lx)\n", *epilog);
      nerr++;
    }
    if (0 == nerr) {
      *prolog = PRO_LOCKED;
      *epilog = EPI_LOCKED;
    }
    break;

  case canary_unlock:
    if (PRO_LOCKED != *prolog) {
      mprint(MY_PROC, 0, "ERROR: prolog not locked (%016lx)\n", *prolog);
      nerr++;
    }
    if (EPI_LOCKED != *epilog) {
      mprint(MY_PROC, 0, "ERROR: epilog not locked (%016lx)\n", *epilog);
      nerr++;
    }
    if (0 == nerr) {
      *prolog = PRO_UNLOCKED;
      *epilog = EPI_UNLOCKED;
    }
    break;

  case canary_destroy:
    if (PRO_UNLOCKED != *prolog) {
      mprint(MY_PROC, 0, "ERROR: prolog not unlocked (%016lx)\n", *prolog);
      nerr++;
    }
    if (EPI_UNLOCKED != *epilog) {
      mprint(MY_PROC, 0, "ERROR: epilog not unlocked (%016lx)\n", *epilog);
      nerr++;
    }
    if (0 == nerr) {
      *prolog = 0;
      *epilog = 0;
    }
    break;

  default:
    mprint(MY_PROC, 0, "ERROR: bad op %d\n", op);
    nerr++;
  }

  if (nerr > 0) {
    sleep(1);
    mpp_exit(1);
  }

  return;  // ok
}

ssize_t
mpp_scratch_init (ssize_t min_nbytes)
{
  // alignment even with prolog/epilog insured by +2*ALIGN 
  static long double static_work[(STATIC_NBYTES+2*ALIGN)/sizeof(long double)]
#ifdef __GNUC__
    // we want to be sure we can handle any type w/alignment restrictions
    __attribute__((aligned(ALIGN)))
#endif
    ;

  // we want to be able to handle even the largest items, i.e. long doubles
  mpp_assert(ALIGN >= sizeof(long double));

  if (0 != scratch.nbytes) {
    mprint(MY_PROC, 0, "ERROR: scratch already initialized?!\n");
    mpp_exit(1);
  }

  scratch.raw_buf = NULL;
  scratch.buf     = NULL;

  if (min_nbytes > STATIC_NBYTES) {
    // try mpp_alloc
    ssize_t alloc_amount;

    scratch.nbytes = ALIGN * ((min_nbytes + ALIGN-1) / ALIGN);  // the advertized amount of scratch
    alloc_amount   = scratch.nbytes + 2*ALIGN;  // extra for canaries, just as in static case

    mprint(0, 1, "INFO: attemping mpp_alloc of %zd total bytes for scratch\n", alloc_amount);
    // Note: better not call anything in mpp_alloc that needs scratch space--
    //       e.g. mprint_all, reductions, etc.
    scratch.raw_buf = mpp_alloc(alloc_amount);
    if (NULL == scratch.raw_buf) {
      mprint(0, 0, "WARNING: mpp_alloc of %zd bytes for scratch failed\n", alloc_amount);
      mprint(0, 0, "WARNING: will use small static buffer instead\n");
      scratch.nbytes = 0;
    }
    else {
      scratch.is_static = false;  // success: we used space on symm. heap
      memset(scratch.raw_buf, 0, alloc_amount);  // zero entire thing
    }
  }

  if (NULL == scratch.raw_buf) {
    // use static if small, or if mpp_alloc failed
    scratch.nbytes     = STATIC_NBYTES;
    scratch.is_static  = true;
    scratch.raw_buf    = &static_work[0];
    memset(static_work, 0, sizeof(static_work));  // zero entire thing
  }

  // set start of scratch space for apps, avoiding canaries
  {
    uint8_t *ptr = (uint8_t *)scratch.raw_buf;
    scratch.buf = &ptr[ALIGN];
  }

  scratch.is_avail = true;
  scratch.filename = "_init_";
  scratch.line_no  = 0;

  // begin memchecking
  canary_ctl(canary_init);
  // end memchecking

  return scratch.nbytes;
}

// return size of scratch in bytes (makes no claim about whether or not it is already in-use)

size_t
mpp_scratch_nbytes_fcn (const char *filename, int line_no)
{
  char *basename = 1 + rindex(filename, '/');  // ok since called by macro with __FILE__
  
  if (0 == scratch.nbytes) {
    mprint(MY_PROC, 0, "ERROR: scratch not initialized (called by %s @ line %d)\n",
            basename, line_no);
    mpp_exit(1);
  }
  else {
    return scratch.nbytes;
  }
}

// return max elements we can reduce in a single call (SHMEM only)
// using the entire scratch space

ssize_t
mpp_scratch_nreduce (ssize_t elt_size)
{
  ssize_t ret, nbytes;

  if (elt_size <= 0) {
    ret = -1;
  }
  else {
    nbytes = mpp_scratch_nbytes();

    mprint(MY_PROC, DEBUG, "nbytes %ld\n", nbytes);

    // we subtract 8 below (rather than 1) due to paranoia
    ret = MAX(2*nbytes/elt_size - 8, 0);

    if (ret <= 0)
      mprint(MY_PROC, 0, "WARNING: no space for reduction (nbytes %ld)!!!\n", nbytes);
  }

  return ret;
}

// return a pointer to the scratch and mark it as in-use

void *
mpp_scratch_lock_fcn (const char *filename, int line_no)
{
  char *basename = 1 + rindex(filename, '/');  // ok since called by macro with __FILE__
  
  if      (0 == scratch.nbytes) {
    mprint(MY_PROC, 0, "ERROR: scratch not initialized (called by %s @ line %d)\n",
            basename, line_no);
    mpp_exit(1);
  }
  else if (! scratch.is_avail) {
    mprint(MY_PROC, 0, "ERROR: scratch request by %s @ line %d\n"
            "  is already in-use by %s @ line %d\n",
            basename, line_no, scratch.filename, scratch.line_no);
    mpp_exit(1);
  }

  mpp_barrier(1);  // barrier means that scratch will not be inadvertently shared...

  // begin memchecking
  canary_ctl(canary_lock);
  // end memchecking
  
  scratch.is_avail = false;
  scratch.filename = basename;
  scratch.line_no  = line_no;

  return scratch.buf;
}

// mark scratch as available

void
mpp_scratch_unlock_fcn(const char *filename, int line_no)
{
  char *basename = 1 + rindex(filename, '/');  // ok since called by macro with __FILE__

  if (0 == scratch.nbytes) {
    mprint(MY_PROC, 0, "ERROR: scratch not initialized (called by %s @ line %d)\n",
            basename, line_no);
    mpp_exit(1);
  }

  mpp_barrier(1);  // barrier means that scratch will not be inadvertently shared...

  // begin memchecking
  canary_ctl(canary_unlock);
  // end memchecking

  if (scratch.is_avail) {
    mprint(MY_PROC, 0, "WARNING: double-unlock of scratch by %s @ line %d\n",
            basename, line_no);
  }
  else {
    scratch.is_avail = true;
    scratch.filename = "_none_";
    scratch.line_no  = 0;
  }
}

int
mpp_scratch_destroy(void)
{
  // begin memchecking
  canary_ctl(canary_destroy);
  // end memchecking

  if (!scratch.is_static) {
    mpp_free(scratch.raw_buf);
  }

  scratch.nbytes    = 0;
  scratch.is_static = true;
  scratch.is_avail  = false;
  scratch.filename  = "_none_";
  scratch.line_no   = 0;
  scratch.raw_buf   = NULL;
  scratch.buf       = NULL;

  // nothing else to do (future proofing if we move to shmalloc)
  return 0;
}
