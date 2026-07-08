// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <stdlib.h>
#include "configure.h"
#include "queue/fifo.h"

#define MAX_GROWTH 4096
#ifndef MIN
#define MIN(x,y) ((x) < (y) ? (x) : (y))
#endif

struct fifo {
  size_t head;
  size_t tail;
  size_t capacity;
  void** data;
};

static inline size_t
advance(fifo_t* q, size_t index)
{
  index += 1;
  return (index == q->capacity) ? 0 : index;
}

static inline bool
fifo_is_full(fifo_t* q)
{
  return advance(q, q->head) == q->tail;
}

static void
fifo_grow(fifo_t* q)
{
  size_t growth = MIN(q->capacity, MAX_GROWTH);
  size_t new_capacity = q->capacity + growth;
  q->data = loom_realloc(q->data, new_capacity * sizeof(void*));
  assert(q->data != NULL);

  // probably need to shift items to maintain circularity
  if (q->head < q->tail) {
    size_t new_tail = q->tail + growth;
    for (int i = (q->capacity - q->tail) - 1; i >= 0; i--)
      q->data[new_tail + i] = q->data[q->tail + i];
    q->tail = new_tail;
  }

  q->capacity = new_capacity;
}


/*** Public API ***/

LOOM_HIDE fifo_t*
fifo_new(size_t initial_capacity)
{
  fifo_t* q = loom_malloc(sizeof(*q));
  assert(q != NULL);
  *q = (fifo_t) { .capacity = initial_capacity };
  q->data = loom_malloc(initial_capacity * sizeof(void*));
  assert(q->data != NULL);
  return q;
}

LOOM_HIDE void
fifo_free(fifo_t* q)
{
  if (q != NULL) {
    loom_free(q->data);
    loom_free(q);
  }
}

LOOM_HIDE bool
fifo_is_empty(fifo_t* q)
{
  return (q == NULL) || (q->head == q->tail);
}

LOOM_HIDE size_t
fifo_length(fifo_t* q)
{
  if (q == NULL)
    return 0;
  size_t top = q->head + ((q->head < q->tail) ? q->capacity : 0);
  return top - q->tail;
}

LOOM_HIDE void*
fifo_peek(fifo_t* q)
{
  if (fifo_is_empty(q))
    return NULL;
  return q->data[q->tail];
}

LOOM_HIDE void*
fifo_pop(fifo_t* q)
{
  if (fifo_is_empty(q))
    return NULL;
  void* item = q->data[q->tail];
  q->tail = advance(q, q->tail);
  return item;
}

LOOM_HIDE void
fifo_push(fifo_t* q, void* item)
{
  assert(item != NULL);
  if (fifo_is_full(q))
    fifo_grow(q);
  q->data[q->head] = item;
  q->head = advance(q, q->head);
}
