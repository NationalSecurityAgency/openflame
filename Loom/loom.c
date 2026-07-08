// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>  // for sleep()

#include "busy-wait.h"
#include "private.h"
#include "hardware.h"

LOOM_HIDE pthread_key_t loom_key;
LOOM_HIDE atomic_int loom_root_size = 0;
static _Atomic uint64_t infractions[loom_warn_LIMIT];

const char loom_version[] = PACKAGE_VERSION;


/*** Global Setup ***/

LOOM_HIDE void
loom_pcheck(int error, const char* name)
{
  if (error) {
    perror("panic");
    fprintf(stderr, "LOOM: pthread_%s failed\n", name);
    abort();
  }
}

static void
loom_setup_once(void)
{
  loom_pcheck(pthread_key_create(&loom_key, NULL), "key_create");
  // infractions[] is automatically initialized to 0
}

LOOM_HIDE void
loom_setup(void)
{
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, &loom_setup_once);
}


/*** Internal Functions ***/

// measure time in nanoseconds
static uint64_t
wall_clock(void)
{
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return UINT64_C(1000000000) * now.tv_sec + now.tv_nsec;
}

static void
nap(void)
{
  struct timespec duration = { .tv_nsec = 50000 };
  nanosleep(&duration, NULL);
}

LOOM_HIDE void
loom_warn(int warning)
{
  assert(warning >= 0 && warning < loom_warn_LIMIT);
  uint64_t count = atomic_fetch_add(&infractions[warning], 1);
  if (count & (count + 1))
    return;
  static const char* const message[] = {
    [loom_warn_ROOTPOST] = "loom_post_result called from root warp",
    [loom_warn_NOPATTERN] = "loom_end_pattern called when pattern stack is empty",
    [loom_warn_EXTRAPATTERN] = "missing call to loom_end_pattern",
    [loom_warn_DISAGREE] = "Loom_Split called with mismatched options",
    [loom_warn_BIGDEPTH] = "requested core_depth exceeds current core_depth",
    [loom_warn_NODEPTH] = "cannot change depth: current core_depth is undefined",
    [loom_warn_LOWDEPTH] = "requested core_depth is insufficient for task execution",
    [loom_warn_WRONGTEAM] = "cannot change depth: current team_size is not a multiple"
    " of current core_depth",
    [loom_warn_BIGTEAM] = "requested team_size exceeds number of threads",
    [loom_warn_BADSPLIT] = "Loom_Split cannot change depth unless all colors are equal",
    [loom_warn_BADHEXSTRING] = "a LOOM_*_SET environment variable is malformed",
    [loom_warn_BADOPTIONS] = "invalid affinity options; assuming LOOM_CPU_SET",
    [loom_warn_NOAFFINITY] = "unable to determine or control thread affinity",
    [loom_warn_BADMASK] = "affinity mask contains no available CPUs",
  };
  if (count == 0)
    fprintf(stderr, "LOOM: %s\n", message[warning]);
  else
    fprintf(stderr, "LOOM: %s (%" PRIu64 " warnings)\n", message[warning], count + 1);
}

LOOM_HIDE bool
loom_logical_affinity(uint64_t options)
{
  bool physical = (options & LOOM_CPU_SET);
  bool logical = (options & LOOM_LOCALITY_SET);
  if (physical ^ logical)
    return logical;
  loom_warn(loom_warn_BADOPTIONS);
  return false;
}

LOOM_HIDE void
loom_abort(const char* format, ...)
{
  int n = strlen(format) + 16;
  char newformat[n];
  snprintf(newformat, n, "LOOM ERROR: %s\n", format);
  va_list args;
  va_start(args, format);
  vfprintf(stderr, newformat, args);
  va_end(args);
  abort();
}

LOOM_HIDE context_t*
loom_new_context(int thread_id, int global_id, warp_t* warp, resultq_t* parentq)
{
  context_t* my = loom_malloc(sizeof(context_t));
  *my = (context_t) { .thread_id = thread_id, .global_id = global_id,
                      .warp = warp, .parentq = parentq };
  // initially NULL: children, taskq, poolq, resultq
  return my;
}


/*** Basic Accessors ***/

int
loom_exists(void)
{
  if (atomic_load_explicit(&loom_root_size, memory_order_relaxed) == 0)
    return 0;
  context_t* my = pthread_getspecific(loom_key);
  return my ? my->warp->type : 0;
}

int
loom_warp_size(void)
{
  context_t* my = pthread_getspecific(loom_key);
  return my ? my->warp->size : 0;
}

int
loom_thread_id(void)
{
  context_t* my = pthread_getspecific(loom_key);
  return my ? my->thread_id : -1;
}

int
loom_global_size(void)
{
  return atomic_load_explicit(&loom_root_size, memory_order_relaxed);
}

int
loom_global_id(void)
{
  context_t* my = pthread_getspecific(loom_key);
  return my ? my->global_id : -1;
}

int
loom_warp_id(void)
{
  context_t* my = pthread_getspecific(loom_key);
  return my ? my->warp->warp_id : -1;
}

int
loom_threads_per_core(void)
{
  context_t* my = pthread_getspecific(loom_key);
  return my ? abs(my->warp->depth) : 0;
}

int
loom_default_threads(void)
{
  int n_threads = 0;
  char* value = NULL;

  if ((value = getenv("LOOM_THREAD_COUNT")) != NULL)
    n_threads = strtoul(value, NULL, 0);
  if (n_threads == 0 && (value = getenv("LOOM_CPU_SET")) != NULL) {
    if (loom_parse_hex(NULL, NULL, &n_threads, value) != 0) {
      loom_warn(loom_warn_BADHEXSTRING);
      n_threads = 0;
    }
  }
  if (n_threads == 0 && (value = getenv("LOOM_LOCALITY_SET")) != NULL) {
    if (loom_parse_hex(NULL, NULL, &n_threads, value) != 0) {
      loom_warn(loom_warn_BADHEXSTRING);
      n_threads = 0;
    }
  }
  if (n_threads == 0 && getenv("SLURM_NTASKS") != NULL) {
    if ((value = getenv("SLURM_CPUS_PER_TASK")) != NULL)
      n_threads = strtoul(value, NULL, 0);
    else
      n_threads = 1;
  }
  else if (n_threads == 0 && (value = getenv("ALPS_APP_DEPTH")) != NULL)
    n_threads = strtoul(value, NULL, 0);

  // Make sure we have at least 1 thread
  if (n_threads == 0) {
    // This call to loom_hw_create() has no side effect on affinity because
    // neither LOOM_CPU_SET nor LOOM_LOCALITY_SET is valid and nonempty.
    loom_hw_create();  // ignore errors
    n_threads = loom_hw_default_threads();
  }

  return n_threads;
}

int
loom_current_cpu(void)
{
  return loom_hw_get_executing_cpu_os_id();
}

int
loom_get_affinity(uint64_t options, uint64_t cpu_mask[])
{
  bool logical = loom_logical_affinity(options);
  int limit = loom_hw_cpu_id_limit();

  if (limit > 0 && cpu_mask != NULL) {
    int* id = NULL;
    int (*func)(int**, int**) = (options & LOOM_AVAILABLE)
      ? &loom_hw_get_available : &loom_hw_get_thread_binding;
    int n = (*func)(logical ? NULL : &id, logical ? &id : NULL);
    if (n == 0)
      return 0;

    for (int j = (limit - 1) >> 6; j >= 0; j--)
      cpu_mask[j] = 0;
    for (int i = 0; i < n; i++)
      cpu_mask[id[i] >> 6] |= UINT64_C(1) << (id[i] & 63);
    free(id);
  }

  return limit;
}

const char*
loom_error_string(int code)
{
  static const char * const error_strings[] = {
    [LOOM_SUCCESS] = "success",
    [LOOM_EXISTS] = "loom is already operating",
    [LOOM_CONTEXT] = "current loom task is inappropriate",
    [LOOM_NOLOOM] = "loom is not operating",
    [LOOM_SYSTEM] = "thread creation failed",
    [LOOM_PARTIAL] = "not all requested threads were created",
    [LOOM_TIMEDOUT] = "operation timed out",
    [LOOM_NOTHING] = "no result is currently available",
    [LOOM_FINISHED] = "all results have been consumed",
    [LOOM_INVALID] = "an invalid argument was supplied",
    [LOOM_TOOMANY] = "too many threads for the available hardware",
  };
  const char* string = NULL;
  if (code >= 0 && code < sizeof(error_strings) / sizeof(const char*))
    string = error_strings[code];
  return (string != NULL) ? string : "unknown error";
}

// Undocumented function needed for testing
int
loom_team_size(void)
{
  context_t* my = pthread_getspecific(loom_key);
  return my->warp->team_size;
}


/*** Result Queues ***/

void*
loom_get_result(void)
{
  context_t* my = pthread_getspecific(loom_key);
  resultq_t* rq = my->resultq;
  if (rq == NULL)
    return NULL;
  return rq->methods->dequeue(rq);
}

void
loom_post_result(void* result, uint64_t options)
{
  if (result == NULL)
    return;
  context_t* my = pthread_getspecific(loom_key);
  resultq_t* pq = my->parentq;
  if (pq == NULL)
    loom_warn(loom_warn_ROOTPOST);
  else
    pq->methods->enqueue(pq, result);
}

int
loom_poll_result(void** result, double wait, uint64_t options)
{
  context_t* my = pthread_getspecific(loom_key);
  resultq_t* rq = my->resultq;
  *result = NULL;
  if (rq == NULL)  // no subtasks have been enqueued
    return LOOM_FINISHED;

  uint64_t start = wall_clock();
  do {
    // in a parallel warp, 'done' will always be true
    bool done = (atomic_load_explicit(my->children, memory_order_acquire) == 0);
    void* item = rq->methods->dequeue(rq);
    if (item) {
      *result = item;
      return LOOM_SUCCESS;
    }
    if (done)
      return LOOM_FINISHED;
    if (wait <= 0.0)
      return LOOM_NOTHING;

    if (options & LOOM_POLL_ASSIST)
      my->warp->methods->assist(my);
    else
      nap();
  } while ((wall_clock() - start) * 1.0e-9 < wait);

  return LOOM_TIMEDOUT;
}


/*** Dispatch Functions (Task Queues) ***/

static int
revised_depth(int depth, const warp_t* warp, int task_threads)
{
  if (depth == abs(warp->depth))
    return 0;
  else if (warp->depth < 0)
    loom_warn(loom_warn_NODEPTH);
  else if (warp->team_size % warp->depth)
    loom_warn(loom_warn_WRONGTEAM);
  else if (depth > warp->depth)
    loom_warn(loom_warn_BIGDEPTH);
  else if (depth < warp->depth && task_threads > depth * warp->width)
    loom_warn(loom_warn_LOWDEPTH);
  else
    return depth;
  return 0;
}

static void
loom_enqueue(int n, task_func_t func, void* arg, uint64_t options, int warp_type)
{
  context_t* my = pthread_getspecific(loom_key);
  warp_t* warp = my->warp;

  // Check for fatal errors
  if (warp->type == LOOM_TANGLED_WARP)
    loom_abort("loom_enqueue_* called from an entangled task");
  if (n < 1)
    loom_abort("loom_enqueue_* called with n_threads <= 0");
  if (n > warp->size)
    loom_abort("subtask of %d threads exceeds warp size %d", n, warp->size);

  // Check for impossible requests
  int depth = OPT_TO_DEPTH(options);
  if (depth > 0)
    depth = revised_depth(depth, warp, n);
  int team = OPT_TO_TEAM(options);
  if (team > n) {
    loom_warn(loom_warn_BIGTEAM);
    team = n;
  }
  options = (options & LOOM_FREE) | (depth * LOOM_CORE_DEPTH(1))
    | (team * LOOM_TEAM_SIZE(1));

  task_t _task = { .n_threads = n, .warp_type = warp_type,
                   .func = func, .arg = arg, .options = options };
  warp->methods->enqueue(my, &_task);
}

void
loom_enqueue_parallel(int n, void (*Parallel)(void*), void* arg, uint64_t options)
{
  task_func_t func = { .Parallel = Parallel };
  loom_enqueue(n, func, arg, options, LOOM_PARALLEL_WARP);
}

void
loom_enqueue_serial(int n, void* (*serial)(void*), void* arg, uint64_t options)
{
  task_func_t func = { .serial = serial };
  loom_enqueue(n, func, arg, options, LOOM_SERIAL_WARP);
}

void
loom_enqueue_tangled(int n, void* (*tangled)(void*), void* arg, uint64_t options)
{
  task_func_t func = { .tangled = tangled };
  loom_enqueue(n, func, arg, options, LOOM_TANGLED_WARP);
}

void
loom_ravel(void* (*tangled)(void*), void* arg, uint64_t options)
{
  context_t* my = pthread_getspecific(loom_key);
  task_t _task = { .n_threads = 1, .warp_type = 0,
                   .func = { .tangled = tangled }, .arg = arg, .options = options };
  my->warp->methods->ravel(my, &_task);
}

void
loom_wait(void)
{
  context_t* my = pthread_getspecific(loom_key);
  if (my->warp->type == LOOM_PARALLEL_WARP)
    loom_abort("loom_wait called by a parallel task");
  KEEP_BUSY_WHILE(atomic_load_explicit(my->children, memory_order_acquire) > 0,
                  my->warp->methods->assist(my));
}


/*** Enqueue with Affinity ***/

#if HAVE___BUILTIN_POPCOUNTLL
#define uint64_popcnt __builtin_popcountll
#else
static inline uint64_t
uint64_popcnt(uint64_t x)
{
  x = x - ((x >> 1) & UINT64_C(0x5555555555555555));
  x = ((x >> 2) & UINT64_C(0x3333333333333333))
    + (x & UINT64_C(0x3333333333333333));
  x = ((x >> 4) + x) & UINT64_C(0x0f0f0f0f0f0f0f0f);
  x *= UINT64_C(0x0101010101010101);
  return (x >> 56);
}
#endif

static void
loom_reduce_mask(int id, int limit, size_t w, const uint64_t inmask[w],
                 uint64_t outmask[w])
{
  int bits = 0;
  for (int i = 0; i < w; i++)
    bits += uint64_popcnt(inmask[i]);
  // compute the gcd of bits and limit
  size_t n = bits, m = limit;
  assert(n > 0 && m > 0);
  while (m) {
    size_t t = m;
    m = n % m;
    n = t;
  }
  // n is now the number of groups
  id /= (limit / n);
  int lo = id * (bits / n), hi = (id + 1) * (bits / n);
  
  for (int j = 0, k = 0; j < w; j++) {
    outmask[j] = 0;
    for (int i = 0; i < 64 && k < hi; i++) {
      uint64_t bit = UINT64_C(1) << i;
      if ((inmask[j] & bit) && (k++ >= lo))
        outmask[j] |= bit;
    }
  }
}

typedef struct argwrap {
  void (*Parallel)(void*);
  void* arg;
  uint64_t options;
  size_t n_words;
  uint64_t cpu_mask[];  // length is n_words
} argwrap_t;

static void
Loom_Affinity_Wrapper(void* arg)
{
  const argwrap_t* args = arg;
  const bool logical = (args->options & LOOM_LOCALITY_SET);
  const int id = loom_thread_id();

  const size_t n_bytes = loom_hw_save_affinity(NULL);
  char save_mask[n_bytes];
  int ok = loom_hw_save_affinity(save_mask);

  if (ok) {
    if (args->options & LOOM_ENTIRE_SET)
      ok = !loom_hw_bind_to_mask(logical, args->cpu_mask);
    else {
      size_t w = args->n_words;
      uint64_t my_mask[w];
      loom_reduce_mask(id, loom_warp_size(), w, args->cpu_mask, my_mask);
      ok = !loom_hw_bind_to_mask(logical, my_mask);
    }
  }
  if (!ok)
    loom_warn(loom_warn_NOAFFINITY);

  args->Parallel(args->arg);

  if (ok)
    loom_hw_restore_affinity(save_mask);

  if (args->options & LOOM_FREE) {
    Loom_Barrier();
    if (id == 0)
      free(args->arg);
  }
}

void
loom_enqueue_parallel_with_affinity(int n, void (*Parallel)(void*), void* arg,
                                    uint64_t options, const uint64_t cpu_mask[])
{
  uint64_t logical = loom_logical_affinity(options) ? LOOM_LOCALITY_SET : LOOM_CPU_SET;
  uint64_t special = options & (LOOM_ENTIRE_SET | LOOM_FREE);
  options &= ~(LOOM_LOCALITY_SET | LOOM_CPU_SET | LOOM_ENTIRE_SET);

  // Restrict the mask to the available CPUs
  int m = loom_get_affinity(LOOM_AVAILABLE + logical, NULL);
  if (m == 0) {
    loom_warn(loom_warn_NOAFFINITY);
    loom_enqueue_parallel(n, Parallel, arg, options);
    return;
  }

  size_t w = (m + 63) >> 6;
  // Must use system malloc here due to the definition of LOOM_FREE
  argwrap_t* args = malloc(sizeof(argwrap_t) + w * sizeof(uint64_t));
  *args = (argwrap_t) { .Parallel = Parallel, .arg = arg,
                        .options = logical + special, .n_words = w };
  m = loom_get_affinity(LOOM_AVAILABLE + logical, args->cpu_mask);
  uint64_t ok = 0;
  for (int i = 0; i < w; i++) {
    args->cpu_mask[i] &= cpu_mask[i];
    ok |= args->cpu_mask[i];
  }
  if (m == 0 || !ok) {
    loom_warn((m == 0) ? loom_warn_NOAFFINITY : loom_warn_BADMASK);
    free(args);
    loom_enqueue_parallel(n, Parallel, arg, options);
    return;
  }

  task_func_t func = { .Parallel = &Loom_Affinity_Wrapper };
  loom_enqueue(n, func, args, options | LOOM_FREE, LOOM_PARALLEL_WARP);
}
