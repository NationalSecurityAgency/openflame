#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG 5    // debug verbosity, 0=max

#define NULL_ID 0x5555555555555555uL  // we pick a particular 64-bit value to mean "not set"

// hash filename, line number, and (symmetric) internal communicator state

static MPP4_NOWARN
ulong make_id (const char *file, long line, void *symm_addr)
{
  ulong ret = mpp_hash_format("%s%lx%p", file, line, symm_addr);

  // avoid NULL value
  if (NULL_ID == ret)
    ret = ~ret;

  return ret;
}

static
int debug_barrier_fcn (mpp_comm_t comm, const char *file, long line)
{
#if defined(MPP_USE_SHMEM) || defined(MPP_USE_MPI)
  static volatile ulong prev_id;  // static so prev_pe can put to this location
  static volatile ulong next_id;  // static so next_pe can put to this location
  prev_id = NULL_ID;
  next_id = NULL_ID;

  // make sure that everyone in the communicator is here, and that
  // prev_id and next_id are reset before doing any puts
  mpp_barrier_fcn(comm, 0, __FILE__, __LINE__);  // barrier, debug OFF

  // the internal communicator state is supposed to be symmetric
  void *symm_addr = comm.internal;
  const long my_proc = mpp_my_proc(comm);
  const long procs   = mpp_procs(comm);
  const long prev_pe = (my_proc + procs - 1) % procs;
  const long next_pe = (my_proc + 1) % procs;

  ulong my_id = make_id(file, line, symm_addr);

#if defined(MPP_USE_SHMEM)
  // my_id is the next id of the previous pe, and the previous id of the next pe
  mpp_put((long *)&next_id, (long *)&my_id, 1, prev_pe);
  mpp_put((long *)&prev_id, (long *)&my_id, 1, next_pe);

  mpp_barrier_fcn(comm, 0, __FILE__, __LINE__);  // barrier, debug OFF
#elif defined(MPP_USE_MPI)
  // my_id is the next id of the previous pe, and the previous id of the next pe
  MPI_Request send_prev;
  MPI_Request send_next;
  MPI_Isend(&my_id, 1, MPI_UNSIGNED_LONG, prev_pe, 1, comm.internal->mpi_comm, &send_prev);
  MPI_Isend(&my_id, 1, MPI_UNSIGNED_LONG, next_pe, 2, comm.internal->mpi_comm, &send_next);
  MPI_Recv((void *)&prev_id, 1, MPI_UNSIGNED_LONG, prev_pe, 2, comm.internal->mpi_comm, MPI_STATUS_IGNORE);
  MPI_Recv((void *)&next_id, 1, MPI_UNSIGNED_LONG, next_pe, 1, comm.internal->mpi_comm, MPI_STATUS_IGNORE);
  MPI_Wait(&send_next, MPI_STATUS_IGNORE);
  MPI_Wait(&send_prev, MPI_STATUS_IGNORE);
#endif

  bool success = true;
  // case 1: prev_pe did not set prev_id
  if (prev_id == NULL_ID) {
    mprint(my_proc, 0, "ERROR(1) %s @ line %ld (addr %p)\n", file, line, symm_addr);
    mprint(my_proc, 0, "exiting since prev PE %ld did not set prev_id (my_id %016lx)\n",
           mpp_rel_to_abs_proc(comm, prev_pe), my_id);
    success = false;
  }
  // case 2: prev_pe and I do not agree
  else if (prev_id != my_id) {
    mprint(my_proc, 0, "ERROR(2) %s @ line %ld (addr %p)\n", file, line, symm_addr);
    mprint(my_proc, 0, "inconsistent with prev PE %ld (IDs %016lx, %016lx)\n",
            mpp_rel_to_abs_proc(comm, prev_pe), prev_id, my_id);
    success = false;
  }
  // case 3: next_pe did not set next_id
  if (next_id == NULL_ID) {
    mprint(my_proc, 0, "ERROR(3) %s @ line %ld (addr %p)\n", file, line, symm_addr);
    mprint(my_proc, 0, "exiting since next PE %ld did not set next_id (my_id %016lx)\n",
           mpp_rel_to_abs_proc(comm, next_pe), my_id);
    success = false;
  }
  // case 4: next_pe and I do not agree
  else if (next_id != my_id) {
    mprint(my_proc, 0, "ERROR(4) %s @ line %ld (addr %p)\n", file, line, symm_addr);
    mprint(my_proc, 0, "inconsistent with next PE %ld (IDs %016lx, %016lx)\n",
            mpp_rel_to_abs_proc(comm, next_pe), next_id, my_id);
    success = false;
  }
  if (!success) {
    mpp_nanosleep(1.0e8);  // allow other procs to report
    mpp_debug_exit(my_proc);
  }

  // reset prev_id and next_id
  prev_id = NULL_ID;
  next_id = NULL_ID;
#else  // uniprocessor
  mpp_barrier_fcn(comm, 0, __FILE__, __LINE__);  // barrier, debug OFF

#endif
  
  return 0;
}

enum fuzz_op_e {
  fuzz_init, fuzz_start, fuzz_stop, fuzz_do
};

static int
barrier_fuzz_ctl (enum fuzz_op_e op, int mode, double set_delay_usecs, 
                  double set_delay_prob, uint64_t set_seed)
{
#define DEF_DELAY_PROB   0.5
#define DEF_DELAY_USECS  50.0

  static xors_t rd          = {0};
  static bool   enable      = false;
  static double delay_prob  = -1.0;  // Note: we always consume random if delay_prob >= 0.
  static double delay_usecs = -1.0;

  int ret = 0;

  switch(op) {
    case fuzz_init:
      // a single mode initially:
      // Note: no collectives can be called, even during init
      if (0 == mode) {
        // init only (no start)
        
        // delay microseconds
        delay_usecs = (set_delay_usecs > 0.) ? set_delay_usecs : DEF_DELAY_USECS;
        // delay probability
        delay_prob  = (set_delay_prob  > 0.) ? set_delay_prob  : DEF_DELAY_PROB;
        // seeding:
        rd = xors_init(set_seed, MY_PROC);

        mprint(0, 0, "init:  delay usecs %.2f  delay prob %.4f  seed 0x%016lx\n",
               delay_usecs, delay_prob, set_seed);
      }
      else {
        mprint(0, 0, "WARNING: bad mode %d -- failed to initialize\n", mode);
        ret = -1;
      }
      break;  // end: fuzz_init

    case fuzz_start:
      enable = true;
      break;

    case fuzz_stop:
      enable = false;
      break;

    case fuzz_do:
      // Note: if init, always want to consume random
      if (delay_prob > 0. && dxorspp(&rd) < delay_prob) {
        if (enable && delay_usecs > 0.) {
          //mprint(MY_PROC, 0, "sleeping for %.2f usecs\n", delay_usecs);
          mpp_nanosleep(1.0e3 * delay_usecs);
        }
      }
      break; //end : fuzz_do

    default:
      mprint(MY_PROC, 0, "ERROR: unreachable!\n");
      break;
  }

  return ret;
}

static void
barrier_fuzz_do (void)
{
  barrier_fuzz_ctl(fuzz_do, 0, 0, 0, 0);
}

void
mpp_barrier_fuzz_start (void)
{
  barrier_fuzz_ctl(fuzz_start, 0, 0, 0, 0);
}

void
mpp_barrier_fuzz_stop (void)
{
  barrier_fuzz_ctl(fuzz_stop, 0, 0, 0, 0);
}

int
mpp_barrier_fuzz_init(int mode, double delay_prob, double delay_usecs, uint64_t seed)
{
  return barrier_fuzz_ctl(fuzz_init, mode, delay_prob, delay_usecs, seed);
}

int mpp_barrier_fcn (mpp_comm_t comm, int dbflag, const char *file, long line)
{
  int ret = 0;

  if (dbflag && (MPP_DEBUG_BARRIERS & mpp_debug_get())) {
    // here we call the barrier that checks for textual alignment (runtime debug option for user)
    return debug_barrier_fcn(comm, file, line);
  }

  actimer_start(tm_barrier, BASE_DETAIL);
  mpp_profile_t sample = mpp_profile_new();

  if (mpp_comm_is_world(comm)) {
#if   MPP_USE_SHMEM
    //    mprint(0, 1, "calling shmem_barrier_all()\n");
    shmem_barrier_all();

#elif MPP_USE_MPI
    ret = MPI_Barrier(MPI_COMM_WORLD);

#endif
  }
  else {
#if   MPP_USE_SHMEM
    //    mprint(0, 1, "calling shmem_barrier()\n");
    shmem_barrier(comm.start,
                   comm.internal->lg_stride,
                   comm.size,
                   comm.internal->sync_barrier);

#elif MPP_USE_MPI
    ret = MPI_Barrier(comm.internal->mpi_comm);

#endif
  }

  // optionally we'll 'fuzz' this barrier by having some PEs nanosleep
  barrier_fuzz_do();

  mpp_profile_stop(&sample, PROF_OP_BARRIER, -1, 0);
  actimer_stop(tm_barrier, BASE_DETAIL, 1);

  return ret;
}

void mpp_quiet (void)
{
  actimer_start(tm_quiet, BASE_DETAIL);
  mpp_profile_t sample = mpp_profile_new();
  
#if MPP_USE_SHMEM
  shmem_quiet();
#endif

  mpp_profile_stop(&sample, PROF_OP_QUIET, -1, 0);
  actimer_stop(tm_quiet, BASE_DETAIL, 1);
}

void mpp_fence (void)
{
  actimer_start(tm_fence, BASE_DETAIL);
  mpp_profile_t sample = mpp_profile_new();

#if MPP_USE_SHMEM
  shmem_fence();
#endif

  mpp_profile_stop(&sample, PROF_OP_FENCE, -1, 0);
  actimer_stop(tm_fence, BASE_DETAIL, 1);
}
