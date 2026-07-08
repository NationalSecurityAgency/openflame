#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG -1  // if >=0, do mprint at verbosity==DEBUG

// NANs in reductions are undefined in Shmem (and MPI?) so arbitrarily bad
// things can happen, including different returns values across PEs and
// deadlock. So in MPP4 we scan for NANs. If found, we report and exit.
#define DO_NAN_CHECK(P, N) {                                            \
  long nn = (N);                                                        \
  for (long xx = 0; xx < nn; ++xx) {                                    \
    if (isnan((P)[xx])) {                                               \
      mprint(MY_PROC, 0, "ERROR: found NaN in %s call, exiting..\n", __func__); \
      mpp_exit(1);                                                      \
    }                                                                   \
  }                                                                     \
}

// Note: neither MPI nor SHMEM allow for unequal, overlapping dst and src
//       shmem explicitly allows dst==src while MPI requires use of MPI_IN_PLACE

typedef long double longdouble;  // helpful to workaround space in 'long double'

#defcases (cNAME,cTYPE,cSHMEM_NAME,cMPI_TYPE,cMPI_OP,cPROF,cIS_FP) =    \
  (accumv,       long,       long_sum,        MPI_LONG,  MPI_SUM, PROF_OP_R_ADD_LNG, 0), \
  (  maxv,       long,       long_max,        MPI_LONG,  MPI_MAX, PROF_OP_R_MAX_LNG, 0), \
  (  minv,       long,       long_min,        MPI_LONG,  MPI_MIN, PROF_OP_R_MIN_LNG, 0), \
  (  xorv,       long,       long_xor,        MPI_LONG, MPI_BXOR, PROF_OP_R_XOR_LNG, 0), \
  (   orv,       long,        long_or,        MPI_LONG,  MPI_BOR,  PROF_OP_R_OR_LNG, 0), \
  (  andv,       long,       long_and,        MPI_LONG, MPI_BAND, PROF_OP_R_AND_LNG, 0), \
  (accumv,     double,     double_sum,      MPI_DOUBLE,  MPI_SUM, PROF_OP_R_ADD_DBL, 1), \
  (  maxv,     double,     double_max,      MPI_DOUBLE,  MPI_MAX, PROF_OP_R_MAX_DBL, 1), \
  (  minv,     double,     double_min,      MPI_DOUBLE,  MPI_MIN, PROF_OP_R_MIN_DBL, 1), \
  (accumv, longdouble, longdouble_sum, MPI_LONG_DOUBLE,  MPI_SUM, PROF_OP_R_ADD_DBL, 1), \
  (  maxv, longdouble, longdouble_max, MPI_LONG_DOUBLE,  MPI_MAX, PROF_OP_R_MAX_DBL, 1), \
  (  minv, longdouble, longdouble_min, MPI_LONG_DOUBLE,  MPI_MIN, PROF_OP_R_MIN_DBL, 1)

int mpp_##cNAME##_##cTYPE (cTYPE *dst, cTYPE *src, size_t count)
{
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p %p %zd", dst, src, count);
  }

  actimer_start(tm_reduce, BASE_DETAIL);
  mpp_profile_t sample = mpp_profile_new();

#if defined(MPP_USE_SHMEM)
  mpp_comm_t comm = MPP_COMM_CURR;
  // compute workspace in number of elts of *dst:
  long  chunk = mpp_scratch_nreduce(sizeof(*dst));
  cTYPE *work = mpp_scratch_lock();

  if (count > chunk && DEBUG >= 0)
    mprint(0, DEBUG, "reduce chunk is %zd elements\n", chunk);

#if 0  
  // hacks to check canary in scratch routines:
  // _never_ enable in production release, for internal testing only
  if ((PROCS/2) == MY_PROC) {
    work[-1] = 0x7779997779995553uL;
    ssize_t tot = mpp_scratch_nbytes() / sizeof(*work);
    work[tot] = 0x999222999222888uL;
  }
  // end: testing hacks
#endif  

  for (long i = 0; i < count; i+=chunk) {
    long my_count = MIN(chunk, count-i);
    mpp_barrier(1);
#if cIS_FP
    DO_NAN_CHECK(&src[i], my_count);
#endif
    shmem_##cSHMEM_NAME##_to_all(&dst[i], &src[i], my_count, 
                                 comm.start,
                                 comm.internal->lg_stride,
                                 comm.size,
                                 work,
                                 comm.internal->sync_reduce);
  }
  mpp_scratch_unlock();  // mark scratch as available

#elif defined(MPP_USE_MPI)
  mpp_comm_t comm = MPP_COMM_CURR;
  const long chunk = MPI_INT_CHUNK;

  for (long i = 0; i < count; i+=chunk) {
    long my_count = MIN(chunk, count-i);
    mpp_barrier(1);
#if cIS_FP
    DO_NAN_CHECK(&src[i], my_count);
#endif
    MPI_Allreduce((src == dst) ? MPI_IN_PLACE : &src[i],
                  &dst[i],
                  my_count,
                  cMPI_TYPE,
                  cMPI_OP,
                  comm.internal->mpi_comm);
  }

#else  // single node
#if cIS_FP
  DO_NAN_CHECK(&src[0], count);
#endif
  if (dst != src)
    memcpy(dst, src, count*sizeof(*dst));

#endif
  mpp_profile_stop(&sample, cPROF, -1, count*sizeof(*dst));
  actimer_stop(tm_reduce, BASE_DETAIL, count);

  return 0;
}

#endcases


// returns true if all items are element-wise equal, else return false
// optionally, if dst is non-NULL, returns element-wise true/false.  dst need not be symmetric
bool mpp_equalv_long (bool *dst, long *src, size_t count)
{
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    // Note: dst need not be symmetric
    mpp_debug_check(__func__, "%p %ld", src, count);
  }

  bool ret = true;

  const long vlen = MIN(64, count);
  long save[vlen];

  while (count > 0) {
    const long iter = MIN(count, vlen);

    long i;
    
    for (i = 0; i < iter; i++)
      save[i] = src[i];
    // compute (in-place) max
    mpp_maxv_long(src, src, iter);
    // set to true if we agree with max
    for (i = 0; i < iter; i++)
      src[i] = (save[i] == src[i]) ? 1 : 0;
    // reduce by and
    mpp_andv_long(src, src, iter);

    for (i = 0; i < iter; i++) {
      bool test = src[i];

      ret &= test;
      if (dst)
        dst[i] = test;
      // replace original item
      src[i] = save[i];
    }
    
    src += iter;
    if (dst)  dst += iter;
    count -= iter;
  }

  return ret;
}

// some macros to create easy to call scalar versions 

#define SR_CONCAT1(OP,TYPE)   mpp_ ## OP      ## _ ## TYPE
#define MPP_CONCAT1(OP,TYPE)  mpp_ ## OP ## v ## _ ## TYPE

#define SCALAR_REDUCE(OP,TYPE) SR_CONCAT1(OP,TYPE)
#define REDUCE_CALL(OP,TYPE)   MPP_CONCAT1(OP,TYPE)

#define SR_COUNT 1

#define SR_FUNCTION(OP,TYPE)                    \
  TYPE SCALAR_REDUCE(OP,TYPE)(TYPE val) {       \
    TYPE ret;                                   \
    static TYPE dst[SR_COUNT], src[SR_COUNT];   \
    src[0] = val;                               \
    REDUCE_CALL(OP,TYPE)(dst, src, SR_COUNT);   \
    ret = dst[0];                               \
    return ret;                                 \
  }

SR_FUNCTION(accum, long)
SR_FUNCTION(accum, double)
SR_FUNCTION(accum, longdouble)
SR_FUNCTION(max,   long)
SR_FUNCTION(max,   double)
SR_FUNCTION(max,   longdouble)
SR_FUNCTION(min,   long)
SR_FUNCTION(min,   double)
SR_FUNCTION(min,   longdouble)
SR_FUNCTION(xor,   long)
SR_FUNCTION(or,    long)
SR_FUNCTION(and,   long)

// this scalar version is a bit special

bool mpp_equal_long (long val)
{
  static long src[SR_COUNT];
  src[0] = val;
  return mpp_equalv_long(NULL, src, SR_COUNT);
}

// old name:
bool mpp_long_is_equal (long val)
{
  return mpp_equal_long(val);
}

