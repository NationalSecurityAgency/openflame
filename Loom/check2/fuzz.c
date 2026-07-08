// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "loom.h"
int loom_team_size(void);


/*** Deterministic pseudorandom numbers ***/

typedef struct { uint64_t state; } rng_t;

uint64_t rng_step(rng_t* rng) {
  return (rng->state = UINT64_C(6364136223846793005) * rng->state + 1);
}

rng_t rng_init(uint64_t seed) { return (rng_t) { seed }; }

int
rng_uniform(rng_t* rng, uint64_t n)
{
  if (n == 1)
    return 0;
  uint64_t x = rng_step(rng);
  uint64_t q = UINT64_MAX / n;
  return (int) (x / (q + 1));
}

rng_t*
rng_child(rng_t* rng)
{
  rng_t* child = malloc(sizeof(rng_t));
  *child = rng_init(rng_step(rng) + 1);
  return child;
}


/*** Debug Output ***/

void
Hello(void* arg)
{
  const char* prefix = arg;
  uint64_t mask = Loom_Reduce_Integer(1 << loom_global_id(), LOOM_OP_XOR);
  if (loom_thread_id() == 0) {
    char string[9] = "........";
    for (int i = 0; i < 8; i++)
      if (mask & (1 << i))
        string[i] = '0' + i;
    printf("%s %s\n", prefix, string);
  }
}

void
hello(const char* message)
{
  loom_begin_pattern(LOOM_TEAM_SIZE(1));
  loom_enqueue_parallel(loom_warp_size(), &Hello, (void*) message, 0);
  loom_end_pattern();
}


/*** Fuzzing ***/

void* serial_fuzz(void* arg);
void Parallel_Fuzz(void* arg);

int
random_depth(rng_t* rng, int n)
{
  int t = loom_team_size();
  int d = loom_threads_per_core();
  if (d == 1 || t % d)
    return 0;
  d = 1 + rng_uniform(rng, d);
  return (n % d) ? 0 : d;
}

// Enqueue a random subtask of at most n threads
int
enqueue_subtask(rng_t* rng, int n)
{
  int m = rng_uniform(rng, n) + 1;
  int t = rng_uniform(rng, m + 1);
  int d = random_depth(rng, m);
  rng_t* arg = rng_child(rng);
  uint64_t opt = LOOM_TEAM_SIZE(t) | LOOM_CORE_DEPTH(d) | LOOM_FREE;
  if (rng_uniform(rng, 2))
    loom_enqueue_serial(m, &serial_fuzz, arg, opt);
  else
    loom_enqueue_parallel(m, &Parallel_Fuzz, arg, opt);
  return m;
}

long*
drain_results(long sum)
{
  long* result;
  while ((result = loom_get_result()) != NULL) {
    sum += *result;
    free(result);
  }
  if (sum == 0)
    return NULL;
  long* box = malloc(sizeof(long));
  *box = sum;
  return box;
}

void
Parallel_Fuzz(void* arg)
{
  rng_t* rng = arg;
  const int n = loom_warp_size();
  const int id = loom_thread_id();
  long sum = (id == 0);

  while (true) {
    int act = id ? 0 : rng_uniform(rng, 30 + 8/n);
    int root = id ? 0 : rng_uniform(rng, n);
    act = Loom_Reduce_Integer(act, LOOM_OP_ADD);
    root = Loom_Reduce_Integer(root, LOOM_OP_OR);

    if (act < 8) {
      if (id == root) {
        int t = loom_team_size();
        int m = t * (n / t);
        (void) enqueue_subtask(rng, m);
      }
      Loom_Barrier();  // prevent race on rng
    }
    else if (act < 12) {
      if (sum > 0) {
        long* item = malloc(sizeof(long));
        *item = sum;
        loom_post_result(item, 0);
        sum = 0;
      }
    }
    else if (act < 16) {
      if (id == root) {
        long* result = loom_get_result();
        if (result)
          sum += *result;
        free(result);
      }
    }
    else if (act < 20) {
      Loom_Execute();
    }
    else if (act < 22) {
      rng_t* children[2] = { NULL, NULL };
      for (int i = 0; i < 2; i++) {
        if (id == 0)
          children[i] = rng_child(rng);
        Loom_Broadcast(0, sizeof(rng_t*), &children[i]);
      }
      int color = 0, t = 0;
      if (act == 20) {
        int mask = id ? 0 : rng_uniform(rng, 1 << n);
        mask = Loom_Reduce_Integer(mask, LOOM_OP_MAX);
        color = (mask >> id) & 1;
      }
      else {
        int m = n / 2;
        t = (id == 0 && m > 1) ? 1 + rng_uniform(rng, m) : 0;
        t = Loom_Reduce_Integer(t, LOOM_OP_ADD);
        color = (id >= m);
      }
      Loom_Split(color, LOOM_TEAM_SIZE(t));
      Parallel_Fuzz(children[color]);
      Loom_Join();
      if (id == 0)
        for (int i = 0; i < 2; i++)
          free(children[i]);
    }
    else if (act < 23) {
      int d = loom_threads_per_core();
      if (d > 1) {
        d = (id == 0) ? rng_uniform(rng, d) : 0;
        d = Loom_Reduce_Integer(d, LOOM_OP_XOR);
        if (Loom_Split(0, LOOM_CORE_DEPTH(d)) >= 0) {
          Parallel_Fuzz(rng);
          Loom_Join();
        }
      }
    }
    else if (act < 25) {
      if (Loom_Begin_Serial()) {
        long* result = serial_fuzz(rng);
        if (result) {
          sum += *result;
          free(result);
        }
        loom_end_serial();
      }
    }
    else
      break;
  }

  Loom_Execute();
  sum = Loom_Reduce_Integer(sum, LOOM_OP_ADD);
  if (id == n - 1)
    loom_post_result(drain_results(sum), 0);
}

void*
serial_fuzz(void* arg)
{
  rng_t* rng = arg;
  long sum = 1;

  while (true) {
    int n = loom_warp_size();
    // Branching process: if k numbers cause exit, we expect 
    // (8/k)(1/n) children, so we want k > 8/n.  Set k = 1 + floor(8/n).
    int act = rng_uniform(rng, 24 + 8/n);

    if (act < 8) {
      // call this internal function!
      int t = loom_team_size();
      // find out how large a subtask we can execute
      int m = t * (n / t);
      enqueue_subtask(rng, m);
    }
    else if (act < 12) {
      long* item = malloc(sizeof(long));
      *item = sum;
      loom_post_result(item, 0);
      sum = 0;
    }
    else if (act < 16) {
      long* result = loom_get_result();
      if (result)
        sum += *result;
      free(result);
    }
    else if (act < 18)
      loom_wait();
    else if (act < 20) {
      int t = rng_uniform(rng, n + 1);
      int d = rng_uniform(rng, n + 1);
      loom_begin_pattern(LOOM_TEAM_SIZE(t) | LOOM_CORE_DEPTH(d));
    }
    else if (act < 22) {
      loom_end_pattern();
    }
    else 
      break;
  }

  loom_wait();
  return drain_results(sum);
}

int
main(int argc, char* argv[])
{
  uint64_t seed = (argc > 1) ? strtoull(argv[1], NULL, 10) : UINT64_C(1);
  rng_t _rng = rng_init(seed);

  long total = 0;
  for (int n = 6; n <= 8; n++)
    for (int d = 1; d <= n; d++) {
      if (n % d)
        continue;
      for (int t = 1; t <= n; t++) {
        printf("trying %d,%d,%d\n", n, d, t);
        loom_create(n, LOOM_TEAM_SIZE(n) | LOOM_CORE_DEPTH(d));

        uint64_t opt = LOOM_TEAM_SIZE(t) | LOOM_CORE_DEPTH(d);
        loom_enqueue_serial(n, &serial_fuzz, &_rng, opt);
        loom_wait();
        void* result;
        while (loom_poll_result(&result, LOOM_FOREVER, 0) == LOOM_SUCCESS) {
          total += *(long*)result;
          free(result);
        }

        loom_destroy(0);
      }
    }
  printf("total result: %ld\n", total);

  if (seed == 1 && total != 125515L)
    return 1;
  return 0;
}
