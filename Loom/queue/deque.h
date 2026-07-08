// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_DEQUE_H
#define LOOM_DEQUE_H

#include <stddef.h>

typedef struct deque deque_t;

// An implementation of the work-stealing deque of Chase and Lev, as
// presented in the paper by Le, Pop, Cohen, and Nardelli.  Only the
// owner thread can push and pop from the "bottom" of the deque
// (double-ended queue), but any thread can try to steal from the "top".
//
// We have added a function that the owner can use to estimate the
// number of items currently in the deque.  (It's only an upper bound
// due to the possibility of concurrent steals.)

#ifndef LOOM_HIDE
#define LOOM_HIDE extern
#endif

LOOM_HIDE deque_t* deque_new(void);
LOOM_HIDE void     deque_free(deque_t* q);
LOOM_HIDE void     deque_push(deque_t* q, void* item);
LOOM_HIDE void*    deque_pop(deque_t* q);
LOOM_HIDE size_t   deque_size(deque_t* q);
LOOM_HIDE void*    deque_steal(deque_t* q);

#endif
