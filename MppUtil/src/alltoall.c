#include <assert.h>
#include <limits.h>
#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG  4    // debug verbosity, 0=max
#define INFO   1    // info  verbosity, 0=max

//#define INDEX_MAX INT16_MAX  // for MPI testing only
#define INDEX_MAX INT_MAX      // the normal definition

static
bool  alltoall_exists    (const mpp_alltoall_t *a2a)
{
  if (NULL == a2a) {
    mprint(MY_PROC, 0, "ERROR: alltoall_exists called on NULL input\n");
    mpp_exit(1);
  }

  if      (PROCS != a2a->procs)  return false;
  else if (NULL  == a2a->perm)  return false;
  else                           return true;
}

// Note: collective, so no thread safety...
// of course, all PEs must call with identical arguments

mpp_alltoall_t *mpp_alltoall_create(int verbosity)
{
  long nerr=0;
  mpp_alltoall_t *a2a=NULL;

#if (ALLTOALL_VERSION != 1)
#error "ALLTOALL_VERSION has changed"
#endif

  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  // allocate and zeroize our alltoall object
  a2a = (mpp_alltoall_t *) calloc(1, sizeof(*a2a));
  if (NULL == a2a)  nerr++;
  nerr = mpp_accum_long(nerr);
  if (nerr > 0) {
    mprint(0, 0, "ERROR(1): memory allocation failed\n");
    goto DONE;
  }

  // now allocate space for perm on PROCS items
  a2a->perm = calloc(PROCS, sizeof(int));
  if (NULL == a2a->perm)  nerr++;
  nerr = mpp_accum_long(nerr);
  if (nerr > 0) {
    mprint(0, 0, "ERROR(2): memory allocation failed\n");
    goto DONE;
  }

  a2a->procs = PROCS;  // important to save this... equal to length of permutation

  mpp_alltoall_set_level(a2a, verbosity);

 DONE:
  if (nerr > 0) {
    if (NULL != a2a)
      mpp_alltoall_destroy(a2a);
    a2a = NULL;
  }

  return a2a;
}

// make dest logically equivalent to source
// both must already have been created, and source should have been init-ed

int   mpp_alltoall_set   (mpp_alltoall_t *dest, const mpp_alltoall_t *source)
{
#if (ALLTOALL_VERSION != 1)
#error "ALLTOALL_VERSION has changed"
#endif

  if (! alltoall_exists(dest)) {
    mprint(MY_PROC, 0, "ERROR: dest not valid!\n");
    return -1;
  }
  if (! alltoall_exists(source)) {
    mprint(MY_PROC, 0, "ERROR: source not valid!\n");
    return -2;
  }

  // ->procs must agree, since that controls the size of the perms
  if (dest->procs != source->procs) {
    mprint(MY_PROC, 0, "ERROR: dest->procs (%ld) != source->procs (%ld)\n",
            dest->procs, source->procs);
    return -3;
  }

  if (PROCS != dest->procs)
    mprint(MY_PROC, 0, "WARNING: PROCS (%ld) != dest->procs (%ld)\n", PROCS, dest->procs);

  // copy the scalars:
  dest->comm_pattern   = source->comm_pattern;
  dest->p2p            = source->p2p;
  dest->shared_seed    = source->shared_seed;
  dest->barrier_period = source->barrier_period;
  dest->chunk_nbytes   = source->chunk_nbytes;
  dest->verbosity      = source->verbosity;
  dest->a2av_pattern   = source->a2av_pattern;

  // now handle the perm specially:
  long i;

  for (i = 0; i < dest->procs; i++)
    dest->perm[i] = source->perm[i];

  return 0;
}

void  mpp_make_perm      (long n, int *perm, brand_t *br)
{
  // exchange algorithm
  long i, j, k;

  perm[0] = 0;
  for (i = 1; i < n; i++) {
    j = brand(br) % (i+1);
    if (j < i) {
      k = perm[j];
      perm[j] = i;
      perm[i] = k;
    }
    else {
      perm[i] = i;
    }
  }
}

// do a quick sanity check to see that it looks like a perm of 0..n-1
// we check: (i) in-bounds, (ii) perm[i] != perm[0], (iii) correct sum

static MPP4_NOWARN
int   quick_perm_check   (long n, int *perm)
{
  long i;
  long sum_expect = 0;
  long sum_actual = 0;

  if (NULL == perm)
    return -1;

  for (i = 0; i < n; i++) {
    if (perm[i] < 0 || perm[i] >= PROCS)
      break;
    if (i >= 1 && perm[i] == perm[0])
      break;
    sum_actual += perm[i];
  }
  if (i < n)
    return -2;

  sum_expect = ((0 + n-1) * n) / 2;
  if (sum_actual != sum_expect)
    return -3;
  
  // passes partial check
  return 0;
}

static
int   comm_pattern_init  (mpp_alltoall_t *a2a, int comm_pattern)
{
  int ret=-1;
  int verbosity = mpp_alltoall_get_level(a2a);
  bool has_getput=false;
  int *pi1=NULL, *pi2=NULL;

#if MPP_USE_SHMEM
  has_getput = true;
#endif

  if (1 == PROCS)
    has_getput = true;  // mpp_ wraps them to memcpy

  if (has_getput) {
    // make some scratch parms to use below...
    pi1 = malloc(PROCS * sizeof(*pi1));
    pi2 = malloc(PROCS * sizeof(*pi2));

    if (NULL == pi1 || NULL == pi2) {
      mprint(MY_PROC, 0, "out of memory!!!\n");
      mpp_exit(1);
    }
  }

  switch(comm_pattern) {
    long i, j;
    brand_t br;
    
  case MPP_A2A_RANDOM:
    if (has_getput) {
      brand_init(&br, a2a->shared_seed + MY_PROC);  // different per-PE sequence
      
      // random perm
      mpp_make_perm(PROCS, a2a->perm, &br);
      
      mprint(0, verbosity, "init: per-pe random perm\n");
      ret = 0;  // ok
    }
    break;
    
  case MPP_A2A_1PERM:
    if (has_getput) {
      brand_init(&br, a2a->shared_seed);  // identical on all PEs

      // perm1: shared perm
      mpp_make_perm(PROCS, pi2, &br);

      // rotate by MY_PROC:
      for (i = 0; i < PROCS; i++)
        a2a->perm[i] = pi2[ (i + MY_PROC) % PROCS ];
      
      mprint(0, verbosity, "init: translate + shared perm\n");
      ret = 0;  // ok
    }
    break;
    
  case MPP_A2A_2PERM:
    if (has_getput) {
      brand_init(&br, a2a->shared_seed);  // identical on all PEs

      // perm1: shared perm
      mpp_make_perm(PROCS, pi1, &br);

      // perm2: shared perm
      mpp_make_perm(PROCS, pi2, &br);

#if 0  // old:      
      // translate by pi1[MY_PROC]
      for (i = 0; i < PROCS; i++)
        a2a->perm[i] = pi2[ (i + pi1[ MY_PROC ]) % PROCS ];
#else  // improved:
      for (i = 0; i < PROCS; i++)
        a2a->perm[i] = (pi2[ i ] + pi1[ MY_PROC ]) % PROCS;
#endif

      mprint(0, verbosity, "init: 2perm\n");
      ret = 0;  // ok
    }
    break;
    
  case MPP_A2A_MOD:
    if (has_getput) {
      // perm: rotate by my_proc
      for (i = 0; i < PROCS; i++)
        a2a->perm[i] = (MY_PROC + i) % PROCS;
      
      mprint(0, verbosity, "init: mod N\n");
      ret = 0;  // ok
    }
    break;
    
  case MPP_A2A_XOR:
    if (has_getput) {
      // perm: ^ MY_PROC (squash invalids)
      for (i = j = 0; j < PROCS; i++) {
        a2a->perm[j] = MY_PROC ^ i;
        // keep if in range
        if (a2a->perm[j] < PROCS)
          j++;
      }
      
      mprint(0, verbosity, "init: xor\n");
      ret = 0;  // ok
    }
    break;
    
#if MPP_USE_MPI
  case MPP_A2A_MPI:
    mprint(0, verbosity, "init: MPI_Alltoall\n");
    ret = 0;  // ok
    break;

#endif  // End: MPP_USE_MPI

  case MPP_A2A_VENDOR:
#if SHMEM_VERSION >= SHMEM_SPEC(1,3)
    ret = 0;   // ok
#else
    ret = -2;  // not available
#endif

    if (0 == ret)
      mprint(0, verbosity, "init: vendor-supplied\n");
    break;

  default:
    ret = -3;  // no match
  }

  // clean up scratch parms
  free(pi1); pi1 = NULL;
  free(pi2); pi2 = NULL;

#if 0  // debug/test only
  if (has_getput) {
    int who = PROCS-1;
    mprint(who, 1, "perm is: ");
    for (int i = 0; i < PROCS; i++)
      mprint(who, 1, " %6d", a2a->perm[i]);
    mprint(who, 1, "\n");
    if (MY_PROC==who)
      mpp_exit(0);
  }
#endif  

  return ret;
}

// Note: must be called AFTER comm_pattern_init

static
int   p2p_init           (const mpp_alltoall_t *a2a, int p2p)
{
  switch(p2p) {
  case MPP_A2A_PUT:
  case MPP_A2A_GET:
    return 0;

  case MPP_A2A_PUTNB:
  case MPP_A2A_GETNB:
#if MPP_SHMEM_NB
    return 0;
#else
    return -1;  // not available
#endif

  default:
    return -2;  // no match
  }
}

int   mpp_alltoall_init  (mpp_alltoall_t *a2a, int allowed_patterns, int allowed_p2p,
                          long chunk_nbytes, long barrier_period, long reserved)
{
  long i;

  // check some preconditions
  if (!alltoall_exists(a2a))
    return -1;

  int verbosity = mpp_alltoall_get_level(a2a);

  a2a->shared_seed = 54321;  // a shared seed for all PEs

  // make sure allowed communication patterns is set
  if (0 == allowed_patterns) {
    allowed_patterns = MPP_A2A_GOODPATT;
    mprint(0, verbosity, "defaulting to MPP_A2A_GOODPATT\n");
  }

  // make sure allowed p2p is set
  if (0 == allowed_p2p) {
    allowed_p2p = MPP_A2A_ANYP2P;
    mprint(0, verbosity, "defaulting to MPP_A2A_ANYP2P\n");
  }

  // generic defaults
  a2a->chunk_nbytes   = 24576;
  a2a->barrier_period = 4096;

  // set chunk_nbytes
  if (chunk_nbytes > 0) {
    a2a->chunk_nbytes = chunk_nbytes;
  }

  // set barrier_period
  if (barrier_period > 0) {
    a2a->barrier_period = barrier_period;
  }

  // We'll try allowed comm patterns in numerical order (least to greatest)
  // We require that the "vendor" patterns precede the others
  a2a->comm_pattern = 0;
  for (i = 0; i < 31; i++) {
    int comm_pattern = 0x1 << i;

    if (0 == (allowed_patterns & comm_pattern))
      continue;  // try again

    if (0 == comm_pattern_init(a2a, comm_pattern)) {
      // found a winner, but we might need another one for alltoallv
      if (0 == a2a->comm_pattern)
        a2a->comm_pattern = comm_pattern;
      if (MPP_A2A_VENDOR == comm_pattern)
        continue;
      a2a->a2av_pattern = comm_pattern;
      break;
    }
  }
  if (i >= 32) {
    mprint(0, 0, "ERROR(2): no valid comm pattern found (of %04x)\n", allowed_patterns);
    return -2;
  }

  // We'll try allowed point-to-point operations in numerical order (least to greatest)
  for (i = 0; i < 32; i++) {
    int p2p = 1L << i;

    if (0 == (allowed_p2p & p2p))
      continue;  // try again

    if (0 == p2p_init(a2a, p2p)) {
      // found a winner
      a2a->p2p = p2p;
      break;
    }
  }

  if (i >= 32) {
    mprint(0, 0, "ERROR(3): no valid p2p options found (of %04x)\n", allowed_p2p);
    return -3;
  }

  return 0;
}

typedef void (*p2p_fcn_ptr)(void *, const void *, size_t, int);

// setup for point-to-point protocol: returns 'use_puts' or negative
static
int p2p_function        (const mpp_alltoall_t *a2a, p2p_fcn_ptr *fcn)
{
  switch (a2a->p2p) {
  case MPP_A2A_PUT:
    mprint(0, DEBUG, "using mpp_putmem\n");
    *fcn = &mpp_putmem;
    return true;

  case MPP_A2A_GET:
    mprint(0, DEBUG, "using mpp_getmem\n");
    *fcn = &mpp_getmem;
    return false;

  case MPP_A2A_PUTNB:
    mprint(0, DEBUG, "using mpp_putmem_nb\n");
    *fcn = &mpp_putmem_nb;
    return true;

  case MPP_A2A_GETNB:
    mprint(0, DEBUG, "using mpp_getmem_nb\n");
    *fcn = mpp_getmem_nb;
    return false;

  default:
    return -1;
  }
}

// returns < 0 for error
// else return number of passes done (typically PROCS)

static
long  do_mpp_alltoall    (const mpp_alltoall_t *a2a, void *dst_in, size_t bin_capacity, 
                          const void *src_in, size_t send_max, long max_targets)
{
  // Start with a barrier to ensure the src/dst arrays are ready
  mpp_barrier(1);

  if (max_targets <= 0 || max_targets > PROCS) {
    mprint(0, INFO, "WARNING> max_targets (%ld) invalid -- changing to PROCS = %ld\n",
            max_targets, PROCS);
    max_targets = PROCS;
  }

  // soundness check
  if (PROCS <= 0) {
    mprint(0, 0, "ERROR(1): bad value of PROCS(%ld)\n", PROCS);
    return -1;
  }
  // uniprocessor case
  if (1 == PROCS) {
    if (dst_in != src_in)
      memmove(dst_in, src_in, bin_capacity);
    return PROCS;
  }

#if MPP_USE_SHMEM
  int verbosity = mpp_alltoall_get_level(a2a);

  // (partial) soundness check on perms
  if (quick_perm_check(PROCS, a2a->perm)) {
    mprint(0, 0, "ERROR(2): bad perm\n");
    return -2;
  }

  p2p_fcn_ptr p2p_fcn;
  int use_puts = p2p_function(a2a, &p2p_fcn);
  if (use_puts < 0) {
    mprint(0, 0, "ERROR(4): bad p2p (0x%x)\n", a2a->p2p);
    return -4;
  }

        uchar *dst = dst_in;
  const uchar *src = src_in;
  long   chunk_nbytes   = a2a->chunk_nbytes;
  long   barrier_period = a2a->barrier_period;
  int   *perm = a2a->perm;

  if (chunk_nbytes <= 0 || 0 != (chunk_nbytes % sizeof(*dst))) {
    mprint(0, 0, "ERROR(5): bad chunk_nbytes (%ld)\n", chunk_nbytes);
    return -5;
  }

  if (bin_capacity < 0 || 0 != (bin_capacity % sizeof(*dst))) {
    mprint(0, 0, "ERROR(6): bad bin_capacity (%zd)\n", bin_capacity);
    return -6;
  }
  
  // TODO:
  // a good idea would be to move away from the function pointers and instead
  // have some variables below which tell us which p2p case we are in
  // get vs. put, regular vs. nb
  // then for every transfer we call a static inline function to compute
  //   1. unaligned start (if any)
  //   2. big aligned body
  //   3. unaligned end (if any)
  //
  // after that we would do
  // if (start) <p2p_mem>(small start)
  // <p2p_64 or 128>(main body)
  // if (end)   <p2p_mem>(small end)
  //
  // this has the major advantage that even for unaligned cases we should get pretty good performance
  //
  long i, b, n_bytes, rem_pe, barrier_countdown;

  mprint_np(0, verbosity, "%s\n", mpp_alltoall_info(a2a));  // TODO: re-think verbosity, auto-tuning
                                                            // reporting, etc.
  barrier_countdown = barrier_period;

  for (b = 0; b < send_max; b+=chunk_nbytes) {
    n_bytes = MIN(chunk_nbytes, send_max-b);
    //n_bytes = MIN(chunk_nbytes, bin_capacity-b);

    for (i = 0; i < max_targets; i++) {
      long dst_idx, src_idx;
      
      rem_pe = perm[i];
      
      if (use_puts) { dst_idx = MY_PROC;  src_idx = rem_pe;  }
      else          { dst_idx = rem_pe;   src_idx = MY_PROC; }
      
      p2p_fcn(&dst[dst_idx * bin_capacity + b],  // dst
               &src[src_idx * bin_capacity + b],  // src
               n_bytes,                           // number of elts
               rem_pe);                          // remote pe
      
      barrier_countdown--;
      if (barrier_countdown <= 0) {
        // TODO: experiment with mpp_quiet() instead...
        mpp_barrier(1);
        barrier_countdown = barrier_period;
      }
    }
  }

  mpp_barrier(1);
  mprint(0, DEBUG, "end of alltoall\n");
  
  return max_targets;

#else
  mprint(0, 0, "ERROR(9): Shmem case, but Shmem library not available\n");
  return -9;

#endif
}

// currently we do per-PE error checking to avoid overhead
// but this could lead to deadlock if the user calls us incorrectly
// we assume mpp_alltoall_init has done some checking...
//
// the expert version just means we can stop early (for autotuning)
// the public function calls this with max_targets==PROCS
// but it also allows for implementing alltoall_simple where src_sizes[] is
// passed in.  If src_sizes==NULL then it's just alltoall.
//
// we return #passes done or < 0 for error

long  mpp_alltoall_expert(const mpp_alltoall_t *a2a, void *dst, const void *src,
                          const size_t *src_sizes, size_t bin_capacity, long max_targets)
{
  mpp_comm_t comm = MPP_COMM_CURR;

  if (!alltoall_exists(a2a)) {
    mprint(0, 0, "ERROR(1): bad mpp_alltoall_t\n");
    return -1;
  }

  mprint(0, DEBUG, "max_targets %ld src %p nb %zd dst %p internal %p\n",
          max_targets, src, bin_capacity, dst, (void *)comm.internal);

  switch(a2a->comm_pattern) {
  case MPP_A2A_MPI:
#if MPP_USE_MPI
    if (bin_capacity > (long)INT_MAX) {
      mprint(0, 0, "ERROR(2): exceeded INT_MAX with MPI_Alltoall\n");
      return -2;
    }

    mpp_profile_t sample = mpp_profile_new();
    // MPI case, no barrier needed
    MPI_Alltoall(src,
                 bin_capacity,
                 MPI_CHAR,
                 dst,
                 bin_capacity,
                 MPI_CHAR,
                 comm.internal->mpi_comm);

    mpp_profile_stop(&sample, PROF_OP_A2A, -1, bin_capacity);
    // TODO: check return code?
    return PROCS;  // return #passes done
#else
    mprint(0, 0, "ERROR(3): MPI not available\n");
    return -3;
#endif
    break;  // End: case MPP_A2A_MPI
    
  case MPP_A2A_VENDOR:
    if (max_targets != PROCS)
      mprint(0, INFO, "WARNING> cannot reduce passes in vendor case\n");

    // Vendor cases: we need a barrier because we don't have two sync
    // arrays to alternate between.

    mpp_barrier(1);
    bool fallback = false;

    // Cray: shmemx_alltoall
#if HAVE_SHMEMX_ALLTOALL

    // TODO: if NULL != src_sizes, we should call Cray's shmem_alltoallv,
    //       using the mpp_scratch* functions to hold the extra symmetric stuff...
    // Note: for now we always send all the data, which can clearly affect performance
    mpp_profile_t sample = mpp_profile_new();
    shmemx_alltoall(dst,
                    src,
                    bin_capacity, 
                    comm.start,
                    comm.internal->lg_stride,
                    comm.size,
                    comm.internal->sync_alltoall);

    mpp_profile_stop(&sample, PROF_OP_A2A, -1, bin_capacity);

    return PROCS;  // return #passes done

#elif SHMEM_VERSION >= SHMEM_SPEC(1,3)

    mpp_profile_t sample = mpp_profile_new();
    if (bin_capacity % 8 == 0)
    {
      shmem_alltoall64(dst,
                       src,
                       bin_capacity / 8,
                       comm.start,
                       comm.internal->lg_stride,
                       comm.size,
                       comm.internal->sync_alltoall);
    }
    else if (bin_capacity % 4 == 0)
    {
      shmem_alltoall32(dst,
                       src,
                       bin_capacity / 4,
                       comm.start,
                       comm.internal->lg_stride,
                       comm.size,
                       comm.internal->sync_alltoall);
    }
    else
      fallback = true;

    mpp_profile_stop(&sample, PROF_OP_A2A, -1, bin_capacity);

    if (!fallback)
      return PROCS;  // return #passes done
    
#else
    mprint(0, 0, "ERROR(4): Vendor routine not available\n");
    return -4;
#endif
    break;  // End: case MPP_A2A_VENDOR
    
  default:
    break;
  }

  // Standard case: neither VENDOR nor MPI, or VENDOR was tried but no
  // appropriate shmem_alltoall function was available.  (An appropriate
  // pattern was created to support alltoallv, so it's available.)
  int ret;
  int64_t send_max = bin_capacity, i;
  if (NULL != src_sizes)
    {
      send_max = src_sizes[0];
      for (i = 1; i < PROCS; i++)
        send_max = MAX(send_max, src_sizes[i]);
        
      send_max = mpp_max_long(send_max);
    }
      
  mpp_profile_t sample = mpp_profile_new();
  ret = do_mpp_alltoall(a2a, dst, bin_capacity, src, send_max, max_targets);
  mpp_profile_stop(&sample, PROF_OP_A2A, -1, bin_capacity);

  return ret;  // return #passes done
}

// here we return 0 on success, < 0 on error

int   mpp_alltoall       (const mpp_alltoall_t *a2a, void *dst, const void *src, size_t bin_capacity)
{
  long ret = 0;

  ret = mpp_alltoall_expert(a2a, dst, src, NULL, bin_capacity, PROCS);
  if      (ret < 0) {
    return ret;  // failed
  }
  else if (ret != PROCS) {
    mprint(0, 0, "ERROR: expected %ld from mpp_alltoall_expert but got %ld\n",
            PROCS, ret);
    return -1;
  }

  return 0;    // ok
}

int   mpp_alltoall_postproc_bins(char *buf, const size_t *bin_sizes, size_t bin_capacity,
                                 size_t bin_count, enum a2a_order order)
{
  int ret = 0;

  // handle the packing
  switch (order) {
  case MPP_A2A_BINNED:
    // nothing to do...
    break;

  case MPP_A2A_COMPRESSED:
    // 'squeeze' things down, retain order
    {
      ssize_t idx = 0;
      ssize_t rd  = 0;
      ssize_t wr  = 0;

      for (idx = 0; idx < bin_count; idx++) {
        memmove(&buf[wr], &buf[rd], bin_sizes[idx]); 
        wr += bin_sizes[idx];
        rd += bin_capacity;
      }
    }
    break;

  case MPP_A2A_REPACKED:
    // fill holes as efficiently as possible, results are likely permuted
    {
      // we want to fill holes from the top...
      ssize_t fill_idx    = -1;
      ssize_t fill_need   = 0;
      ssize_t fill_pos    = -1;

      // ...using data from the bottom
      ssize_t steal_idx   = bin_count;
      ssize_t steal_avail = 0;
      ssize_t steal_pos   = -1;

      while (1) {
        // look for a hole
        while (fill_idx < steal_idx && fill_need <= 0) {
          fill_idx++;
          if (fill_idx < bin_count) {
            fill_need = bin_capacity - bin_sizes[fill_idx];
            fill_pos  = bin_capacity * fill_idx + bin_sizes[fill_idx];  // _top_ of hole
          }
        }

        // look for a candidate to steal
        while (fill_idx < steal_idx && steal_avail <= 0) {
          steal_idx--;
          if (steal_idx >= 0) {
            // in one round, we can steal up to the whole last bin...
            steal_avail = bin_sizes[steal_idx];
            steal_pos   = bin_capacity * steal_idx + steal_avail;  // _bottom_ of steal
          }
        }

        if (steal_avail > 0 && fill_need > 0) {
          ssize_t amount = MIN(steal_avail, fill_need);

          memmove(&buf[fill_pos], &buf[steal_pos - amount], amount);
          fill_pos    += amount;
          fill_need   -= amount;
          steal_pos   -= amount;
          steal_avail -= amount;
        }
        else {
          break; // we're done!
        }
      }
    }
    break;

  default:
    mprint(MY_PROC, 0, "ERROR: invalid order mode - %d\n", order);
    ret = -1;
    break;
  }

  return ret;
}

// here we return 0 on success, < 0 on error

int   mpp_alltoallv_simple(const mpp_alltoall_t *a2a, void *dst, size_t *dst_sizes,
                           size_t bin_capacity, enum a2a_order dst_order,
                           const void *src, const size_t *src_sizes)
{
  long i;
  long error_count = 0;
  long ret         = 0;

  for (i = 0; i < PROCS; i++) {
    if (src_sizes[i] < 0 || src_sizes[i] > bin_capacity)
      error_count++;
  }
  error_count = mpp_accum_long(error_count);
  if (error_count) {
    mprint(0, 0, "ERROR: src_sizes[] out-of-range\n");
    return -1;
  }

#if MPP_USE_MPI
  // HACK HACK HACK
  // TODO: implement by MPI_Alltoallv...
  // Note: the int-ness of MPI may constrain the amount of data we can work on...
  mprint(0, 0, "ERROR: not yet implemented!!!\n");
  mpp_exit(1);

#else
  // do the full all-to-all
  // TODO: restrict to max over all bins
  // TODO: restrict to max over all bins
  ret = mpp_alltoall_expert(a2a, dst, src, src_sizes, bin_capacity, PROCS);
  if      (ret < 0) {
    return ret;  // failed
  }
  else if (ret != PROCS) {
    mprint(0, 0, "ERROR: expected %ld from mpp_alltoall_expert but got %ld\n",
            PROCS, ret);
    return -2;
  }

  // now inform remote PEs of how much data they have via tiny all-to-all
  ret = mpp_alltoall(a2a, dst_sizes, src_sizes, sizeof(*dst_sizes));

  if (ret) {
    mprint(0, 0, "ERROR: all-to-all for dst_sizes failed: %ld\n", ret);
    return -3;
  }

#endif

  ret = mpp_alltoall_postproc_bins(dst, dst_sizes, bin_capacity, PROCS, dst_order);
  error_count = (ret) ? 1 : 0;
  error_count = mpp_accum_long(error_count);

  if (error_count)
    return -4;

  // success
  return 0;
}

int   mpp_alltoall_destroy(mpp_alltoall_t *a2a)
{
  if (NULL == a2a) {
    mprint(MY_PROC, 0, "WARNING: called on NULL pointer\n");
    return -1;
  }
  // free perm
  free(a2a->perm);
  a2a->perm = NULL;
  // free a2a
  free(a2a);

  // cleanup static space in mpp_alltoall_info
  // this is shared within the library, but will be reallocated if needed
  // this _seems_ like a convenient to catch it without requiring user interaction
  mpp_alltoall_info(NULL);

  return 0;
}

int   mpp_alltoall_get_level(const mpp_alltoall_t *a2a)
{
  int ret = a2a->verbosity;

  return ret;  // return current
}

int   mpp_alltoall_set_level(mpp_alltoall_t *a2a, int verbosity)
{
  int ret = a2a->verbosity;

  a2a->verbosity = verbosity;  // set new
  return ret;                  // return old
}

char *mpp_alltoall_info  (const mpp_alltoall_t *a2a)
{
  static mpp_string *s = NULL;

  // WARNING: not thread-safe

  if (NULL == a2a) {
    if (NULL != s) {
      mpp_string_free(s, true);
      s = NULL;
    }
    return "NULL_A2A";
  }

  // we'll re-use this for future calls
  if (NULL == s)
    s = mpp_string_new("");

  // reset string (space still allocated, however)
  mpp_string_assign(s, "");

  bool report_internal=true;

  if (MPP_A2A_VENDOR == a2a->comm_pattern)
    mpp_string_append_printf(s, "VENDOR[0x%03x] + ", a2a->comm_pattern);

  switch (a2a->a2av_pattern) {
  case MPP_A2A_MPI:
    mpp_string_append(s, "MPI");
    report_internal = false;  // internal params are unused
    break;

  case MPP_A2A_2PERM:
    mpp_string_append(s, "2PERM");
    break;
    
  case MPP_A2A_1PERM:
    mpp_string_append(s, "1PERM");
    break;
    
  case MPP_A2A_RANDOM:
    mpp_string_append(s, "RANDOM");
    break;
    
  case MPP_A2A_MOD:
    mpp_string_append(s, "MOD");
    break;
    
  case MPP_A2A_XOR:
    mpp_string_append(s, "XOR");
    break;
    
  default:
    mpp_string_append(s, "UNKNOWN");
    break;
  }
  mpp_string_append_printf(s, "[0x%03x] ", a2a->a2av_pattern);
  
  if (report_internal) {
    switch(a2a->p2p) {
    case MPP_A2A_PUT:
      mpp_string_append(s, "PUT");
      break;
      
    case MPP_A2A_GET:
      mpp_string_append(s, "GET");
      break;
      
    case MPP_A2A_PUTNB:
      mpp_string_append(s, "PUTNB");
      break;
      
    case MPP_A2A_GETNB:
      mpp_string_append(s, "GETNB");
      break;
      
    default:
      mpp_string_append(s, "UNKNOWN");
      break;
    }
    mpp_string_append_printf(s, "[0x%02x] ", a2a->p2p);
    
    mpp_string_append_printf(s, "chunk_nbytes %7ld barrier_period %4ld",
                             a2a->chunk_nbytes, a2a->barrier_period);
  }  

  // WARNING: space not reclaimed prior to exit, but it's not a big deal...
  
  return s->str;
}

#if MPP_USE_MPI
static
int do_mpi_alltoallv     (const char *sendbuf, const size_t scounts[], const size_t sdispls[],
                          char *recvbuf, const size_t rcounts[], const size_t rdispls[],
                          size_t unit, MPI_Comm comm, int npes)
{
  // Figure out the chunk size we need to use.  We use uint64_t instead of
  // size_t because MPI_SIZE_T is not defined.
  uint64_t extent = MAX(sdispls[npes - 1] + scounts[npes - 1],
                        rdispls[npes - 1] + rcounts[npes - 1]);
  MPI_Allreduce(MPI_IN_PLACE, &extent, 1, MPI_UINT64_T, MPI_MAX, comm);
  if (extent == 0)
    return 0;
  const size_t csize = 1 + extent / INDEX_MAX;
  // extent / csize < INDEX_MAX, so we can round up to the next chunk without overflow

  // Allocate arrays of ints because that's what MPI_Alltoallv needs
  int (*four_arrays)[npes] = malloc(4 * npes * sizeof(int));
  if (four_arrays == NULL) {
    mprint(MY_PROC, 0, "ERROR: out of memory!\n");
    return -1;
  }
  int *sc = four_arrays[0];
  int *sd = four_arrays[1];
  int *rc = four_arrays[2];
  int *rd = four_arrays[3];

  bool standard_type = true;
  MPI_Datatype basetype;
  if (unit == 1)
    basetype = MPI_CHAR;
  else if (unit == 2)
    basetype = MPI_UINT16_T;
  else if (unit == 4)
    basetype = MPI_UINT32_T;
  else if (unit == 8)
    basetype = MPI_UINT64_T;
  else {
    standard_type = false;
    MPI_Type_contiguous(unit, MPI_CHAR, &basetype);
    MPI_Type_commit(&basetype);
  }

  if (csize == 1) {
    for (int i = 0; i < npes; i++) {
      sc[i] = (int) scounts[i];
      sd[i] = (int) sdispls[i];
      rc[i] = (int) rcounts[i];
      rd[i] = (int) rdispls[i];
    }
    MPI_Alltoallv(sendbuf, sc, sd, basetype, recvbuf, rc, rd, basetype, comm);

  } else {

    mprint(0, DEBUG, "using chunks of %zu bytes\n", csize * unit);

    // A fringe can contain up to 2 * (csize - 1) units, plus two header words
    const size_t fsize = 2 + (2 * (csize - 1) * unit + 7) / 8;
    const size_t fringe_bytes = npes * fsize * sizeof(uint64_t);
    uint64_t (*sfringes)[fsize] = calloc(1, fringe_bytes);
    uint64_t (*rfringes)[fsize] = malloc(fringe_bytes);
    if (NULL == sfringes || NULL == rfringes) {
      mprint(MY_PROC, 0, "ERROR: out of memory!!!\n");
      mpp_exit(1);
    }

    for (int i = 0; i < npes; i++) {
      // How many chunks can we definitely send and receive?
      sc[i] = (scounts[i] < csize) ? 0 : (scounts[i] - csize + 1) / csize;
      rc[i] = (rcounts[i] < csize) ? 0 : (rcounts[i] - csize + 1) / csize;

      // Where do those chunks start?
      sd[i] = (sdispls[i] + csize - 1) / csize;
      rd[i] = (rdispls[i] + csize - 1) / csize;

      // What units are left over?
      size_t prefix = MIN(csize * sd[i] - sdispls[i], scounts[i]);
      sfringes[i][0] = prefix;
      char *fdata = (char*) &sfringes[i][2];
      memcpy(fdata, sendbuf + sdispls[i] * unit, prefix * unit);

      size_t border = csize * (sd[i] + sc[i]);
      size_t suffix = MAX(border, sdispls[i] + scounts[i]) - border;
      sfringes[i][1] = suffix;
      memcpy(fdata + prefix * unit, sendbuf + border * unit, suffix * unit);

      assert(16 + (prefix + suffix) * unit <= 8 * fsize);
    }

    /* Make a data type for the chunks, and use it in MPI_Alltoallv. */

    MPI_Datatype chunktype;
    MPI_Type_contiguous(csize, basetype, &chunktype);
    MPI_Type_commit(&chunktype);

    MPI_Alltoallv(sendbuf, sc, sd, chunktype, recvbuf, rc, rd, chunktype, comm);

    MPI_Type_free(&chunktype);

    /* Transfer the leftover data and reassemble the pieces. */

    MPI_Alltoall(sfringes, fsize, MPI_UINT64_T, rfringes, fsize, MPI_UINT64_T, comm);

    // In principle this loop could be multithreaded if we enhanced the API,
    // but we expect to have enough active ranks to saturate memory bandwidth.
    for (int i = 0; i < npes; i++) {
      size_t prefix = rfringes[i][0];
      size_t suffix = rfringes[i][1];
      assert(prefix + csize * rc[i] + suffix == rcounts[i]);

      size_t landed = csize * rd[i];
      size_t target = rdispls[i] + prefix;
      if (landed != target)
        memmove(recvbuf + target * unit,
                recvbuf + landed * unit, csize * rc[i] * unit);

      char* fdata = (char*) &rfringes[i][2];
      memcpy(recvbuf + rdispls[i] * unit, fdata, prefix * unit);
      size_t border = target + csize * rc[i];
      memcpy(recvbuf + border * unit, fdata + prefix * unit, suffix * unit);
    }

    free(rfringes);
    free(sfringes);
  }

  if (!standard_type)
    MPI_Type_free(&basetype);
  free(four_arrays);
  return 0;
}
#endif  // MPP_USE_MPI

int   mpp_alltoallv      (const mpp_alltoall_t *a2a, size_t unit_bytes,
                          void *dst, const size_t rcounts[], const size_t rdispls[],
                          const void *src, const size_t scounts[], const size_t sdispls[])
{
  if (unit_bytes == 0)
    return 0;

  if (1 == PROCS) {
    char* cdst = (char*)dst + unit_bytes * rdispls[0];
    char* csrc = (char*)src + unit_bytes * sdispls[0];
    if (cdst != csrc)
      memmove(cdst, csrc, unit_bytes * MIN(scounts[0], rcounts[0]));
    return 0;
  }

#if MPP_USE_MPI

  MPI_Comm comm = (MPP_COMM_CURR).internal[0].mpi_comm;
  return do_mpi_alltoallv(src, scounts, sdispls, dst, rcounts, rdispls,
                          unit_bytes, comm, PROCS);

#else

  // Start with a barrier to ensure the src/dst arrays are ready
  mpp_barrier(1);

  if (!alltoall_exists(a2a)) {
    mprint(0, 0, "ERROR(1): bad mpp_alltoall_t\n");
    return -1;
  }

  int verbosity = mpp_alltoall_get_level(a2a);
  mprint_np(0, verbosity, "%s\n", mpp_alltoall_info(a2a));

  p2p_fcn_ptr p2p_fcn;
  int use_puts = p2p_function(a2a, &p2p_fcn);
  if (use_puts < 0) {
    mprint(0, 0, "ERROR(4): bad p2p (0x%x)\n", a2a->p2p);
    return -4;
  }

  long chunk_nbytes = a2a->chunk_nbytes;
  long quiet_period = a2a->barrier_period;
  int *perm = a2a->perm;

  if (chunk_nbytes <= 0) {
    mprint(0, 0, "ERROR(5): bad chunk_nbytes (%ld)\n", chunk_nbytes);
    return -5;
  }

  // Learn the remote displacements that apply to us
  size_t need_bytes = a2a->procs * sizeof(size_t);
  if (mpp_scratch_nbytes() < need_bytes) {
    mprint(0, 0, "ERROR(7): insufficient symmetric scratch space (%zu < %zu)\n",
           mpp_scratch_nbytes(), need_bytes);
    return -7;
  }
  size_t *tdispls = mpp_scratch_lock();

  // For puts we need the receive locs; for gets we need the source locs
  int rc = mpp_alltoall(a2a, tdispls, (use_puts ? rdispls : sdispls), sizeof(size_t));
  if (rc < 0) {
    mpp_scratch_unlock();
    return rc;
  }

  const size_t *dstoff = (use_puts ? tdispls : rdispls);
  const size_t *srcoff = (use_puts ? sdispls : tdispls);
  long quiet_countdown = quiet_period;
  bool more = true;

  for (size_t sent = 0; more; sent += chunk_nbytes) {
    more = false;

    for (int i = 0; i < a2a->procs; i++) {
      int j = perm[i];
      size_t amount = (use_puts ? scounts[j] : rcounts[j]) * unit_bytes;
      if (amount <= sent)
        continue;

      amount -= sent;
      more |= (amount > chunk_nbytes);
      amount = MIN(amount, chunk_nbytes);

      p2p_fcn((char*)dst + unit_bytes * dstoff[j] + sent,
              (char*)src + unit_bytes * srcoff[j] + sent,
              amount, j);

      // PEs do different numbers of ops, so barrier is out, but quiet is OK
      quiet_countdown--;
      if (quiet_countdown <= 0) {
        mpp_quiet();
        quiet_countdown = quiet_period;
      }
    }
  }

  // Important: mpp_scratch_unlock calls mpp_barrier(1)
  mpp_scratch_unlock();
  mprint(0, DEBUG, "end of alltoall\n");
  return 0;

#endif
}
