#ifndef MPP_UTILV4_LOOM_H
#define MPP_UTILV4_LOOM_H

#include <mpp_utilV4.h>
#include <mpp_utilV4_pthread.h>
#include <loom.h>

//
// Helper functions follow:
//

static
void Mpp_Thread_Ctl_Loom (int main_global_id, ulong ops)
{
  if (main_global_id == loom_global_id())
    return;  // main thread does nothing
  
  mpp_thread_ctl(ops);
}
LOOMIFY_PARALLEL(, Mpp_Thread_Ctl_Loom, int, main_global_id, ulong, ops)

// we assume this is called by the main thread in the root warp:

static MPP4_NOWARN
int mpp_thread_ctl_loom (ulong ops)
{
  if (! loom_exists())
    return -1;  // problem

  int main_global_id = loom_global_id();
  loom_enqueue_parallel( loom_warp_size(),
                         LOOM_TASK(Mpp_Thread_Ctl_Loom, main_global_id, ops) );
  loom_wait();  // main thread must participate

  return 0;
}

// loom + mpp barrier function

#define Mpp_Barrier_Loom(FLAG)  Mpp_Barrier_Loom_Fcn(MPP_COMM_CURR, FLAG, __FILE__, __LINE__)

static MPP4_NOWARN
void Mpp_Barrier_Loom_Fcn (mpp_comm_t comm, int dbflag, const char *file, long line)
{
  Loom_Barrier();
  if (0 == loom_thread_id())
    mpp_barrier_fcn(comm, dbflag, file, line);
  Loom_Barrier();
}

// loom version of tid()

static long mpp_tid_loom (void)
{
  return loom_global_id();
}

//
// loom-specific init
//

static MPP4_NOWARN
mpp_threading_t *mpp_init_loom (int level, bool all_comms)
{
  static mpp_threading_t t;
 
  // let's re-use many of the pthread functions
  t = *mpp_init_pthread(level);

  // but now we have loom-specific helper functions to pass to mpp_util_init:
  t.tid = mpp_tid_loom;

  // all use the same function...
  t.worker_ctl = mpp_thread_ctl_loom;
  // ...but with different options:
  t.worker_init              = MPP_OP_ACTIMER_INITIALIZE | MPP_OP_ACTIMER_START;
  t.worker_accum             = MPP_OP_ACTIMER_ACCUM;
  t.worker_accum_all_modules = MPP_OP_ACTIMER_ACCUM_ALL_MODULES;
  t.worker_fin               = MPP_OP_ACTIMER_STOP | MPP_OP_ACTIMER_ACCUM_ALL_MODULES;
  // extra arguments for [un]registration if all threads communicate:
  // (otherwise needs to be handled directly by the user...)
  if (all_comms) {
    t.worker_init |= MPP_OP_THREAD_REGISTER;
    t.worker_fin  |= MPP_OP_THREAD_UNREGISTER;
  }

  return &t;
}

#endif  // def: MPP_UTILV4_LOOM_H
