// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#define _POSIX_C_SOURCE 200112L
#include <assert.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "configure.h"
#include "busy-wait.h"
#include "queue/fifo.h"
#include "queue/mpdq.h"

#ifndef MAX
#define MAX(x,y) ((x) > (y) ? (x) : (y))
#endif
#ifndef MIN
#define MIN(x,y) ((x) < (y) ? (x) : (y))
#endif


/*** Waiting for data to be enqueued ***/

typedef struct mpdq_waiter {
  _Atomic bool flag;
  void*        data;
} mpdq_waiter_t;

static void
mpdq_waiter_init(mpdq_waiter_t* waiter)
{
  waiter->data = NULL;
  atomic_init(&waiter->flag, false);
}

static void
mpdq_waiter_satisfy(mpdq_waiter_t* waiter, void* data)
{
  waiter->data = data;
  atomic_store_explicit(&waiter->flag, true, memory_order_release);
}

static void*
mpdq_waiter_wait(mpdq_waiter_t* waiter)
{
  BUSY_WAIT_UNTIL(atomic_load_explicit(&waiter->flag, memory_order_acquire));
  return waiter->data;
}


/*** Subsidary concurrent ring queues (CRQ) ***/

#define STARVATION_LIMIT 2

typedef struct slot {
  uint64_t packed_index;
  void *   value;
} slot_t;

typedef struct padded_slot {
  _Atomic slot_t slot;
  char           pad[L1D_LINESIZE - sizeof(_Atomic slot_t)];
} padded_slot_t;

#define SAFE   (UINT64_C(1) << 63)
#define UNSAFE (UINT64_C(0))

#define POLARITY_MASK (UINT64_C(1) << 62)
#define POLARITY_DATA UINT64_C(0)
#define POLARITY_ANTI POLARITY_MASK

#define CLOSING   (UINT64_C(1) << 63)
#define ABANDONED (UINT64_C(1) << 63)

#define IS_SAFE(x)      ((x) & SAFE)
#define GET_POLARITY(x) ((x) & POLARITY_MASK)
#define GET_INDEX(x)    ((x) & ~(SAFE | POLARITY_MASK))

typedef struct mp_crq mp_crq;
struct mp_crq {
  _Atomic uint64_t data;
  char             pad1[L1D_LINESIZE - sizeof(_Atomic uint64_t)];

  _Atomic uint64_t antidata;
  char             pad2[L1D_LINESIZE - sizeof(_Atomic uint64_t)];

  _Atomic uint64_t closed;
  char             pad3[L1D_LINESIZE - sizeof(_Atomic uint64_t)];

  _Atomic uint64_t abandoned;
  char             pad4[L1D_LINESIZE - sizeof(_Atomic uint64_t)];

  mp_crq * _Atomic next;
  char             pad5[L1D_LINESIZE - sizeof(mp_crq * _Atomic)];

  size_t           ring_size;
  char             pad6[L1D_LINESIZE - sizeof(size_t)];

  // TODO: is padded_slot_t slower than using slot_t directly?
  padded_slot_t ring[];
};

typedef struct mp_crq_counted {
  mp_crq*  crq;
  uint64_t counter;
} mp_crq_counted;

enum {
  MP_CRQ_SUCCESS,
  MP_CRQ_WAIT,
  MP_CRQ_CLOSED,
  MP_CRQ_EMPTY,
};

// some 16-byte atomic operations

#if defined(__llvm__) || !defined(__GNUC__) || !defined(__x86_64__)

#define atomic_load_slot atomic_load
#define atomic_load_pair atomic_load
#define atomic_store_slot atomic_store
#define atomic_store_pair atomic_store
#define atomic_cas_slot atomic_compare_exchange_strong
#define atomic_cas_pair atomic_compare_exchange_strong

#else

// provide explicit implementations to avoid use of libatomic

static inline slot_t
atomic_load_slot(_Atomic slot_t * p)
{
  slot_t y = { 0, NULL };
  __asm__("lock cmpxchg16b %0"
          : "+m"(*p), "+a"(y.packed_index), "+d"(y.value)
          : "b"(UINT64_C(0)), "c"(NULL));
  return y;
}

static inline mp_crq_counted
atomic_load_pair(_Atomic mp_crq_counted * p)
{
  mp_crq_counted y = { NULL, 0 };
  __asm__("lock cmpxchg16b %0"
          : "+m"(*p), "+a"(y.crq), "+d"(y.counter)
          : "b"(NULL), "c"(UINT64_C(0)));
  return y;
}

static inline bool
atomic_cas_slot(_Atomic slot_t * p, slot_t * q, slot_t s)
{
  slot_t y = *q;
  bool ok;
  __asm__("lock cmpxchg16b %0"
          : "+m"(*p), "+a"(y.packed_index), "+d"(y.value), "=@ccz"(ok)
          : "b"(s.packed_index), "c"(s.value));
  if (!ok)
    *q = y;
  return ok;
}

static inline bool
atomic_cas_pair(_Atomic mp_crq_counted * p,
                mp_crq_counted * q, mp_crq_counted s)
{
  mp_crq_counted y = *q;
  bool ok;
  __asm__("lock cmpxchg16b %0"
          : "+m"(*p), "+a"(y.crq), "+d"(y.counter), "=@ccz"(ok)
          : "b"(s.crq), "c"(s.counter));
  if (!ok)
    *q = y;
  return ok;
}

// The 'store' functions are only used for initialization and need not be
// maximally efficient.

static inline void
atomic_store_slot(_Atomic slot_t * p, slot_t s)
{
  slot_t y = atomic_load_slot(p);
  while (! atomic_cas_slot(p, &y, s))
    ;
}

static inline void
atomic_store_pair(_Atomic mp_crq_counted * p, mp_crq_counted s)
{
  mp_crq_counted y = atomic_load_pair(p);
  while (! atomic_cas_pair(p, &y, s))
    ;
}


#endif

static mp_crq*
mp_crq_new(size_t ring_size)
{
  // ring_size must be a power of two
  assert(ring_size > 0 && (ring_size & (ring_size - 1)) == 0);
  mp_crq* crq;
  void* crq_mem;
  const size_t crq_size = sizeof(mp_crq) + ring_size * sizeof(*crq->ring);
  if (loom_posix_memalign(&crq_mem, L1D_LINESIZE, crq_size) != 0)
    return NULL;
  crq = crq_mem;
  memset(crq, 0, crq_size);
  crq->ring_size = ring_size;
  for (size_t i = 0; i < ring_size; i++) {
    slot_t blank = { .packed_index = SAFE | POLARITY_DATA | i, .value = NULL };
    atomic_store_slot(&crq->ring[i].slot, blank);
  }
  return crq;
}

static void
mp_crq_free(mp_crq* crq)
{
  loom_free(crq);
}

static uint64_t
mp_crq_discovered_closing(mp_crq* crq)
{
  uint64_t already_closed = atomic_load(&crq->closed);
  if (already_closed & CLOSING)
    return already_closed & ~CLOSING;

  atomic_fetch_or(&crq->data, CLOSING);
  atomic_fetch_or(&crq->antidata, CLOSING);

  uint64_t data_index = atomic_load(&crq->data);
  uint64_t anti_index = atomic_load(&crq->antidata);
  uint64_t new_closed = CLOSING | MAX(data_index & ~CLOSING, anti_index & ~CLOSING);
  uint64_t zero = 0;
  atomic_compare_exchange_strong(&crq->closed, &zero, new_closed);
  return atomic_load(&crq->closed) & ~CLOSING;
}

static int
mp_crq_denqueue(mp_crq* crq, void* arg, uint64_t polarity, void** result)
{
  size_t           ring_size = crq->ring_size;
  int              starvation = 0;
  _Atomic uint64_t *my_counter = polarity ? &crq->antidata : &crq->data;
  _Atomic uint64_t *their_counter = polarity ? &crq->data : &crq->antidata;

  while (true) {
    uint64_t p_index = atomic_fetch_add(my_counter, 1);
    uint64_t p_closing = p_index & CLOSING;
    p_index &= ~CLOSING;

    if (p_closing) {
      uint64_t close_index = mp_crq_discovered_closing(crq);
      if (close_index <= p_index)
        return (close_index < (atomic_load(their_counter) & ~CLOSING))
          ? MP_CRQ_EMPTY : MP_CRQ_CLOSED;
    }

    _Atomic slot_t* slot = &crq->ring[p_index & (ring_size - 1)].slot;

    while (true) {
      slot_t current_slot = atomic_load_slot(slot);
      uint64_t packed = current_slot.packed_index;
      uint64_t safe          = IS_SAFE(packed);
      uint64_t slot_polarity = GET_POLARITY(packed);
      uint64_t index         = GET_INDEX(packed);
      void* value            = current_slot.value;

      if (value != NULL) {
        if (index == p_index && slot_polarity != polarity) {
          slot_t new_slot = { safe | slot_polarity | (p_index + ring_size), NULL };
          if (atomic_cas_slot(slot, &current_slot, new_slot)) {
            if (polarity == POLARITY_ANTI)
              *result = value;
            else
              mpdq_waiter_satisfy((mpdq_waiter_t*) value, arg);
            return MP_CRQ_SUCCESS;
          }
        }
        else {
          // failed to dequeue; signal slot unsafe to prevent opposite operation
          slot_t new_slot = {  UNSAFE | slot_polarity | index, value };
          if (atomic_cas_slot(slot, &current_slot, new_slot))
            break;
        }
      }
      else {
        // slot is empty; try to enqueue ourself
        if (!safe)
          break;  // try the next index
        slot_t new_slot = { SAFE | polarity | p_index, arg };
        if (atomic_cas_slot(slot, &current_slot, new_slot))
          return polarity ? MP_CRQ_WAIT : MP_CRQ_SUCCESS;
      }
      // a compare_exchange has failed; try again (inner while loop)
    }

    bool frustrated = (++starvation > STARVATION_LIMIT);
    int64_t index_diff = (int64_t)p_index -
      (int64_t)(atomic_load(their_counter) & ~CLOSING);
    if (index_diff < 0)
      index_diff = -index_diff;

    if (!p_closing && (index_diff >= (int64_t)ring_size || frustrated)) {
      atomic_fetch_or(my_counter, CLOSING);
      uint64_t close_index = mp_crq_discovered_closing(crq);
      if (close_index <= p_index)
        return (close_index < (atomic_load(their_counter) & ~CLOSING))
          ? MP_CRQ_EMPTY : MP_CRQ_CLOSED;
    }
  }
}


/*** Multipolarity Dualqueues (MPDQ) ***/

typedef struct per_thread_cleanup {
  // NOTE: retired is not allocated during mpdq_new() to save time in that
  // allocation! It is lazily allocated as needed in mpdq_retire().
  fifo_t *retired;
  char  pad1[L1D_LINESIZE - sizeof(fifo_t*)];

  _Atomic uint64_t hazard;
  char             pad2[L1D_LINESIZE - sizeof(_Atomic uint64_t)];
} per_thread_cleanup_t;

struct mpdq {
  _Atomic mp_crq_counted data_ptr;
  char                   pad1[L1D_LINESIZE - sizeof(_Atomic mp_crq_counted)];

  _Atomic mp_crq_counted anti_ptr;
  char                   pad2[L1D_LINESIZE - sizeof(_Atomic mp_crq_counted)];

  int  thread_count;
  char pad3[L1D_LINESIZE - sizeof(int)];

  per_thread_cleanup_t per_thread[];
};

// Paper used a fixed size of 2048 for each ring buffer.  This results in slow
// allocation, and we probably don't need queues that big for every task.
// Instead we start with small ring and double its size each time we need a
// new one, up to the limit of 2048.
#define INITIAL_CRQ_SIZE 8
#define MAXIMUM_CRQ_SIZE 2048

LOOM_HIDE mpdq_t*
mpdq_new(int n_threads)
{
  assert(n_threads >= 1);
  const size_t dq_size = sizeof(mpdq_t) + n_threads * sizeof(per_thread_cleanup_t);
  void *dq_mem;
  if (loom_posix_memalign(&dq_mem, L1D_LINESIZE, dq_size) != 0)
    return NULL;
  mpdq_t* dq = dq_mem;
  memset(dq, 0, dq_size);

  mp_crq_counted initial = { .crq = mp_crq_new(INITIAL_CRQ_SIZE) };
  atomic_store_pair(&dq->data_ptr, initial);
  atomic_store_pair(&dq->anti_ptr, initial);
  dq->thread_count = n_threads;
  for (int i = 0; i < n_threads; i++)
    dq->per_thread[i].hazard = UINT64_MAX;
  return dq;
}

LOOM_HIDE void
mpdq_free(mpdq_t* dq)
{
  if (dq == NULL)
    return;

  mp_crq_counted data = atomic_load_pair(&dq->data_ptr);
  mp_crq_counted anti = atomic_load_pair(&dq->anti_ptr);
  mp_crq* oldest = (data.counter < anti.counter) ? data.crq : anti.crq;
  while (oldest != NULL) {
    mp_crq* next = oldest->next;
    mp_crq_free(oldest);
    oldest = next;
  }

  for (int i = 0; i < dq->thread_count; i++) {
    if (dq->per_thread[i].retired == NULL)
      continue;
    fifo_t* q = dq->per_thread[i].retired;
    mp_crq* crq;
    while ((crq = fifo_pop(q)) != NULL)
      mp_crq_free(crq);
    fifo_free(q);
  }

  loom_free(dq);
}

static void
mpdq_retire(mpdq_t* dq, mp_crq* crq, int thread_id)
{
  uint64_t min_hazard = UINT64_MAX;
  for (int i = 0; i < dq->thread_count; i++) {
    uint64_t hazard = atomic_load(&dq->per_thread[i].hazard);
    min_hazard = MIN(min_hazard, hazard);
  }

  fifo_t* retired = dq->per_thread[thread_id].retired;
  if (min_hazard > (crq->abandoned & ~ABANDONED)) {
    mp_crq_free(crq);
    if (retired == NULL)
      return;
  }
  else {
    if (retired == NULL) {
      retired = fifo_new(8);
      dq->per_thread[thread_id].retired = retired;
    }
    fifo_push(retired, crq);
  }

  mp_crq* old_crq;
  while ((old_crq = fifo_peek(retired)) != NULL) {
    // give up if another thread may still be using old_crq
    if (min_hazard <= (old_crq->abandoned & ~ABANDONED))
      return;
    mp_crq_free(old_crq);
    fifo_pop(retired);
  }
}

static void*
mpdq_denqueue(mpdq_t* dq, void* arg, uint64_t polarity, int thread_id)
{
  _Atomic mp_crq_counted* my_ptr = (polarity) ? &dq->anti_ptr : &dq->data_ptr;

  while (true) {
    mp_crq_counted my = atomic_load_pair(my_ptr);
    atomic_store(&dq->per_thread[thread_id].hazard, my.counter);
    mp_crq* ring = my.crq;
    void* v_result = NULL;
    int v = mp_crq_denqueue(ring, arg, polarity, &v_result);

    if (v != MP_CRQ_CLOSED && v != MP_CRQ_EMPTY) {
      if (polarity == POLARITY_DATA)
        return NULL;  // data has been enqueued
      if (v == MP_CRQ_WAIT)
        return mpdq_waiter_wait((mpdq_waiter_t*) arg);
      // we're antidata and got back already-enqueued data
      assert(v_result != NULL);
      return v_result;
    }

    if (v == MP_CRQ_EMPTY) {
      uint64_t new_abandoned = ABANDONED | my.counter;
      uint64_t zero = 0;
      if (atomic_compare_exchange_strong(&ring->abandoned, &zero, new_abandoned))
        mpdq_retire(dq, ring, thread_id);
    }

    // ring is closed; advance to next or create one
    if (ring->next == NULL) {
      size_t  new_size = MIN(2 * ring->ring_size, MAXIMUM_CRQ_SIZE);
      mp_crq* new_ring = mp_crq_new(new_size);
      v = mp_crq_denqueue(new_ring, arg, polarity, &v_result);

      mp_crq* expected = NULL;
      if (atomic_compare_exchange_strong(&ring->next, &expected, new_ring)) {
        mp_crq_counted new_counted = { .crq = new_ring, .counter = my.counter + 1 };
        // if this CAS fails, another thread swapped our ring->next into *my_ptr already
        (void) atomic_cas_pair(my_ptr, &my, new_counted);
        if (polarity == POLARITY_DATA)
          return NULL;
        return mpdq_waiter_wait((mpdq_waiter_t*) arg);
      }
      else
        mp_crq_free(new_ring);
      // start over!
    }
    else {
      // try to advance, then start over
      mp_crq_counted new_counted = { .crq = ring->next, .counter = my.counter + 1 };
      (void) atomic_cas_pair(my_ptr, &my, new_counted);
    }
  }
}

LOOM_HIDE void
mpdq_enqueue(mpdq_t* dq, void* item, int thread_id)
{
  assert(item != NULL);
  (void) mpdq_denqueue(dq, item, POLARITY_DATA, thread_id);
}

LOOM_HIDE void*
mpdq_dequeue(mpdq_t* dq, int thread_id)
{
  mpdq_waiter_t waiter;
  mpdq_waiter_init(&waiter);
  return mpdq_denqueue(dq, &waiter, POLARITY_ANTI, thread_id);
}

LOOM_HIDE void*
mpdq_try_dequeue(mpdq_t* dq, int thread_id)
{
  // This implementation is inefficient because this thread touches two
  // locations with the opposite polarity, tending to cause cache misses.
  mp_crq_counted data = atomic_load_pair(&dq->data_ptr);
  mp_crq_counted anti = atomic_load_pair(&dq->anti_ptr);
  if (data.counter < anti.counter)
    return NULL;
  if (data.counter == anti.counter) {
    assert(anti.crq == data.crq);
    mp_crq* crq = anti.crq;
    uint64_t data_index = atomic_load(&crq->data) & ~CLOSING;
    uint64_t anti_index = atomic_load(&crq->antidata) & ~CLOSING;
    if (data_index <= anti_index)
      return NULL;
  }
  return mpdq_dequeue(dq, thread_id);
}
