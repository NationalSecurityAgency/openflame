// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_FIFO_H
#define LOOM_FIFO_H

#include <stdbool.h>
#include <stddef.h>

typedef struct fifo fifo_t;

#ifndef LOOM_HIDE
#define LOOM_HIDE extern
#endif

LOOM_HIDE fifo_t* fifo_new(size_t initial_capacity);
LOOM_HIDE void    fifo_free(fifo_t* q);
LOOM_HIDE bool    fifo_is_empty(fifo_t* q);
LOOM_HIDE size_t  fifo_length(fifo_t* q);
LOOM_HIDE void*   fifo_peek(fifo_t* q);
LOOM_HIDE void*   fifo_pop(fifo_t* q);
// the only method that requires q != NULL:
LOOM_HIDE void    fifo_push(fifo_t* q, void* item);

#endif
