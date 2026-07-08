// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_MPDQ_H
#define LOOM_MPDQ_H

typedef struct mpdq mpdq_t;

// The multipolarity dualqueue (MPDQ) of Izraelevitz and Scott is an
// efficient, unbounded concurrent queue in which the enqueue always
// succeeds (barring memory overflow) and the dequeue operation, if it
// finds no enqueued item, adds a reservation and busy-waits on it.
// The MPDQ can only hold non-NULL items.
//
// We have enhanced the API with a try_dequeue operation that immediately
// returns NULL if the queue is found to be empty.  This operation only
// works if there is a single consumer (dequeuing) thread; otherwise it
// may block.

#ifndef LOOM_HIDE
#define LOOM_HIDE extern
#endif

LOOM_HIDE mpdq_t* mpdq_new(int n_threads);
LOOM_HIDE void    mpdq_free(mpdq_t* dq);
LOOM_HIDE void    mpdq_enqueue(mpdq_t* dq, void* item, int thread_id);
LOOM_HIDE void*   mpdq_dequeue(mpdq_t* dq, int thread_id);
LOOM_HIDE void*   mpdq_try_dequeue(mpdq_t* dq, int thread_id);

#endif
