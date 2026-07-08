#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG 5    // debug verbosity, 0=max

// TODO: write verbose wrapper functions around existing allocators
//       that add useful extra info-- e.g. mprint_all of region allocated

void *
mpp_alloc (size_t sz)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%zd", sz);
  }
  
  mpp_comm_t comm = MPP_COMM_CURR;
  if (mpp_comm_is_world(comm)) {
    void *p = NULL;

    actimer_start(tm_alloc, BASE_DETAIL);
    mpp_profile_t sample = mpp_profile_new();

#if MPP_USE_SHMEM
    p = shmem_malloc(sz);
#else
    p = malloc(sz);
#endif

    if (NULL == p)
      sz = 0;
    mpp_profile_stop(&sample, PROF_OP_ALLOC, -1, sz);
    actimer_stop(tm_alloc, BASE_DETAIL, sz);
    
    mprint(MY_PROC, DEBUG, "allocated memory region [%p, %p) of size %zd\n",
           p, (void*)((uintptr_t)p + sz), sz);

    return p;
  }

  mprint(MY_PROC, 0, "ERROR: only supported with MPP_COMM_WORLD\n");
  mpp_exit(1);
}

void *
mpp_alloc_align (size_t sz, size_t align_minimum, size_t align_requested)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%zd %zd %zd", sz, align_minimum, align_requested);
  }
  
  mpp_comm_t comm = MPP_COMM_CURR;
  if (mpp_comm_is_world(comm)) {
    void *p = NULL;

    if (0 == align_minimum)
      align_minimum = (align_requested > 0) ? MIN(64, align_requested) : 64;
  
    align_requested = MAX(align_requested, align_minimum);
  
    if (1 != _popcnt(align_minimum) || 1 != _popcnt(align_requested)) {
      mprint(0, 0, "ERROR: alignment (%zd %zd) must be a power-of-2 !!\n",
             align_minimum, align_requested);
      return p;
    }

    actimer_start(tm_alloc, BASE_DETAIL);
    mpp_profile_t sample = mpp_profile_new();
  
#if MPP_USE_SHMEM
#    if defined(CRAY_SHMEM_NUMVERSION) && (CRAY_SHMEM_NUMVERSION < 70501000)
    /*
      Cray SHMEM in MPT versions < 7.5.1 have an OpenSHMEM conformance bug
      in which the alignment and size parameters for shmem_align are reversed.
    */
    if (NULL == p)  p = shmem_align(sz, align_requested);
    if (NULL == p)  p = shmem_align(sz, align_minimum  );
#    else  // non-buggy, modern Cray:
    if (NULL == p)  p = shmem_align(align_requested, sz);
    if (NULL == p)  p = shmem_align(align_minimum,   sz);
#    endif

#else // non-Shmem uses posix_memalign:
    if (NULL == p)  p = (0 == posix_memalign(&p, align_requested, sz)) ? p : NULL;
    if (NULL == p)  p = (0 == posix_memalign(&p, align_minimum,   sz)) ? p : NULL;
#endif

    if (NULL == p)
      sz = 0;
    mpp_profile_stop(&sample, PROF_OP_ALLOC, -1, sz);
    actimer_stop(tm_alloc, BASE_DETAIL, sz);

    mprint(MY_PROC, DEBUG, "allocated memory region [%p, %p) of sizez %zd\n",
           p, (void*)((uintptr_t)p + sz), sz);

    return p;
  }

  mprint(MY_PROC, 0, "ERROR: only supported with MPP_COMM_WORLD\n");
  mpp_exit(1);
}

void *
mpp_realloc (void *addr, size_t sz)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p %zd", addr, sz);
  }

  mpp_comm_t comm = MPP_COMM_CURR;
  if (mpp_comm_is_world(comm)) {
    void *p = NULL;

    actimer_start(tm_alloc, BASE_DETAIL);
    mpp_profile_t sample = mpp_profile_new();

#if MPP_USE_SHMEM
    p = shmem_realloc(addr, sz);
#else
    p = realloc(addr, sz);
#endif

    mpp_profile_stop(&sample, PROF_OP_ALLOC, -1, sz);
    actimer_stop(tm_alloc, BASE_DETAIL, sz);

    mprint(MY_PROC, DEBUG, "allocated memory region [%p, %p) of size %zd\n",
           p, (void*)((uintptr_t)p + sz), sz);

    return p;
  }

  mprint(MY_PROC, 0, "ERROR: only supported with MPP_COMM_WORLD\n");
  mpp_exit(1);
}

// Capture the OSHMEM version to work around a bug below.
#if defined(OSHMEM_MAJOR_VERSION) && defined(OSHMEM_MINOR_VERSION) && defined(OSHMEM_RELEASE_VERSION)
#define OSHMEM_VERS (OSHMEM_MAJOR_VERSION * 10000 + OSHMEM_MINOR_VERSION * 100 + OSHMEM_RELEASE_VERSION)
#endif

void
mpp_free (void *addr)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p", addr);
  }

  mpp_comm_t comm = MPP_COMM_CURR;
  if (mpp_comm_is_world(comm)) {
#if OSHMEM_VERS > 0 && OSHMEM_VERS < 30101
    // OSHMEM < 3.1.1 fails on shmem_free(NULL); skip the call in this case.
    if (NULL == addr)
      return;
#endif

    actimer_start(tm_free, BASE_DETAIL);
    mpp_profile_t sample = mpp_profile_new();

#if MPP_USE_SHMEM
    shmem_free(addr);
#else
    free(addr);
#endif
    
    mpp_profile_stop(&sample, PROF_OP_FREE, -1, 0);
    actimer_stop(tm_free, BASE_DETAIL, 0);

    return;
  }

  mprint(MY_PROC, 0, "ERROR: only supported with MPP_COMM_WORLD\n");
  mpp_exit(1);
}

// Note: have to be careful to not doubly-wrap mpp_calloc--
//       i.e. if mpp_alloc is called, it already have profiling / actimer calls inside

void *
mpp_calloc (size_t count, size_t sz)
{
#if MPP_USE_SHMEM && (SHMEM_VERSION >= SHMEM_SPEC(1,4))
  // newer Shmem versions have shmem_calloc, so we wrap in the standard way
  
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%zd %zd", count, sz);
  }
  
  mpp_comm_t comm = MPP_COMM_CURR;
  if (mpp_comm_is_world(comm)) {
    void *p = NULL;
    
    actimer_start(tm_alloc, BASE_DETAIL);
    mpp_profile_t sample = mpp_profile_new();
    
    p = shmem_calloc(count, sz);
    if (NULL == p)
      sz = 0;
    mpp_profile_stop(&sample, PROF_OP_ALLOC, -1, sz);
    actimer_stop(tm_alloc, BASE_DETAIL, sz);
    
    mprint(MY_PROC, DEBUG, "allocated memory region [%p, %p) of size %zd\n",
           p, (void*)((uintptr_t)p + sz), sz);
    
    return p;
  }
  
  mprint(MY_PROC, 0, "ERROR: only supported with MPP_COMM_WORLD\n");
  mpp_exit(1);
  
#else  // non-Shmem and old Shmem just call our already wrapped function and memset to 0
  void *p = mpp_alloc(count * sz);
  if (p)
    memset(p, 0, count * sz);
  
  return p;
#endif
}

void *
mpp_ptr (const void *target_addr, int target_pe)
{
  if (MY_PROC == target_pe)
    return (void *)target_addr;

  // must convert to absolute pe 
  const int abs_rem_pe MPP4_NOWARN =
    mpp_rel_to_abs_proc(MPP_COMM_CURR, target_pe);

#if HAVE_SHMEM_PTR  // part of the standard
  return shmem_ptr((void *)target_addr, abs_rem_pe);
#endif

  // below are Cray extensions ; we should eventually remove them
#if HAVE_SHMEM_LOCAL_PTR
  return shmem_local_ptr((void *)target_addr, 1, abs_rem_pe);
#endif
#if HAVE_SHMEMX_LOCAL_PTR
  return shmemx_local_ptr((void *)target_addr, 1, abs_rem_pe);
#endif

  return NULL;
}
