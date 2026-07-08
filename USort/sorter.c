// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Functions for building and tearing down sorter objects.


#include "private.h"


/*** PSEUDORANDOM GENERATORS ***/

#if HAVE_PTHREAD
static pthread_key_t prng_key;
static void
prng_global_init(void)
{
  pthread_key_create(&prng_key, &free);
}
#else
static brand_t usort_prng;
#endif

static void
usort_prng_init(void)
{
#if HAVE_PTHREAD
  static pthread_once_t prng_once = PTHREAD_ONCE_INIT;
  pthread_once(&prng_once, &prng_global_init);
#endif
}

brand_t*
usort_get_prng(usort_sorter_t* sorter)
{
  uint64_t seed = (uint64_t) sorter;
#if HAVE_PTHREAD
  brand_t* state = pthread_getspecific(prng_key);
  if (state == NULL) {
    // Try to avoid false sharing!
    void* temp = NULL;
    int rc = posix_memalign(&temp, 8 * usort_words_per_line(), sizeof(brand_t));
    if (rc != 0 || temp == NULL)
      return NULL;
    state = temp;
    pthread_setspecific(prng_key, state);
    seed ^= (uint64_t) pthread_self();
    brand_init(state, seed);
  }
  return state;
#else
  static int prng_once = 0;
  if (!prng_once) {
    prng_once = 1;
    seed ^= 1;
    brand_init(&usort_prng, seed);
  }
  return &usort_prng;
#endif
}

PRIVATE void
prng_cleanup(void)
{
#if HAVE_PTHREAD
  usort_prng_init();
  free(pthread_getspecific(prng_key));
  pthread_setspecific(prng_key, NULL);
#endif
}


/*** SORTER API ***/

PRIVATE usort_sorter_t*
sorter_create(void)
{
  usort_cpu_init();
  usort_prng_init();
  return calloc(1, sizeof(usort_sorter_t));
}

PRIVATE void
sorter_set_align(usort_sorter_t* sorter, const usort_task_t* task)
{
  size_t source_align = task->s_item & -task->s_item;
  size_t target_align = task->s_output & -task->s_output;
  size_t max_align = MAX(source_align, target_align);

  bool distinct = (task->flags & (USORT_DISJOINT | USORT_OVERLAP));
  sorter->s_align[loc_SOURCE] = distinct ? source_align : max_align;
  sorter->s_align[loc_TARGET] = distinct ? target_align : max_align;
  sorter->s_align[loc_WORK] = source_align;

  if (!(task->flags & USORT_FULLYALIGNED))
    for (int i = 0; i < loc_LIMIT; i++)
      sorter->s_align[i] = MIN(sorter->s_align[i], 8);
}

PRIVATE void
sorter_destroy(usort_sorter_t* sorter)
{
  if (sorter && sorter->plan) {
    plan_destroy(sorter->plan);
    sorter->plan = NULL;  // mark as destroyed
  }
  free(sorter);
}
