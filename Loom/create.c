// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <sys/resource.h>

#include "busy-wait.h"
#include "hardware.h"
#include "private.h"

/**
 * Return the size in bytes of the stacks of threads in Loom's thread pool.
 *
 * Check the following sources for how large thread stacks should be under the
 * following conditions:
 * 1. The environment variable `LOOM_STACK_SIZE`;
 * 2. The `RLIMIT_STACK` soft resource limit, if `LOOM_STACK_SIZE` is not
 *    present in the environment, or if it is set to `0` or to a non-numeric
 *    value;
 * 3. The pthreads implementation's default thread stack size, if the
 *    `RLIMIT_STACK` resource limit is 0, unlimited, or could not be obtained; or
 * 4. `PTHREAD_STACK_MIN`, if the pthreads implementation's default thread
 *    stack size is 0.
 *
 * See source-level comments for rationale.
 */
static size_t
loom_default_stack_size(void)
{
  size_t stack_size = 0;

  // 1. The environment variable `LOOM_STACK_SIZE`
  //
  // The invoker of the application should have the ability to control the
  // thread stack size to the exclusion of other considerations. Suppose the
  // program is being used in such a way as to require larger-than-anticipated
  // stacks, alternatively suppose it is being used in a resource-constrained
  // environment where the default stack size is too large.
  char *env = NULL;
  if ((env = getenv("LOOM_STACK_SIZE")) != NULL) {
    char *end = NULL;
    uintmax_t size = strtoumax(env, &end, 0);
    if (*env != '\0' && *end == '\0') {
      if (size <= (uintmax_t)SIZE_MAX) {
        stack_size = (size_t)size;
      } else {
        fprintf(stderr,
          "LOOM: clamping huge LOOM_STACK_SIZE %" PRIuMAX" to a maximum of %zu\n",
          size, SIZE_MAX
        );
        stack_size = SIZE_MAX;
      }
    } else {
      fprintf(stderr, "LOOM: ignoring invalid LOOM_STACK_SIZE '%s'\n", env);
    }
  }

  // 2. The `RLIMIT_STACK` soft resource limit
  //
  // If the application's user has not set a size explicitly, the next stop is
  // the resource limit facility. The execution platform will typically set this
  // to a reasonable value for that platform, moreover the application has the
  // opportunity to communicate its requirements to Loom by setting the soft
  // resource limit before calling `loom_create()`.
  //
  // Note that NPTL consults the `RLIMIT_STACK` resource limit before falling
  // back to a platform-specific default value (often 8MB). This behavior is
  // *not* specified by POSIX, however, so enforce the behavior at the Loom
  // library level to avoid undesirable behavior by other threading
  // implementations.
  if (stack_size == 0) {
    struct rlimit rlim[1];
    if (getrlimit(RLIMIT_STACK, rlim) == 0) {
      // See discussion of source 3 below.
      if (rlim->rlim_cur != RLIM_INFINITY) {
        stack_size = rlim->rlim_cur;
      }
    } else {
      perror("LOOM: couldn't determine process stack limit");
    }
  }

  // 3. The pthreads implementation's default thread stack size_t
  //
  // Some systems may be configured to satisfy unusual requirements, such that
  // the `RLIMIT_STACK` resource limit is unlimited either under certain
  // conditions or even by default unconditionally. In those cases, ignore the
  // soft resource limit and instead query the pthreads implementation for its
  // default stack size.
  if (stack_size == 0) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    int status = pthread_attr_getstacksize(&attr, &stack_size);
    // assert: POSIX does not document that pthread_attr_getstacksize can fail.
    assert(status == 0);
    pthread_attr_destroy(&attr);
  }

  // 4. `PTHREAD_STACK_MIN`
  //
  // pthread_attr_getstacksize() should never return 0 in the `stacksize`
  // out-param, but provide some sort of default if it happens to nonetheless.
  if (stack_size == 0) {
    stack_size = PTHREAD_STACK_MIN;
  }

  return stack_size;
}

static bool
too_many_threads(int n_threads, uint64_t options, const char* func)
{
  if (options & LOOM_OVERSUBSCRIBE)
    return false;
  char* string = getenv("LOOM_OVERSUBSCRIBE");
  if (string) {
    char* endptr = NULL;
    if (strtol(string, &endptr, 10) != 0 && *endptr == 0)
      return false;
  }
  int rc = loom_hw_create();
  if (rc != 0) {
    fprintf(stderr, "LOOM: failed to understand hardware configuration (error %d)\n", rc);
    return false;
  }
  int avail = loom_hw_get_thread_binding(NULL, NULL);
  if (n_threads <= avail + 1)
    return false;
  fprintf(stderr,
          "%s: ERROR: was asked to establish %d threads when only\n"
          "%d processors are available and the option LOOM_OVERSUBSCRIBE\n"
          "was not given (this check is new in Loom 3.0)\n",
          func, n_threads, avail);
  return true;
}

static int
hw_binding_level(int n_threads, uint64_t options)
{
  int rc = loom_hw_create();
  if (rc != 0) {
    fprintf(stderr, "LOOM: failed to understand hardware configuration (error %d)\n", rc);
    return -1;
  }

  // LOOM_BIND environment variable takes precedence
  char* value = getenv("LOOM_BIND");
  if (value != NULL && value[0] == '0')
    return -1;
    
  // Environment variable for testing purposes
  int levels = loom_hw_depth();
  value = getenv("LOOM_BIND_LEVEL");
  if (value != NULL) {
    int request = strtoul(value, NULL, 0);
    return (request < levels) ? request : levels - 1;
  }

  for (int i = 0; i < levels; i++) {
    int hw_units = loom_hw_at_level(i);
    if ((n_threads == hw_units) ||
        (n_threads <= hw_units && (options & LOOM_BIND)))
      return i;
  }
  return -1;
}


/*** Common Functions for Threads ***/

static int loom_bind_level;

static void
try_join(pthread_t thread)
{
  int err = pthread_join(thread, NULL);
  if (err) {
    perror("panic");
    fprintf(stderr, "loom: pthread_join failed\n");
    abort();
  }
}

static context_t*
enter_root_context(warp_t* warp, int id)
{
  context_t* my = loom_new_context(id, id, warp, NULL);
  warp->methods->init(my, warp);
  pthread_setspecific(loom_key, my);
  if (loom_bind_level >= 0)
    loom_hw_bind(loom_bind_level, id, warp->size);
  return my;
}

static void
leave_root_context(context_t* my)
{
  pthread_setspecific(loom_key, NULL);
  my->warp->methods->dispose(my);
}


/*** Parallel Root Warp ***/

static warp_t _no_warp;
static warp_t* _Atomic loom_spmd_warp;

int main(int argc, char** argv);

typedef struct launch_spmd {
  int id;
  int argc;
  char** argv;
} launch_spmd_t;

static void*
launch_thread(void* arg)
{
  launch_spmd_t* launch = arg;
  warp_t* warp;
  BUSY_WAIT_UNTIL
    ((warp = atomic_load_explicit(&loom_spmd_warp, memory_order_acquire)) != NULL);
  if (warp == &_no_warp)
    return NULL;

  context_t* my = enter_root_context(warp, launch->id);
  main(launch->argc, launch->argv);
  Parallel_Finish(my);
  leave_root_context(my);
  return NULL;
}

int
loom_create_spmd(int n_threads, int argc, char* argv[], uint64_t options)
{
  loom_setup();
  if (atomic_load(&loom_root_size) > 0) {
    context_t* my = pthread_getspecific(loom_key);
    if (my->warp != atomic_load_explicit(&loom_spmd_warp, memory_order_relaxed))
      return LOOM_CONTEXT;
    return LOOM_SUCCESS;
  }
  if (n_threads == 0)
    n_threads = loom_default_threads();
  if (n_threads <= 0)
    return LOOM_INVALID;
  if (too_many_threads(n_threads, options, __func__))
    return LOOM_TOOMANY;

  loom_bind_level = hw_binding_level(n_threads, options);
  atomic_store(&loom_spmd_warp, NULL);

  pthread_attr_t attr;
  pthread_attr_init(&attr);
  // (void): see loom_create_common()
  (void)pthread_attr_setstacksize(&attr, loom_default_stack_size());

  pthread_t threads[n_threads];
  launch_spmd_t launch[n_threads];
  for (int id = 1; id < n_threads; id++) {
    launch[id] = (launch_spmd_t) { .id = id, .argc = argc, .argv = argv };
    int err = pthread_create(&threads[id], &attr, &launch_thread, &launch[id]);
    if (err) {
      int save = errno;
      atomic_store_explicit(&loom_spmd_warp, &_no_warp, memory_order_release);
      for (int j = 1; j < id; j++)
        pthread_join(threads[j], NULL);  // ignore subsidiary errors
      errno = save;
      return LOOM_SYSTEM;
    }
  }

  pthread_attr_destroy(&attr);

  warp_t* warp = warp_new_parallel(NULL, n_threads, options);
  assert(warp != NULL);
  atomic_store_explicit(&loom_root_size, n_threads, memory_order_relaxed);
  atomic_store_explicit(&loom_spmd_warp, warp, memory_order_release);

  context_t* me = enter_root_context(warp, 0);
  int status = main(argc, argv);
  Parallel_Finish(me);
  leave_root_context(me);

  for (int i = 1; i < n_threads; i++)
    try_join(threads[i]);

  warp->methods->free(warp);
  exit(status);
  return 0;
}


/*** Pthread Barrier with Broadcast ***/

typedef struct cache {
  pthread_mutex_t mutex;
  pthread_cond_t cond;
  int count;
  bool sense;
  void* pending;
  void* message;
} cache_t;

static cache_t*
cache_new(void)
{
  cache_t* cache = loom_malloc(sizeof(*cache));
  loom_pcheck(pthread_mutex_init(&cache->mutex, NULL), "mutex_init");
  loom_pcheck(pthread_cond_init(&cache->cond, NULL), "cond_init");
  cache->count = 0;
  cache->sense = false;
  return cache;
}

static void*
cache_await(cache_t* cache, bool sense)
{
  pthread_mutex_lock(&cache->mutex);
  if (--cache->count != 0)
    while (cache->sense != sense)
      pthread_cond_wait(&cache->cond, &cache->mutex);
  else {
    assert(cache->sense != sense);
    cache->sense = sense;
    cache->message = cache->pending;
    pthread_cond_broadcast(&cache->cond);
  }
  void* result = cache->message;
  pthread_mutex_unlock(&cache->mutex);
  return result;
}

static void
cache_bcast(cache_t* cache, int n_threads, void* message)
{
  if (cache == NULL)
    return;
  pthread_mutex_lock(&cache->mutex);
  cache->count += n_threads;
  cache->pending = message;
  pthread_mutex_unlock(&cache->mutex);
  cache_await(cache, (message != NULL));
}

static void
cache_free(cache_t* cache)
{
  if (cache == NULL)
    return;
  loom_pcheck(pthread_cond_destroy(&cache->cond), "cond_destroy");
  loom_pcheck(pthread_mutex_destroy(&cache->mutex), "mutex_destroy");
  loom_free(cache);
}


/*** Serial or Tangled Root Warp ***/

static int total_threads = 1;
static pthread_t* loom_threads = NULL;
static warp_t* loom_root_warp = NULL;
static cache_t* thread_cache = NULL;

static void*
worker_thread(void* arg)
{
  const int thread_id = *(int*)arg;
  loom_free(arg);

  while (1) {
    warp_t* warp = cache_await(thread_cache, true);
    if (warp == &_no_warp)
      break;
    if (thread_id < warp->size) {
      // Participate in the root warp
      context_t* my = enter_root_context(warp, thread_id);
      warp->methods->work(my);
      leave_root_context(my);
    }
    warp = cache_await(thread_cache, false);
    assert(warp == NULL);
  }

  return NULL;
}

static int
loom_create_common(int n_threads, uint64_t options, int warp_type,
                   warp_t* (*creator)(warp_t*, int, uint64_t))
{
  loom_setup();
  if (atomic_load(&loom_root_size) > 0) {
    context_t* my = pthread_getspecific(loom_key);
    return (my->warp->type == warp_type) ? LOOM_EXISTS : LOOM_CONTEXT;
  }
  if (n_threads == 0)
    n_threads = loom_default_threads();
  if (n_threads <= 0)
    return LOOM_INVALID;
  const char* caller = (warp_type == LOOM_SERIAL_WARP)
    ? "loom_create" : "loom_create_tangled";
  if (too_many_threads(n_threads, options, caller))
    return LOOM_TOOMANY;

  // Decide how to bind threads
  loom_bind_level = hw_binding_level(n_threads, options);

  // Prepare the thread cache, if necessary
  if (thread_cache == NULL && n_threads > 1)
    thread_cache = cache_new();

  // Create the threads
  int status = LOOM_SUCCESS;
  if (n_threads > total_threads) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    // Ignore the return value: if loom_default_stack_size() returns a bad
    // value, thread creation will proceed with the default stack size.
    (void)pthread_attr_setstacksize(&attr, loom_default_stack_size());

    loom_threads = loom_realloc(loom_threads, n_threads * sizeof(pthread_t));
    int id = 0, err = 0;
    for (id = total_threads; id < n_threads; id++) {
      int* id_arg = loom_malloc(sizeof(int));
      *id_arg = id;
      err = pthread_create(&loom_threads[id], &attr, &worker_thread, id_arg);
      if (err) {
        loom_free(id_arg);
        break;
      }
    }

    pthread_attr_destroy(&attr);

    if (err && id == total_threads)
      return LOOM_SYSTEM;
    if (id < n_threads)
      status = LOOM_PARTIAL;
    n_threads = id;
    total_threads = id;
  }

  // Create the warp
  warp_t* warp = (*creator)(NULL, n_threads, options);
  atomic_store_explicit(&loom_root_size, n_threads, memory_order_relaxed);
  cache_bcast(thread_cache, total_threads, warp);

  // Create our context
  enter_root_context(warp, 0);
  loom_root_warp = warp;
  return status;
}

int
loom_create(int n_threads, uint64_t options)
{
  int status = loom_create_common(n_threads, options, LOOM_SERIAL_WARP,
                                  &warp_new_serial);
  if (loom_root_warp != NULL)
    serial_organize(loom_root_warp);
  return status;
}

int
loom_create_tangled(int n_threads, uint64_t options)
{
  return loom_create_common(n_threads, options, LOOM_TANGLED_WARP,
                            &warp_new_tangled);
}

static int
loom_cleanup(void)
{
  cache_bcast(thread_cache, total_threads, (void*) &_no_warp);
  for (int i = 1; i < total_threads; i++)
    try_join(loom_threads[i]);
  loom_free(loom_threads);
  loom_threads = NULL;
  cache_free(thread_cache);
  thread_cache = NULL;
  total_threads = 1;

  loom_hw_destroy();
  return LOOM_SUCCESS;
}

int
loom_destroy(uint64_t options)
{
  loom_setup();
  bool clean = (options & LOOM_CLEANUP);
  int n_threads = atomic_load(&loom_root_size);
  if (n_threads == 0)
    return clean ? loom_cleanup() : LOOM_NOLOOM;
  context_t* my = pthread_getspecific(loom_key);
  assert(my != NULL);
  if (my->parentq != NULL)
    return LOOM_CONTEXT;
  if (my->warp->type == LOOM_PARALLEL_WARP)
    return LOOM_CONTEXT;

  my->warp->methods->close(my);
  cache_bcast(thread_cache, total_threads, NULL);

  // Destroy the root context and warp
  assert(my->warp == loom_root_warp);
  leave_root_context(my);
  loom_root_warp->methods->free(loom_root_warp);
  loom_root_warp = NULL;
  atomic_store(&loom_root_size, 0);

  loom_hw_restore_binding();
  return clean ? loom_cleanup() : LOOM_SUCCESS;
}
