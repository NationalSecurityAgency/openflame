#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG -1  // if >=0, do mprint at verbosity==DEBUG

//
// Section 1: internal macros for implementing get and put
//

#if MPP_USE_SHMEM

// Note on actimer and detail: current overhead if suppressed by detail is 5-10 ns.
// If we ever decided this was too high then we could only time transfers
// which exceed some minimum number of bytes.

// Define get and put almost identically, differing in the order of shmemcall and mprint

#define _mpp_put(dst, src, count, pe, bytes_per_item, _shmemcall, lastarg) \
{                                                                       \
  mpp_profile_t sample = mpp_profile_new_detail(PUT_DETAIL);            \
  /* must convert to absolute pe */                                     \
  int abs_rem_pe = mpp_rel_to_abs_proc(MPP_COMM_CURR, pe);              \
                                                                        \
  if (DEBUG >= 0)                                                       \
    mprint(MY_PROC, DEBUG, "id %ld  count %4ld put to %4d (abs %4d)  byte[0] %02x\n", \
           mpp_comm_id(MPP_COMM_CURR), count, pe, abs_rem_pe, ((char *)src)[0]); \
  unsafecomms_lock(  MPP_LOCK_GETPUT);                                  \
  actimer_start(tm_put, PUT_DETAIL);                                    \
  _shmemcall(dst, src, count, abs_rem_pe lastarg);                     \
  actimer_stop(tm_put, PUT_DETAIL, count*bytes_per_item);               \
  unsafecomms_unlock(  MPP_LOCK_GETPUT);                                \
  mpp_profile_stop(&sample, PROF_OP_PUT, pe, count*bytes_per_item);     \
}

#define _mpp_get(dst, src, count, pe, bytes_per_item, _shmemcall, lastarg) \
{                                                                       \
  mpp_profile_t sample = mpp_profile_new_detail(GET_DETAIL);            \
  /* must convert to absolute pe */                                     \
  int abs_rem_pe = mpp_rel_to_abs_proc(MPP_COMM_CURR, pe);              \
                                                                        \
  unsafecomms_lock(  MPP_LOCK_GETPUT);                                  \
  actimer_start(tm_get, GET_DETAIL);                                    \
  _shmemcall(dst, src, count, abs_rem_pe lastarg);                     \
  actimer_stop(tm_get, GET_DETAIL, count*bytes_per_item);               \
  unsafecomms_unlock(  MPP_LOCK_GETPUT);                                \
  if (DEBUG >= 0)                                                       \
    mprint(MY_PROC, DEBUG, "id %ld  count %4ld get from %4d (abs %4d)  byte[0] %02x\n", \
           mpp_comm_id(MPP_COMM_CURR), count, pe, abs_rem_pe, ((char *)dst)[0]); \
  mpp_profile_stop(&sample, PROF_OP_GET, pe, count*bytes_per_item);     \
}

#else  // ndef MPP_USE_SHMEM

#defcases OPERATION = put, get

// local work is the same for put or get
#define _mpp_##OPERATION##(dst, src, count, pe, bytes_per_item, _shmemcall, lastarg) \
{                                                                       \
  if (count > 0 && pe != MY_PROC) {                                     \
    mprint(MY_PROC, 0, "ERROR: SHMEM disabled so cannot OPERATION to PE %d\n", pe); \
    mpp_exit(1);                                                        \
  }                                                                     \
  if (dst != src)                                                       \
    /* do a local copy (get and put are equivalent here) */             \
    memcpy(dst, src, count*bytes_per_item);                             \
}

#endcases  // End: put, get

#endif  // End: def / ndef MPP_USE_SHMEM

//
// Section 2: public functions to implement our many get/put/nb variations via the macros
//

#defcases OPERATION = put, get

// 2a: our public blocking calls:
//

#  defcases (NAME, BYTES_PER) = (32, 4), (64, 8), (128, 16), (mem, 1)

// select the appropriate SHMEM call
#define SHMEMCALL shmem_##OPERATION####NAME##
void mpp_##OPERATION####NAME## (void *dst, const void *src, size_t count, int pe)
{
  _mpp_##OPERATION##(dst, src, count, pe, BYTES_PER, SHMEMCALL, );
}
#undef SHMEMCALL

#  endcases  // End: NAME, BYTES_PER

// 2b: our public non-blocking calls
//      will fall back to blocking if necessary

#  defcases (NAME, BYTES_PER) = (32, 4), (64, 8), (128, 16), (mem, 1)

// select the appropriate SHMEM call and deal with SHMEM_LASTARG
// since non-blocking SHMEM requires the transfer handle argument and we want the option for
// mpp_utilV4 to make use of that argument, we have to keep track of the last argument of
// both the shmem calls and the mpp_utilV4 calls
#if   HAVE_SHMEM_NBI
#define SHMEMCALL shmem_##OPERATION####NAME##_nbi
#define SHMEM_LASTARG
#elif HAVE_SHMEM_NB
#define SHMEMCALL shmem_##OPERATION####NAME##_nb
#define SHMEM_LASTARG , NULL
#else  // fallback to blocking:
#define SHMEMCALL shmem_##OPERATION####NAME##
#define SHMEM_LASTARG
#endif
void mpp_##OPERATION####NAME##_nb (void *dst, const void *src, size_t count, int pe)
{
  _mpp_##OPERATION##(dst, src, count, pe, BYTES_PER, SHMEMCALL, SHMEM_LASTARG);
}
#undef SHMEMCALL
#undef SHMEM_LASTARG

#  endcases  // End: NAME, BYTES_PER

#endcases  // End: OPERATION = put, get
