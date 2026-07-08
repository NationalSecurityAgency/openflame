#ifndef MPP_UTILV4_PRIVATE_H
#define MPP_UTILV4_PRIVATE_H

// for posix_memalign( )
#if _XOPEN_SOURCE < 600
#undef  _XOPEN_SOURCE
#define _XOPEN_SOURCE 600
#endif

#define NEEDS_POSIX 200112L  // clock_gettime, isnan
#if _POSIX_C_SOURCE < NEEDS_POSIX
#undef  _POSIX_C_SOURCE
#define _POSIX_C_SOURCE NEEDS_POSIX
#endif
#undef NEEDS_POSIX

#include "mpp_utilV4.h"
#include "mpp_utilV4_profile.h"
#include "config.h"

// items only needed to compile the library:

#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <libgen.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/types.h>  // gives ssize_t
#include <time.h>

#include <bitops.h>
#include <dynamic_strings/string.h>
#include <xorspp.h>

#if HAVE_SHMEMX_H
#include <shmemx.h>  // we need this for some Shmem extensions / experimental features
#endif

#if HAVE_MMAP || HAVE_MADVISE
#include <sys/mman.h>
#endif

// SHMEM_VERSION and SHMEM_SPEC are not provided by the OpenSHMEM
// Specification.  If either is already defined, we undefine it for
// later redefinition.
#if defined(SHMEM_VERSION)
#undef SHMEM_VERSION
#endif
#if defined(SHMEM_SPEC)
#undef SHMEM_SPEC
#endif

// Macro "helper" for consistency in expanding the OpenSHMEM versions
#define SHMEM_SPEC(MAJOR, MINOR) ((MAJOR) * 1000 + (MINOR))

// Build an integer expression for SHMEM_VERSION checks.
// If we're not building with SHMEM, we'll set SHMEM_VERSION so that
// version checks always fail.
#if MPP_USE_SHMEM
#  if defined(SHMEM_MAJOR_VERSION) && defined(SHMEM_MINOR_VERSION)
#    define SHMEM_VERSION SHMEM_SPEC(SHMEM_MAJOR_VERSION, SHMEM_MINOR_VERSION)
#  else
#    define SHMEM_VERSION SHMEM_SPEC(1,0)
#  endif
#else
#  define SHMEM_VERSION SHMEM_SPEC(0,0)
#endif

// we have to loop on some MPI collectives, since they take an 'int'

#define MPI_INT_CHUNK  ((long) MIN(INT_MAX, (1L<<30) + (1L<<29)))


#define MPP_UTIL_STRING  "mpp_util> "
#define MPP_PARSED       "*mpp*util*will*delete*this*arg*"

// we decided we always want robust MIN,MAX
#undef MIN
#undef MAX

// MAX, MIN without multiple evaluations of arguments:
#if defined(__GNUC__) || defined(__clang__)
#  define MIN(a,b)                              \
  ({ typeof (a) _a = (a); typeof (b) _b = (b);  \
    (_a < _b) ? _a : _b; })
#  define MAX(a,b)                              \
  ({ typeof (a) _a = (a); typeof (b) _b = (b);  \
    (_a > _b) ? _a : _b; })
#endif

#if 0  // enable if you can only have traditional macros:
#ifndef MIN  // traditional C MIN
#  define MIN(A,B)  (((A)<(B))?(A):(B))
#endif
#ifndef MAX  // traditional C MAX
#  define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#endif

#ifndef MPP_MAX_COMM_INTERNAL
#define MPP_MAX_COMM_INTERNAL 32  // max internal space for communicators
#endif

#ifndef MPP_MAX_COMM_STACK
#define MPP_MAX_COMM_STACK 64    // max height of global communicator stack
#endif

#define MPRINT_MALLOC_THRESH  1024  // up to 1KB on stack, then switch to malloc/free

#define MPP_DEBUG_BARRIERS    0x3  // setting 0x2 gets barriers only, 0x1 gets both
#define MPP_DEBUG_COLLECTIVES 0x5  // setting 0x4 gets non-barrier only, 0x1 gets both
#define MPP_DEBUG_COREFILE    0x8  // make a corefile (on PE0) when error found

// floor( log_2( x ) )
// Note: returns -1 if x==0
static inline long mpp_floor_log2 (ulong x)
{
  return 63 - _leadz( x );  // uses knowledge of leadz being 64-bit
}

// ceil( log_2( x ) )
// Note: returns 64 if x==0 (but x==0 is not a valid input!)
//       returns 0  if x==1 (correct, but depends on x==0 case of floor_lg)

static inline long mpp_ceil_log2 (ulong x)
{
  return 1 + mpp_floor_log2( x-1 );
}

//////////////////////
// threading and locks

/* `unsafecomms_lock` may be turned into no-ops based on the following rationale:
 * | ----------------------- | -------------- | ------------------------------------------- |
 * | user needs thread safe  | mpp_util mutex | noop (shmem_init called with thread safety) |
 * | user does not need safe | noop           | noop                                        |
 */
#if HAVE_THREADSAFE_COMMS
#define unsafecomms_lock(L)    // noop
#define unsafecomms_unlock(L)  // noop
#else
#define unsafecomms_lock(L)    mpp_lock(L)
#define unsafecomms_unlock(L)  mpp_unlock(L)
#endif

typedef void * mpp_mutex_t;

extern mpp_threading_t   mpp_threading;
extern mpp_mutex_t       mpp_mutex_arr[];

enum mpp_lock_e {
  MPP_LOCK_MPRINT,     MPP_LOCK_COMMS,      MPP_LOCK_INIT_WORLD, MPP_LOCK_ATOMIC,
  MPP_LOCK_HOSTNAME,   MPP_LOCK_EVENT,      MPP_LOCK_JOB,        MPP_LOCK_CHECKPOINT,
  MPP_LOCK_FILE,       MPP_LOCK_EUREKA,     MPP_LOCK_GETPUT,     MPP_LOCK_PROFILING,
  // total number of locks:
  MPP_LOCK_NUM
};

// enum for asking for calls to mpp_lock/mpp_unlock or not...
enum ctl_e {
  need_lock, no_lock
};

// actimer:

#define ACTIMER_SHARED
#define ACTIMER_MODULE_NAME mpp_utilV4
#include <actimer.h>

#define BASE_DETAIL    1  // base actimer detail for most mpp calls
#define ATOMIC_DETAIL  2
#define GET_DETAIL     3
#define PUT_DETAIL     4
#define MAX_DETAIL     PUT_DETAIL

#if (BASE_DETAIL < 1)
#error "mpp_actimer_summarize( ) requires that DETAIL 0 _not_ be used with mpp4 library"
#endif

enum mpptimers_e {
  // this timer runs on just the main thread to get total wall time:
  tm_main_thread_all,
  // these timers are all per-thread, but we'll accumulate when reporting:
  tm_worker_all, tm_barrier,    tm_event,      tm_bcast,      tm_pread,
  tm_reduce,     tm_collect,    tm_distribute, tm_job,        tm_mpp_init,
  tm_alloc,      tm_free,       tm_quiet,      tm_fence,
  // these timers are experimental (...due to potential overhead)
  tm_get,        tm_put,        tm_atomic,     tm_lock,       tm_unlock,
  // for sorting
  tm_usort, tm_sortnp_xfer,
  // not a timer, but the total number of timers:
  tm_n_timers
};

// init:

#define DD_ALARM_SECS_DEFAULT  120
#define DD_ALARM_EXIT_VALUE     44
enum dd_e {
  dd_enable, dd_disable
};

// mprint:

enum mprint_prefix_e {
  PREFIX_STD=0, PREFIX_ALL,
  PREFIX_NUM  // count of prefixes
};

enum mprint_op_e {
  MPRINT_SET, MPRINT_GET, MPRINT_GET_PTR
};

// mpp_file:

struct MPP_FILE {
  off_t size;          // file size in bytes
  ulong opt;           // options from mpp_open_expert
  int   fd;            // my local fd (>=0 if open)
  int   active_count;  // >= 1
  int  *active_pes;    // array of size <active_count> (sometimes larger)
                       // first guy is (almost always) main_pe
};

// sortnp:

#if ENABLE_SORTNP

#include <usort.h>

struct sortnp {
  int64_t   max_items;
  size_t    item_sz;
  int64_t   max_put_items;
  ssize_t   usort_scratch_sz;
  usort_t  *usorter;
  ssize_t   oop_buf_sz;
  int64_t   max_hole_items;
  int      *perm;
  uint64_t *thumb_arr;
  //long      recv_items;  // might be used as a symmetric target in future (depends on shmalloc on subsets)
  int       pe_count;
  int       td_count;
  int       comms_td_count;
  bool      use_put_nb;
  bool      perm_is_init;
};

#endif

// alltoall:

// version of the struct
// if it changes we must bump it, and modify mpp_alltoall_set and mpp_alltoall_create
#define ALLTOALL_VERSION  1

struct mpp_alltoall {
  // set during mpp_alltoall_create:
  long  procs;         // remember procs == length of perms
  // allocated during create (and set by mpp_alltoall_init):
  int  *perm;
  // set by mpp_alltoall_init:
  enum a2a_patt comm_pattern;
  enum a2a_p2p  p2p;
  ulong shared_seed;
  long  barrier_period;
  long  reserved;
  long  chunk_nbytes;
  int   verbosity;
  enum a2a_patt a2av_pattern;
};

//
// Begin Private Prototypes
//

// alloc.c
// symmetric memory management

// alltoall.c
void  mpp_make_perm      (long n, int *perm, brand_t *br);
long  mpp_alltoall_expert(const mpp_alltoall_t *a2a, void *dst, const void *src, const size_t *src_sizes,
                          size_t bin_capacity, long max_targets);

// atomic.c

// barrier.c

// broadcast.c

// buffered.c

// checkpoint.c
int   mpp_checkpoint_init(mpp_job_t *job, mpp_job_checkpoint check);
int   mpp_try_checkpoint (mpp_job_t *job, bool job_finalize);
int   mpp_checkpoint_read_all(char *path, ulong *cp_start);
int   mpp_checkpoint_write_one(char *path, ulong cp_value, bool job_finalize, bool eureka);

// comm.c
// communicators
int   mpp_init_world     (int argc, char *argv[]);

// debug.c
int   mpp_debug_ctl   (int new_level);
MPP4_NORETURN
MPP4_NORETURN
void  mpp_debug_exit  (const int debug_pe);
void  mpp_debug_check (const char *fcn, const char *fmt, ...)
#ifdef __GNUC__
  __attribute__ ((format (printf, 2, 3)))
#endif
  ;

// debug get macro (for clarity of calling code):
static inline int mpp_debug_get (void)
{
  return mpp_debug_ctl(-1);
}

// event.c
int   mpp_init_events    (void);

// hash.c

// file.c
int   mkpath             (const char *path, mode_t perms, gid_t gid, bool exist_ok);

// getput.c

// init.c
// initialization/finalization
#define mpp_exist_or_die()  mpp_exist_or_die_fcn(__func__, __FILE__, __LINE__)
void mpp_exist_or_die_fcn(const char *func, const char *file, long line);
void mpp_do_warmup      (void);

// jobs.c
// job distribution (some are private)
void  mpp_local_last_job_eureka_set(bool value);
bool  mpp_local_last_job_eureka_get(void);

// lock.c
// inter-pe locks

// math.c
double rtlnorminv (double prob);

// mprint.c
// parallel printing
int   mprint_prefix_ctl  (enum mprint_op_e op, enum mprint_prefix_e prefix_idx, 
                          void *operand, size_t size, enum ctl_e lock_opt);
void  mprint_release     (void);

// profile.c
void  mpp_profile_init   (char *argv[], int argc);
void  mpp_profile_fin    (void);
// int   mpp_profile_interval_set(int start, int duration);

// reduce.c

// report.c
void mpp_actimer_summarize (int verbosity, bool reset);
void mpp_report_env (int (*report)(FILE *, const char *format, ...),
                     FILE *fp, int who, const char *prefix);

// scratch.c
ssize_t mpp_scratch_init (ssize_t min_nbytes);
size_t mpp_scratch_nbytes_fcn(const char *filename, int line_no);
ssize_t mpp_scratch_nreduce(ssize_t elt_size);
void *mpp_scratch_lock_fcn(const char *filename, int line_no);
void  mpp_scratch_unlock_fcn(const char *filename, int line_no);
int   mpp_scratch_destroy(void);

#define mpp_scratch_nbytes()  mpp_scratch_nbytes_fcn(__FILE__,__LINE__)
#define mpp_scratch_lock()    mpp_scratch_lock_fcn(__FILE__,__LINE__)
#define mpp_scratch_unlock()  mpp_scratch_unlock_fcn(__FILE__,__LINE__)

// thread.c
// thread safety, thread id
int  mpp_thread_level_ctl(int set_level);
void mpp_lock            (enum mpp_lock_e index);
void mpp_unlock          (enum mpp_lock_e index);

// timer.c
double gtod (void);

//
// End Private Prototypes
//


#endif // End: ndef MPP_UTILV4_PRIVATE_H
