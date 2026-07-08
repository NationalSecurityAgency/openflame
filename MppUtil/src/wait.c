#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// mpp*test

#defcases TYPE = int, long
#defcases (OP, OPCODE, CMP) =                           \
  (eq, SHMEM_CMP_EQ, ==), (ne, SHMEM_CMP_NE, !=),       \
  (gt, SHMEM_CMP_GT,  >), (ge, SHMEM_CMP_GE, >=),       \
  (lt, SHMEM_CMP_LT,  <), (le, SHMEM_CMP_LE, <=)

bool
mpp_##TYPE##_test_##OP## (TYPE *var, TYPE value)
{
  bool ret = false;
  mpp_profile_t sample = mpp_profile_new();
  
#if MPP_USE_SHMEM && SHMEM_VERSION >= SHMEM_SPEC(1,4)
  ret = shmem_##TYPE##_test(var, OPCODE, value);
#else
  const TYPE fetch = mpp_##TYPE##_fetch(var, MY_PROC);
  ret = fetch CMP value;
#endif

  mpp_profile_stop(&sample, PROF_OP_TEST, -1, value);
  return ret;
}

#endcases  // OP, OPCODE, CMP
#endcases  // int, long

// mpp*wait

#defcases TYPE = int, long
#defcases (OP, OPCODE, CMP) =                           \
  (eq, SHMEM_CMP_EQ, ==), (ne, SHMEM_CMP_NE, !=),       \
  (gt, SHMEM_CMP_GT,  >), (ge, SHMEM_CMP_GE, >=),       \
  (lt, SHMEM_CMP_LT,  <), (le, SHMEM_CMP_LE, <=)

void
mpp_##TYPE##_wait_##OP## (TYPE *var, TYPE value)
{
  mpp_profile_t sample = mpp_profile_new();
  
#if MPP_USE_SHMEM
  shmem_##TYPE##_wait_until(var, OPCODE, value);
#else
  while (1) {
    const TYPE fetch = mpp_##TYPE##_fetch(var, MY_PROC);
    if (fetch CMP value)
      break;
  }
#endif

  mpp_profile_stop(&sample, PROF_OP_WAIT, -1, value);
}

#endcases  // OP, OPCODE, CMP
#endcases  // int, long

// keep old names too (used to only support type 'long'):

#defcases OP = eq, ne, gt, ge, lt, le
bool
mpp_test_##OP## (long *var, long value)
{
  return mpp_long_test_##OP##(var, value);
}
#endcases  

#defcases OP = eq, ne, gt, ge, lt, le
void
mpp_wait_##OP## (long *var, long value)
{
  mpp_long_wait_##OP##(var, value);
}
#endcases  
