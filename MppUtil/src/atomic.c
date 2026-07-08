#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"


// timer detail for this module (experimental, watch the overhead)
#define _DETAIL ATOMIC_DETAIL

// for now we use locks with SHMEM atomics
// probably this isn't needed with future thread-safe SHMEM
//
// Note: for SHMEM we have to convert to absolute PE numbers...

// use 'info', gcc, C extensions, Extensions to the C Language Family, atomic builtins
// for info on gcc builtins for atomics within a process
// e.g. TYPE __sync_fetch_and_add (TYPE *ptr, TYPE value)
//      TYPE __sync_val_compare_and_swap (TYPE *ptr, TYPE oldval TYPE newval)
// TODO: switch to c11 atomics

#defcases (TYPE,IS_INTEGRAL) = (int,1),(long,1),(float,0),(double,0)

// swap, fetch, and set support a larger set of "extended types"

// swaps
TYPE mpp_##TYPE##_swap (TYPE *dst, TYPE val, int pe)
{
  TYPE ret;
  mpp_profile_t sample = mpp_profile_new_detail(ATOMIC_DETAIL);

#if MPP_USE_SHMEM
  const int abs_rem_pe = mpp_rel_to_abs_proc(MPP_COMM_CURR, pe);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  actimer_start(tm_atomic, _DETAIL);
#if SHMEM_VERSION >= SHMEM_SPEC(1,4)
  ret = shmem_atomic_swap(dst, val, abs_rem_pe);
#else
  ret = shmem_##TYPE##_swap(dst, val, abs_rem_pe);
#endif
  actimer_stop(tm_atomic, _DETAIL, 1);
  unsafecomms_unlock(MPP_LOCK_ATOMIC);
  
#else
  if (MY_PROC == pe) {
#  if defined(__GNUC__) && IS_INTEGRAL
    ret = __sync_lock_test_and_set(dst, val);
    
#  else
    // non-shmem and non-GNU must always lock
    mpp_lock(  MPP_LOCK_ATOMIC);
    ret  = *dst;
    *dst = val;
    mpp_unlock(MPP_LOCK_ATOMIC);
    
#  endif
  }
  else {
    mprint(SELF, 0, "called with pe(%d) != MY_PROC(%ld)\n", pe, MY_PROC);
    mpp_exit(1);
  }
#endif

  mpp_profile_stop(&sample, PROF_OP_A_SWAP, pe, (uint64_t) dst);
  return ret;
}

// fetch 
TYPE mpp_##TYPE##_fetch (TYPE *dst, int pe)
{
  TYPE ret;
  mpp_profile_t sample = mpp_profile_new_detail(ATOMIC_DETAIL);

#if MPP_USE_SHMEM
  const int abs_rem_pe = mpp_rel_to_abs_proc(MPP_COMM_CURR, pe);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  actimer_start(tm_atomic, _DETAIL);
#if SHMEM_VERSION >= SHMEM_SPEC(1,4)
  ret = shmem_atomic_fetch(dst, abs_rem_pe);
#elif SHMEM_VERSION >= SHMEM_SPEC(1,3)
  ret = shmem_##TYPE##_fetch(dst, abs_rem_pe);
#else
#if IS_INTEGRAL
  ret = shmem_##TYPE##_fadd(dst, 0, abs_rem_pe);
#else
  // better than nothing?
  shmem_##TYPE##_get(&ret, dst, 1, abs_rem_pe);
#endif
#endif
  actimer_stop(tm_atomic, _DETAIL, 1);
  unsafecomms_unlock(MPP_LOCK_ATOMIC);
  
#else
  if (MY_PROC == pe) {
#  if defined(__GNUC__) && IS_INTEGRAL
    // Is there a better way than atomic add of zero?
    ret = __sync_fetch_and_add(dst, 0);  
    
#  else
    // non-shmem and non-GNU must always lock
    mpp_lock(  MPP_LOCK_ATOMIC);
    ret  = *dst;
    mpp_unlock(MPP_LOCK_ATOMIC);
    
#  endif
  }
  else {
    mprint(SELF, 0, "called with pe(%d) != MY_PROC(%ld)\n", pe, MY_PROC);
    mpp_exit(1);
  }
#endif

  mpp_profile_stop(&sample, PROF_OP_A_FETCH, pe, (uint64_t) dst);
  return ret;
}

// set
void mpp_##TYPE##_set (TYPE *dst, TYPE val, int pe)
{
  mpp_profile_t sample = mpp_profile_new_detail(ATOMIC_DETAIL);

#if MPP_USE_SHMEM
  const int abs_rem_pe = mpp_rel_to_abs_proc(MPP_COMM_CURR, pe);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  actimer_start(tm_atomic, _DETAIL);
#if SHMEM_VERSION >= SHMEM_SPEC(1,4)
  shmem_atomic_set(dst, val, abs_rem_pe);
#else
  // swap and drop result
  shmem_##TYPE##_swap(dst, val, abs_rem_pe);
#endif
  actimer_stop(tm_atomic, _DETAIL, 1);
  unsafecomms_unlock(MPP_LOCK_ATOMIC);
  
#else
  if (MY_PROC == pe) {
#  if defined(__GNUC__) && IS_INTEGRAL
    __sync_lock_test_and_set(dst, val);
    
#  else
    // non-shmem and non-GNU must always lock
    mpp_lock(  MPP_LOCK_ATOMIC);
    *dst = val;
    mpp_unlock(MPP_LOCK_ATOMIC);
    
#  endif
  }
  else {
    mprint(SELF, 0, "called with pe(%d) != MY_PROC(%ld)\n", pe, MY_PROC);
    mpp_exit(1);
  }
#endif

  mpp_profile_stop(&sample, PROF_OP_A_SET, pe, (uint64_t) dst);
}
#endcases  // End: int,long,float,double

#defcases TYPE = int,long

// fadd, add, and cswap support just basic types; No support currently for long long

// fetching adds
TYPE mpp_##TYPE##_fadd (TYPE *dst, TYPE val, int pe)
{
  TYPE ret = 0;
  mpp_profile_t sample = mpp_profile_new_detail(ATOMIC_DETAIL);

#if MPP_USE_SHMEM
  const int abs_rem_pe = mpp_rel_to_abs_proc(MPP_COMM_CURR, pe);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  actimer_start(tm_atomic, _DETAIL);
#if SHMEM_VERSION >= SHMEM_SPEC(1,4)
  ret = shmem_atomic_fetch_add(dst, val, abs_rem_pe);
#else
  ret = shmem_##TYPE##_fadd(dst, val, abs_rem_pe);
#endif
  actimer_stop(tm_atomic, _DETAIL, 1);
  unsafecomms_unlock(  MPP_LOCK_ATOMIC);
  
#else
  if (MY_PROC == pe) {
#  if defined(__GNUC__)
    ret = __sync_fetch_and_add(dst, val);
    
#  else
    // non-shmem and non-GNU must always lock
    mpp_lock(  MPP_LOCK_ATOMIC);
    ret   = *dst;
    *dst += val;
    mpp_unlock(MPP_LOCK_ATOMIC);
    
#  endif
  }
  else {
    mprint(SELF, 0, "called with pe(%d) != MY_PROC(%ld)\n", pe, MY_PROC);
    mpp_exit(1);
  }
#endif

  mpp_profile_stop(&sample, PROF_OP_A_FADD, pe, (uint64_t) dst);
  return ret;
}

// non-fetching adds
void mpp_##TYPE##_add (TYPE *dst, TYPE val, int pe)
{
  mpp_profile_t sample = mpp_profile_new_detail(ATOMIC_DETAIL);

#if MPP_USE_SHMEM
  const int abs_rem_pe = mpp_rel_to_abs_proc(MPP_COMM_CURR, pe);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  actimer_start(tm_atomic, _DETAIL);
#if SHMEM_VERSION >= SHMEM_SPEC(1,4)
  shmem_atomic_add(dst, val, abs_rem_pe);
#else
  shmem_##TYPE##_add(dst, val, abs_rem_pe);
#endif
  actimer_stop(tm_atomic, _DETAIL, 1);
  unsafecomms_unlock(  MPP_LOCK_ATOMIC);
  
#else
  if (MY_PROC == pe) {
#  if defined(__GNUC__)
    __sync_fetch_and_add(dst, val);
    
#  else
    // non-shmem and non-GNU must always lock
    mpp_lock(  MPP_LOCK_ATOMIC);
    *dst += val;
    mpp_unlock(MPP_LOCK_ATOMIC);
    
#  endif
  }
  else {
    mprint(SELF, 0, "called with pe(%d) != MY_PROC(%ld)\n", pe, MY_PROC);
    mpp_exit(1);
  }
#endif

  mpp_profile_stop(&sample, PROF_OP_A_ADD, pe, (uint64_t) dst);
}

// conditional swaps
TYPE mpp_##TYPE##_cswap (TYPE *dst, TYPE cond, TYPE val, int pe)

{
  TYPE ret;
  mpp_profile_t sample = mpp_profile_new_detail(ATOMIC_DETAIL);

#if MPP_USE_SHMEM
  const int abs_rem_pe = mpp_rel_to_abs_proc(MPP_COMM_CURR, pe);

  unsafecomms_lock(  MPP_LOCK_ATOMIC);
  actimer_start(tm_atomic, _DETAIL);
#if SHMEM_VERSION >= SHMEM_SPEC(1,4)
  ret = shmem_atomic_compare_swap(dst, cond, val, abs_rem_pe);
#else
  ret = shmem_##TYPE##_cswap(dst, cond, val, abs_rem_pe);
#endif
  actimer_stop(tm_atomic, _DETAIL, 1);
  unsafecomms_unlock(  MPP_LOCK_ATOMIC);
  
#else
  if (MY_PROC == pe) {
#  if defined(__GNUC__)
    ret = __sync_val_compare_and_swap(dst, cond, val);
    
#  else
    // non-shmem and non-GNU must always lock
    mpp_lock(  MPP_LOCK_ATOMIC);
    ret = *dst;
    if (cond == ret)
      *dst = val;
    mpp_unlock(MPP_LOCK_ATOMIC);
    
#  endif
  }
  else {
    mprint(SELF, 0, "called with pe(%d) != MY_PROC(%ld)\n", pe, MY_PROC);
    mpp_exit(1);
  }
#endif

  mpp_profile_stop(&sample, PROF_OP_A_CSWAP, pe, (uint64_t) dst);
  return ret;
}
#endcases  // End: int, long
