#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// timer detail for this module
#define _DETAIL PUT_DETAIL  // only turn on at high levels of detail
//#define _DETAIL -1  // allow to disable at compile-time

// declare these as globals:
mpp_threading_t mpp_threading;
mpp_mutex_t     mpp_mutex_arr[MPP_LOCK_NUM];


mpp_threading_t *mpp_init_null (int ignored)
{
  static mpp_threading_t t;

  // scalars
  t.safe                     = false;  // not thread-safe
  t.level                    = MPP_THREAD_SINGLE;
  // pointers to functions:
  t.create_lock              = NULL;
  t.destroy_lock             = NULL;
  t.lock                     = NULL;
  t.unlock                   = NULL;
  t.tid                      = NULL;
  // optional worker control functions / arguments
  t.worker_ctl               = NULL;
  t.worker_init              = 0;
  t.worker_accum             = 0;
  t.worker_accum_all_modules = 0;
  t.worker_fin               = 0;

  return &t;
}

// experimental code for checking level at runtime
// to set call with set_level >= 0
// else it just returns the level

int mpp_thread_level_ctl (int set_level)
{
  static int level = MPP_THREAD_SERIALIZED;

  if (set_level >= 0) {
    level = set_level;
  }
  return level;
}

int mpp_thread_get_level (void)
{
  return mpp_thread_level_ctl(-1);
}

long mpp_tid (void)
{
  if (NULL == mpp_threading.tid)
    return -1;  // not available

  return mpp_threading.tid();
}

// Takes care of control functions of worker threads for:
//   (1) shmem thread registration and (2) actimer operations.
// _Only_ applies to worker threads, not the main thread.

void mpp_thread_ctl (ulong ops)
{
  // main thread should never perform these operations
  // can detect it since tm_main_thread_all only runs on the main thread
  if (actimer_inquire(tm_main_thread_all) == ACTIMER_RUNNING) {
    mprint(MY_PROC, 0, "WARNING: mpp_thread_ctl called from main thread\n");
    return;
  }

  if (ops & MPP_OP_ACTIMER_INITIALIZE) {
    actimer_initialize(tm_n_timers, NULL);
  }

#if 0
  // old way for detecting main thread
  // for old actimer this must be called after actimer_initialize due to 
  // the way subtletly was frozen...
  {
    // ...we can detect by seeing if time_all has ever run
    uint64_t valid_mask = 0x0;

    valid_mask = actimer_get_data(false, NULL, NULL);
    if (valid_mask & (0x1uL << tm_main_thread_all)) {
      mprint(MY_PROC, 0, "WARNING: mpp_thread_ctl called from main thread [OLD]\n");
      return;
    }
  }
#endif
  
  if (ops & MPP_OP_THREAD_REGISTER) {
#if   HAVE_SHMEMX_THREAD_REGISTER
    shmemx_thread_register();  // extension for now, prefer this name
#elif HAVE_SHMEM_THREAD_REGISTER
    shmem_thread_register();
#endif
  }
  
  if (ops & MPP_OP_THREAD_UNREGISTER) {
#if   HAVE_SHMEMX_THREAD_UNREGISTER
    shmemx_thread_unregister();  // extension for now, prefer this name
#elif HAVE_SHMEM_THREAD_UNREGISTER
    shmem_thread_unregister();
#endif
  }

  if (ops & MPP_OP_ACTIMER_START) {
    // an overall timer for this worker:
    actimer_start(tm_worker_all, 0);
  }

  if (ops & MPP_OP_ACTIMER_STOP) {
    // stop overall timer for this worker
    actimer_stop(tm_worker_all, 0, 0);
  }

  if (ops & MPP_OP_ACTIMER_ACCUM) {
    mpp_actimer_accumulate();
  }

  if (ops & MPP_OP_ACTIMER_ACCUM_ALL_MODULES) {
    mpp_actimer_accumulate_all_modules();
  }
}

void mpp_actimer_accumulate (void)
{
  // grabs this thread's timing data (only from mpp_util module)
  // and accumulates it into process-wide totals
  //
  // resets timing and work information for calling thread in this module
  actimer_accumulate();
}

void mpp_actimer_accumulate_all_modules (void)
{
  // causes this thread's timing data to be accumulated into process-wide totals
  // for every module.  This is useful if one plans to call actimer_summarize.
  //
  // resets timing and work information for calling thread in every module
  actimer_accumulate_all_modules();
} 

// private functions for handling internal locks in the library:

void mpp_lock (enum mpp_lock_e index)
{
  if (NULL == mpp_threading.lock)
    // running without thread-safety
    return;

  if (_DETAIL >= 0)  actimer_start(tm_lock, _DETAIL);
  mpp_threading.lock(mpp_mutex_arr[index]);
  if (_DETAIL >= 0)  actimer_stop( tm_lock, _DETAIL, 1);
}

void mpp_unlock (enum mpp_lock_e index)
{
  if (NULL == mpp_threading.unlock)
    // running without thread-safety
    return;

  // unlock should always be cheap, so let's not add the overhead
  //if (_DETAIL >= 0)  actimer_start(tm_unlock, _DETAIL);
  mpp_threading.unlock(mpp_mutex_arr[index]); 
  //if (_DETAIL >= 0)  actimer_stop( tm_unlock, _DETAIL, 1);
}
