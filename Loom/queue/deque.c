// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdatomic.h>
#include <stddef.h>
#include <stdlib.h>

#include "configure.h"
#include "queue/deque.h"

#define mo_acquire memory_order_acquire
#define mo_acq_rel memory_order_acq_rel
#define mo_consume memory_order_consume
#define mo_relaxed memory_order_relaxed
#define mo_release memory_order_release
#define mo_seq_cst memory_order_seq_cst

// The current implementation makes no attempt to reclaim unused storage
// before deque_free() is called :(

// TODO: should we add padding to our structures?

typedef struct array array_t;
struct array {
  size_t mask;  // size minus 1
  array_t* prev;
  void* _Atomic buffer[];
};

struct deque {
  _Atomic size_t top;
  _Atomic size_t bottom;
  array_t* _Atomic array;
};

static array_t*
deque_resize(deque_t* q, array_t* a, size_t top, size_t bot)
{
  size_t m = a->mask, mm = 2 * m + 1;
  array_t* aa = loom_malloc(sizeof(array_t) + (mm + 1) * sizeof(void* _Atomic));
  aa->mask = mm;
  aa->prev = a;
  for (size_t i = top; i < bot; i++) {
    void* item = atomic_load_explicit(&a->buffer[i & m], mo_relaxed);
    atomic_store_explicit(&aa->buffer[i & mm], item, mo_relaxed);
  }
  atomic_store_explicit(&q->array, aa, mo_release);
  return aa;
}

LOOM_HIDE void*
deque_pop(deque_t* q)
{
  size_t bot = atomic_load_explicit(&q->bottom, mo_relaxed) - 1;
  array_t* a = atomic_load_explicit(&q->array, mo_relaxed);
  atomic_store_explicit(&q->bottom, bot, mo_relaxed);
  atomic_thread_fence(mo_seq_cst);
  size_t top = atomic_load_explicit(&q->top, mo_relaxed);

  void* item = NULL;
  if (top <= bot) {
    item = atomic_load_explicit(&a->buffer[bot & a->mask], mo_relaxed);
    if (top == bot) {
      if (! atomic_compare_exchange_strong_explicit
          (&q->top, &top, top + 1, mo_seq_cst, mo_relaxed))
        item = NULL;
      atomic_store_explicit(&q->bottom, bot + 1, mo_relaxed);
    }
  }
  else
    atomic_store_explicit(&q->bottom, bot + 1, mo_relaxed);
  return item;
}

LOOM_HIDE void
deque_push(deque_t* q, void* item)
{
  size_t bot = atomic_load_explicit(&q->bottom, mo_relaxed);
  size_t top = atomic_load_explicit(&q->top, mo_acquire);
  array_t* a = atomic_load_explicit(&q->array, mo_relaxed);
  if (bot - top > a->mask)
    a = deque_resize(q, a, top, bot);
  atomic_store_explicit(&a->buffer[bot & a->mask], item, mo_relaxed);
  // Change release fence + relaxed store to a release store
  atomic_store_explicit(&q->bottom, bot + 1, mo_release);
}

LOOM_HIDE void*
deque_steal(deque_t* q)
{
  size_t top = atomic_load_explicit(&q->top, mo_acquire);
  atomic_thread_fence(mo_seq_cst);
  size_t bot = atomic_load_explicit(&q->bottom, mo_acquire);

  void* item = NULL;
  if (top < bot) {
    array_t* a = atomic_load_explicit(&q->array, mo_consume);
    item = atomic_load_explicit(&a->buffer[top & a->mask], mo_relaxed);
    if (! atomic_compare_exchange_strong_explicit
        (&q->top, &top, top + 1, mo_seq_cst, mo_relaxed))
      return NULL;
  }
  return item;
}

LOOM_HIDE size_t
deque_size(deque_t* q)
{
  size_t bot = atomic_load_explicit(&q->bottom, mo_relaxed);
  size_t top = atomic_load_explicit(&q->top, mo_relaxed);
  return (bot >= top) ? bot - top : 0;
}

LOOM_HIDE void
deque_free(deque_t* q)
{
  if (q == NULL)
    return;
  for (array_t* a = atomic_load(&q->array); a != NULL; ) {
    array_t* prev = a->prev;
    loom_free(a);
    a = prev;
  }
  loom_free(q);
}

LOOM_HIDE deque_t*
deque_new(void)
{
  const size_t size = 16;
  array_t* a = loom_malloc(sizeof(array_t) + size * sizeof(void* _Atomic));
  a->mask = size - 1;
  a->prev = NULL;
  deque_t* q = loom_malloc(sizeof(*q));
  atomic_init(&q->top, 1);
  atomic_init(&q->bottom, 1);
  atomic_init(&q->array, a);
  return q;
}
