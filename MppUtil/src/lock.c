#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// these routines only provide functionality on machines with Shmem locks
// they provide inter-PE locks
// on uniprocessor they are no-ops since there is just one PE
// if you want locks within a PE, use the functions provided by your chosen threading library

// these use the same internal mutex as atomics, as some Shmem implementations
// are not thread safe when using an atomic and lock at the same time

void mpp_clear_pe_lock (long *pe_lock)
{
#if   defined(MPP_NO_MIMD)  // uniprocessor

#elif defined(MPP_SHMEM_LOCK)
  if (NULL == pe_lock)
    // NULL means use the one provided along with each communicator
    pe_lock = &(MPP_COMM_CURR.internal->pe_lock);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  shmem_clear_lock(pe_lock);
  unsafecomms_unlock(MPP_LOCK_ATOMIC);

#else
  mprint(MY_PROC, 0, "locks not available\n");
  mpp_exit(1);
#endif
}

void mpp_set_pe_lock (long *pe_lock)
{
#if   defined(MPP_NO_MIMD)  // uniprocessor

#elif defined(MPP_SHMEM_LOCK)
  if (NULL == pe_lock)
    // NULL means use the one provided along with each communicator
    pe_lock = &(MPP_COMM_CURR.internal->pe_lock);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  shmem_set_lock(pe_lock);
  unsafecomms_unlock(MPP_LOCK_ATOMIC);

#else
  mprint(MY_PROC, 0, "locks not available\n");
  mpp_exit(1);
#endif
}

int mpp_test_pe_lock (long *pe_lock)
{
  int ret=0;

#if   defined(MPP_NO_MIMD)  // uniprocessor
  ret = 0;  // 0->we got the lock

#elif defined(MPP_SHMEM_LOCK)
  if (NULL == pe_lock)
    // NULL means use the one provided along with each communicator
    pe_lock = &(MPP_COMM_CURR.internal->pe_lock);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  ret = shmem_test_lock(pe_lock);
  unsafecomms_unlock(MPP_LOCK_ATOMIC);

#else
  mprint(MY_PROC, 0, "locks not available\n");
  mpp_exit(1);
#endif

  return ret;
}
