#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG 5    // debug verbosity, 0=max

// global scope:
mpp_comm_t mpp_comm_stack[MPP_MAX_COMM_STACK];
int mpp_comm_idx = -1;  // index for top of stack (-1 -> empty)
mpp_comm_t MPP_COMM_WORLD;
mpp_comm_t MPP_COMM_NULL;

// file scope:
static
mpp_comm_internal_t mpp_comm_internal[MPP_MAX_COMM_INTERNAL];

#ifdef SHMEM_SYNC_VALUE
static void
do_sync_init (long p[], long count)
{
  for (int i = 0; i < count; ++i)
    p[i] = SHMEM_SYNC_VALUE;
}
#endif

// Note: we made mpp_comm_data a static array because we don't want to have to call shmalloc().
// In particular it's a problem since shmalloc() can't (currently) be called on subsets.

int
mpp_init_world (int argc, char *argv[])
{
  int my_proc = 0, procs = 1;
  // we will init this global and also push it onto the global stack of communicators
  mpp_comm_t *world = &MPP_COMM_WORLD;

  mpp_lock(MPP_LOCK_INIT_WORLD);

  // first init MPP_COMM_NULL
  memset(&MPP_COMM_NULL, 0, sizeof(MPP_COMM_NULL));

  world->start  = 0;
  world->stride = 1;
  // we are going to grab the first internal entry which we know is:
  //   (1) available (2) symmetric
  world->internal         = &mpp_comm_internal[0];
  world->internal->id     = 0;  // index of guy in internal array
  world->internal->in_use = 1;

  // now set my_proc, procs and internal state in each case
  //
#if   MPP_USE_SHMEM
  // set pe/npes
  my_proc = shmem_my_pe();
  procs   = shmem_n_pes();

  world->size  = procs;
  world->my_pe = my_proc;  // relative PE
  
  world->internal->lg_stride = 0;  // old SHMEM supports only log[2](stride)

  // shmem needs sync arrays
  do_sync_init(world->internal->sync_barrier,  SHMEM_BARRIER_SYNC_SIZE);
  do_sync_init(world->internal->sync_reduce,   SHMEM_REDUCE_SYNC_SIZE);
  do_sync_init(world->internal->sync_bcast,    SHMEM_BCAST_SYNC_SIZE);
  do_sync_init(world->internal->sync_alltoall, MPP_ALLTOALL_SYNC_SIZE);

  shmem_barrier_all();

#elif MPP_USE_MPI
  // set pe/npes
  MPI_Comm_rank(MPI_COMM_WORLD, &my_proc);
  MPI_Comm_size(MPI_COMM_WORLD, &procs  );

  world->size  = procs;
  world->my_pe = my_proc;  // relative PE
  
  world->internal->mpi_comm = MPI_COMM_WORLD;

  MPI_Barrier(MPI_COMM_WORLD);

#else  // single node
  char *val = NULL;
  
  // set pe/npes

  // check env. vars first (allow dec/oct/hex)
  if ((val = getenv("MPP_JOBID")) != NULL)  my_proc = strtol(val, NULL, 0);
  if ((val = getenv("MPP_NJOBS")) != NULL)  procs   = strtol(val, NULL, 0);
  
  // then check cmd line args (allow dec/oct/hex)
  for (int i = 1; i < argc; ++i) {
    if      (1 == sscanf(argv[i], "mpp_jobid=%i", &my_proc)) {
      argv[i] = MPP_PARSED;
    }
    else if (1 == sscanf(argv[i], "mpp_njobs=%i", &procs  )) {
      argv[i] = MPP_PARSED;
    }
    else if ((i+1) < argc) {
      if      ((0 == strcmp(argv[i], "-jobid")) &&
               (1 == sscanf(argv[i+1], "%i", &my_proc))) {
        ;  // backwards compatibility
      }
      else if ((0 == strcmp(argv[i], "-njobs")) &&
               (1 == sscanf(argv[i+1], "%i", &procs))) {
        ;  // backwards compatibility
      }
      else if (((0 == strcmp(argv[i],  "-mpp_jobid")) ||
                (0 == strcmp(argv[i], "--mpp_jobid"))) &&
               (1 == sscanf(argv[i+1], "%i", &my_proc))) {
        argv[i++] = MPP_PARSED;
        argv[i  ] = MPP_PARSED;
      }
      else if (((0 == strcmp(argv[i],  "-mpp_njobs")) ||
                (0 == strcmp(argv[i], "--mpp_njobs"))) &&
               (1 == sscanf(argv[i+1], "%i", &procs))) {
        argv[i++] = MPP_PARSED;
        argv[i  ] = MPP_PARSED;
      }
    }
  }

  if (procs <= 0 || my_proc < 0 || my_proc >= procs) {
    printf("ERROR: bad value for my_proc(%d) / procs (%d)\n", my_proc, procs);
    exit(1);
  }

  world->size   = procs;
  world->my_pe  = my_proc;  // relative PE
  
#endif  // End: intra-node models (SHMEM, MPI, none)

  // also push world onto stack
  int ret = mpp_comm_push(MPP_COMM_WORLD, false);
  if (0 != ret) {
    printf("ERROR: mpp_comm_push(world) failed: %d\n", ret);
    mpp_exit(1);
  }

  mpp_unlock(MPP_LOCK_INIT_WORLD);

  return ret;
}

// private routine for assigning and intializing internal communicator state
// this is the more general case compared to mpp_init_world() above
// we assume we already have the relevant lock...

static bool
mpp_comm_set_internal (mpp_comm_t *comm, bool have_lock, bool keep_lock)
{
#if (__STDC_VERSION__ >= 201100L)
  _Static_assert((8*sizeof(long)) >= MPP_MAX_COMM_INTERNAL,
                 "max communicators cannot exceed bits in a long");
#endif

  if (NULL == comm) {
    mprint(0, 0, "ERROR: called with null communicator!\n");
    mpp_exit(1);
  }

  if (!have_lock) {
    // we need the lock
    mpp_lock(MPP_LOCK_COMMS);
    have_lock = true;
  }

  // null comm means our PE is not part of the new communicator
  const bool pe_in_comm = mpp_comm_is_null(*comm) ? false : true;

  // SHMEM requires symmetric sync & work arrays
  // so we force symmetry here

  ulong my_used_mask = 0;
  for (int i = 0; i < MPP_MAX_COMM_INTERNAL; ++i) {
    if (pe_in_comm && mpp_comm_internal[i].in_use)
      my_used_mask |= 1uL << i;
  }
  ulong global_used_mask = mpp_or_long(my_used_mask);
  if (_popcnt(global_used_mask) >= MPP_MAX_COMM_INTERNAL) {
    // failed, give user some detailed info then exit
    mprint(0, 0,
           "ERROR: could not find a free symmetric workspace for new communicator\n");
    long count =
      mpp_accum_long((_popcnt(my_used_mask) >= MPP_MAX_COMM_INTERNAL) ? 1 : 0);
    if (count > 0) {
      mprint(0, 0,
             "ERROR: %ld of %ld PEs had no available communicators (leak in your app?)\n",
             count, PROCS);
    }
    else {
      mprint(0, 0,
             "ERROR: All PEs had free space, but none were in common (i.e. symmetric)\n"
             "ERROR: It seems that your app is fragmenting the communicators\n");
    }
    mpp_exit(1);
  }

  if (pe_in_comm) {
    int new_idx = _trailz(~global_used_mask);
    if (new_idx >= MPP_MAX_COMM_INTERNAL) {
      mprint(0, 0, "ERROR: internal error, new_idx %d  free_mask %016lx  max %d\n",
             new_idx, ~global_used_mask, MPP_MAX_COMM_INTERNAL);
      mpp_exit(1);
    }
    if (mpp_comm_internal[new_idx].in_use) {
      mprint(MY_PROC, 0,
             "ERROR: new_idx is %d  but comm reports in-use!!  free_mask %016lx\n",
             new_idx, ~global_used_mask);
      mpp_exit(1);
    }

    mprint(MY_PROC, DEBUG, "size %4ld  my_pe %4ld  start %4ld  stride %4ld\n",
           comm->size, comm->my_pe, comm->start, comm->stride);

    comm->internal         = &mpp_comm_internal[new_idx];
    comm->internal->id     = new_idx;  // index of guy in internal array
    comm->internal->in_use = 1;
    mprint(0, DEBUG, "new_idx is %d\n", new_idx);
  }

#if   MPP_USE_SHMEM
  if (pe_in_comm) {
    const long lg_stride = mpp_floor_log2(comm->stride);

    if ((1L << lg_stride) != comm->stride) {
      mprint(0, 0, "ERROR: stride %ld is not a power-of-2\n", comm->stride);
      mpp_exit(1);
    }
    comm->internal->lg_stride = lg_stride;

    // shmem needs sync arrays
    do_sync_init(comm->internal->sync_barrier,  SHMEM_BARRIER_SYNC_SIZE);
    do_sync_init(comm->internal->sync_reduce,   SHMEM_REDUCE_SYNC_SIZE);
    do_sync_init(comm->internal->sync_bcast,    SHMEM_BCAST_SYNC_SIZE);
    do_sync_init(comm->internal->sync_alltoall, MPP_ALLTOALL_SYNC_SIZE);
  }
  
#elif MPP_USE_MPI
  MPI_Comm new_mpi_comm = MPI_COMM_NULL;
  int ret = MPI_Comm_split(
    MPP_COMM_CURR.internal->mpi_comm,          // current communicator
    pe_in_comm ? comm->start : MPI_UNDEFINED,  // color (split by this)
    0,                                         // key (for ordering, not used)
    &new_mpi_comm);
  if (MPI_SUCCESS != ret) {
    mprint(SELF, 0, "ERROR: MPI_Comm_split returned %d\n", ret);
    mpp_exit(1);
  }
  
  if (pe_in_comm) {
    comm->internal->mpi_comm = new_mpi_comm;
  }
  else {
    // According to man page, MPI_Comm_split created a team of 1 for unused PEs.
    // We don't need these so destroy team...
    // ...but mvapich2 seems to return a null comm instead, so protect for this:
    if (MPI_COMM_NULL != new_mpi_comm) {
      MPI_Comm_free(&new_mpi_comm);
    }
    // ..and a quick check of MPI 3.0 spec says you _do_ get MPI_COMM_NULL if the
    // color is set to MPI_UNDEFINED. So above code should be safe in any case.
  }

#else  // single node
  // nothing to do...

#endif  // End: intra-node models (SHMEM, MPI, none)

  // barrier with current communicator
  mpp_barrier(1);

  if (have_lock && (!keep_lock)) {
    mpp_unlock(MPP_LOCK_COMMS);
    have_lock = false;
  }

  return have_lock;
}

// compute number of available communicators

int
mpp_comm_num_free (void)
{
  mpp_lock(MPP_LOCK_COMMS);

  int cnt = 0;
  for (int i = 0; i < MPP_MAX_COMM_INTERNAL; ++i) {
    if (0 == mpp_comm_internal[i].in_use)
      ++cnt;
  }

  mpp_unlock(MPP_LOCK_COMMS);
  return cnt;
}

// number of communicators in use

int
mpp_comm_num_in_use (void)
{
  return MPP_MAX_COMM_INTERNAL - mpp_comm_num_free();
}

// an ID that depends on the lead PE as well as the unique internal id
// from the symmetric state (mpp_comm_internal)

long
mpp_comm_id (mpp_comm_t comm)
{
  if (mpp_comm_is_null(comm))
    return -1;
  if (NULL == comm.internal)
    return -2;
  if (0 == comm.internal->in_use)
    return -3;

  long id;

  id  = mpp_rel_to_abs_proc(MPP_COMM_CURR, 0);  // lead PE
  id *= MPP_MAX_COMM_INTERNAL;
  id += comm.internal->id;  // internal id

  return id;
}

// exactly one thread per PE should make this call
// ...and this communicator better not be active on any PE

int
mpp_comm_destroy (mpp_comm_t *comm)
{
  int ret = 0;

  mpp_lock(MPP_LOCK_COMMS);

  if (NULL == comm) {
    ret = -1;
    goto END;
  }

  if (NULL == comm->internal) {
    // no internal state assigned
    ret = -2;
    goto END;
  }

  if (0 == comm->internal->in_use) {
    // not currently in-use
    ret = -3;
    goto END;
  }

  // free internal data
  //
#if   MPP_USE_SHMEM
  // nothing to do
  // Optionally, could memset() workspace

#elif MPP_USE_MPI
  // free the MPI communicator
  MPI_Comm_free(&(comm->internal->mpi_comm));

#else  // single node
  // nothing to do
  
#endif  // End: intra-node models (SHMEM, MPI, none)
  // now internal state to free
  comm->internal->in_use = 0;

  // now set to MPP_COMM_NULL (structure copy)
  *comm = MPP_COMM_NULL;

 END:
  mpp_unlock(MPP_LOCK_COMMS);
  return ret;
}

// push new communicator onto stack and make active

int
mpp_comm_push (mpp_comm_t comm, bool with_barriers)
{
  int ret = 0;

  int depth = mpp_comm_stack_depth();

  if (with_barriers && depth > 0) {
    mpp_barrier(1);  // make collective
  }

  mpp_lock(MPP_LOCK_COMMS);
  // Note: don't mprint (or call other mpp functions) while manipulating comm stack !!

  int new_idx = MAX(0, 1 + mpp_comm_idx);
  if (new_idx < 0 || new_idx >= MPP_MAX_COMM_STACK) {
    ret = -1;
    goto END;
  }

  // push new guy onto stack
  mpp_comm_idx = new_idx;
  mpp_comm_stack[mpp_comm_idx] = comm;
  ++depth;
  
 END:
  mpp_unlock(MPP_LOCK_COMMS);
  
  if (ret && depth >= MPP_MAX_COMM_STACK) {
    mprint(MY_PROC, 0,
           "WARNING: push on full stack (%d) is deprecated, will abort in future\n",
           MPP_MAX_COMM_STACK);
    // TODO: in future (by end of CY23) release mprint an ERROR then mpp_exit(1)
  }

  if (with_barriers && depth > 0) {
    mpp_barrier(1);  // make collective
  }

  return ret;
}

// pop old communicator off stack, make prior one active
// Note: this does not destroy the communicator

mpp_comm_t
mpp_comm_pop (bool with_barriers)
{
  mpp_comm_t comm = MPP_COMM_NULL;

  int depth = mpp_comm_stack_depth();

  if (1 == depth) {
    char msg[] = "WARNING: unsafe/dangerous emptying of communicator stack is deprecated!\n";
    if (with_barriers)
      mprint_all(0, "%s", msg);
    else
      mprint(MY_PROC, 0, "%s", msg);
    // TODO: in future (by end of CY23) release mprint an ERROR then mpp_exit(1)
  }

  if (with_barriers && depth > 0) {
    mpp_barrier(1);  // make collective
  }

  mpp_lock(MPP_LOCK_COMMS);
  // Note: don't mprint (or call other mpp functions) while manipulating comm stack !

  if (mpp_comm_idx >= 0 && mpp_comm_idx < MPP_MAX_COMM_STACK) {
    // grab old comm
    comm = mpp_comm_stack[mpp_comm_idx];
    // reset pointer and decrement stack
    mpp_comm_stack[mpp_comm_idx] = MPP_COMM_NULL;
    --mpp_comm_idx;
    --depth;
  }
  
  mpp_unlock(MPP_LOCK_COMMS);

  if (with_barriers && depth > 0) {
    mpp_barrier(1);  // make collective
  }

  return comm;  // return old top of stack (or MPP_COMM_NULL, if error)
}

// swap communicator at top of stack with new one and make it active
// return previously active communicator

mpp_comm_t
mpp_comm_swap (mpp_comm_t comm, bool with_barriers)
{
  mpp_comm_t old_comm = MPP_COMM_NULL;

  int depth = mpp_comm_stack_depth();

  if (with_barriers && depth > 0) {
    mpp_barrier(1);  // make collective
  }

  mpp_lock(MPP_LOCK_COMMS);
  // Note: don't mprint (or call other mpp functions) while manipulating comm stack !!
  
  if (mpp_comm_idx >= 0 && mpp_comm_idx < MPP_MAX_COMM_STACK) {
    // 1. grab old comm
    old_comm = mpp_comm_stack[mpp_comm_idx];
    // 2. swap to new comm
    mpp_comm_stack[mpp_comm_idx] = comm;
    // Note: stack depth did not change
  }
  
  mpp_unlock(MPP_LOCK_COMMS);

  if (with_barriers && depth > 0) {
    mpp_barrier(1);  // make collective
  }

  return old_comm;  // return prior communicator
}

// replace active communicator with new one

int
mpp_comm_switch (mpp_comm_t comm, bool with_barriers)
{
  if (mpp_comm_is_null(mpp_comm_swap(comm, with_barriers)))
    return -1;  // failure
  else
    return 0;   // success
}

int
mpp_comm_stack_depth (void)
{
  mpp_lock(MPP_LOCK_COMMS);
  int ret = MAX(0, 1+mpp_comm_idx);
  mpp_unlock(MPP_LOCK_COMMS);
  
  return ret;
}

bool
mpp_comm_stack_is_empty (void)
{
  if (0 == mpp_comm_stack_depth())
    return true;
  else
    return false;
}

bool
mpp_comm_stack_is_full (void)
{
  if (mpp_comm_stack_depth() >= MPP_MAX_COMM_STACK)
    return true;
  else
    return false;
}

bool
mpp_comm_is_equal (mpp_comm_t a, mpp_comm_t b)
{
  if (a.size   != b.size)    return false;
  if (a.start  != b.start)   return false;
  if (a.stride != b.stride)  return false;

  return true;  // logically equivalent
}

bool
mpp_comm_is_world (mpp_comm_t comm)
{
  return mpp_comm_is_equal(comm, MPP_COMM_WORLD);
}

bool
mpp_comm_is_null (mpp_comm_t comm)
{
  return mpp_comm_is_equal(comm, MPP_COMM_NULL);
}

// all these routines are collectives with respect to the current active communicator

// create a communicator which splits the current one into contiguous pieces of size x

int
mpp_comm_split (long x, mpp_comm_t *comm)
{
  return mpp_comm_split2D(x, comm, NULL);
}

// split the current communicator into rows of size x
// return row and column communicators

int
mpp_comm_split2D (long x, mpp_comm_t *commX, mpp_comm_t *commY)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  int  ret        = 0;
  bool have_lock  = false;
  mpp_comm_t curr = MPP_COMM_CURR;

  mprint(0, DEBUG, "DEBUG: entering routine  x %ld  PROCS %ld\n", x, PROCS);

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    // Note: future checks could include that if commX NULL on any PE, then null on all PEs
    //       and same for commY
    mpp_debug_check(__func__, "%ld", x);
  }

  if (x <= 0) {
    mprint(0, 0, "ERROR: x split (%ld) must be positive\n", x);
    ret = -1;
    goto END;
  }

  if (x > PROCS) {
    mprint(0, DEBUG, "DEBUG: reducing x %ld to PROCS (%ld)\n", x, PROCS);
    x = PROCS;
  }

  // we must convert from linear to x,y coordinates

  long q    = PROCS / x;
  long r    = PROCS - q * x;

  long my_q = MY_PROC / x;
  long my_r = MY_PROC - my_q * x;

  mpp_barrier(1);  // this is a collective (probably redundant due to barriers in *set_internal)

  mpp_lock(MPP_LOCK_COMMS);
  have_lock = true;

  if (NULL != commX) {
    commX->size   = (MY_PROC < (q*x)) ? x : r;  // X size
    commX->my_pe  = my_r;                       // X coordinate
    commX->stride = curr.stride;                // stride remains the same for X
    // 
    commX->start  = curr.start + curr.stride * (my_q*x);
    // handle special case for 1 PE subgroup
    if (1 == commX->size)
      commX->stride = 1;
    // now take care of implementation-specific state:
    have_lock = mpp_comm_set_internal(commX, have_lock, true);  // keep lock
  }

  if (NULL != commY) {
    //printf("MY_PROC %ld  q %ld  r %ld  my_q %ld  my_r %ld\n", MY_PROC, q, r, my_q, my_r);
    commY->size   = (my_r < r) ? (q+1) : q;     // Y size
    commY->my_pe  = my_q;                       // Y coordinate
    commY->stride = curr.stride * x;            // Y stride
    //
    commY->start  = curr.start + curr.stride * my_r;
    // handle special case for 1 PE subgroup
    if (1 == commY->size)
      commY->stride = 1;
    // now take care of implementation-specific state:
    have_lock = mpp_comm_set_internal(commY, have_lock, true);  // keep lock
  }

 END:
  if (have_lock) {
    mpp_unlock(MPP_LOCK_COMMS);
    have_lock = false;
  }

  return ret;
}

int
mpp_comm_split3D (long x, long y, mpp_comm_t *commX, mpp_comm_t *commY, mpp_comm_t *commZ)
{
  int  ret      = 0;
  bool must_pop = false;

  mpp_comm_t commYZ = MPP_COMM_NULL;

  mprint(0, DEBUG, "entering routine  x %ld  y %ld  PROCS %ld\n", x, y, PROCS);

  if (x <= 0) {
    mprint(0, 0, "ERROR: x split (%ld) must be positive\n", x);
    ret = -1;
    goto END;
  }
  if (y <= 0) {
    mprint(0, 0, "ERROR: y split (%ld) must be positive\n", y);
    ret = -2;
    goto END;
  }

  if (PROCS < (x * y)) {
    mprint(0, 0, "ERROR: PROCS (%ld) < x split (%ld) * y split (%ld)\n", PROCS, x, y);
    ret = -3;
    goto END;
  }

  // 1. split into x and yz
  //
  ret = mpp_comm_split2D(x, commX, &commYZ);
  if (ret) {
    mprint(0, 0, "ERROR: failed in first split\n");
    goto END;
  }

  // 2. push yz
  //
  mpp_comm_push(commYZ, false);  // no comms in flight, so no extra barriers needed
  must_pop = true;  // we'll need to pop to return to original state

  // 3. split into y and z
  //
  ret = mpp_comm_split2D(y, commY, commZ);
  if (ret) {
    mprint(0, 0, "ERROR: failed in second split\n");
    goto END;
  }
  
 END:
  // 4. pop
  //
  if (must_pop) {
    mpp_comm_pop(false);  // no comms in flight, so no extra barriers needed
    must_pop = false;
  }

  // 5. destroy yz
  if (!mpp_comm_is_null(commYZ)) {
    mpp_comm_destroy(&commYZ);
  }

  return ret;
}

// split the current communicator into a single team specified by the
// arithmetic sequence [start, start+1*stride, start+2*stride, ...]
// containing a total of size PEs.  These numbers are offsets into the
// current communicator.  PEs not in the new team get MPP_COMM_NULL back.

int
mpp_comm_split_strided (long start, long stride, long size, mpp_comm_t *comm)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  int  ret        = 0;
  bool have_lock  = false;
  mpp_comm_t curr = MPP_COMM_CURR;

  mprint(0, DEBUG, "DEBUG: entering routine  st %ld sd %ld sz %ld  PROCS %ld\n",
         start, stride, size, PROCS);

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%ld %ld %ld", start, stride, size);
  }

  if (start < 0 || stride < 1 || size < 1) {
    mprint(0, 0, "ERROR: invalid team - st %ld sd %ld sz %ld\n", start, stride, size);
    ret = -1;
    goto END;
  }
  if (1 == size) {
    stride = 1;  // for size 1 it's cleanest to force stride=1 (since any stride works)
  }
  const long end = start + stride*(size-1); // last PE in new comm
  if (end >= PROCS) {
    mprint(0, 0, "ERROR: invalid team - st %ld sd %ld sz %ld ; last PE (%ld) out-of-range\n",
           start, stride, size, end);
    ret = -2;
    goto END;
  }

  bool pe_in_comm = false;
  if (start <= MY_PROC && MY_PROC <= end) {
    if (1 == stride || 1 == size || 0 == ((MY_PROC - start) % stride)) {
      pe_in_comm = true;
    }
  }

  mpp_barrier(1);  // this is a collective (probably redundant due to barriers in *set_internal)

  mpp_lock(MPP_LOCK_COMMS);
  have_lock = true;
  
  if (NULL != comm) {
    if (pe_in_comm) {
      comm->size   = size;
      comm->my_pe  = (MY_PROC - start) / stride;        // our relative index in new comm
      comm->stride = curr.stride * stride;              // new absolute stride
      comm->start  = curr.start + start * curr.stride;  // new absolute start
      mpp_assert(0 <= comm->my_pe && comm->my_pe < comm->size); // TODO: safe/wise to call here?
    }
    else {
      // PEs not in new comm get a NULL one
      *comm = MPP_COMM_NULL; // struct copy
    }

    // now take care of implementation-specific state:
    have_lock = mpp_comm_set_internal(comm, have_lock, false);  // release lock
  }

 END:
  if (have_lock) {
    mpp_unlock(MPP_LOCK_COMMS);
    have_lock = false;
  }

  return ret;
}
