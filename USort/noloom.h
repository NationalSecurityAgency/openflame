// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Provide substitute definitions for loom functions in case
// usort was configured without parallelism.  Only a subset of the loom
// API is supported here, and the queueing semantics may differ.  In
// fact, usort should never call loom functions in the single-threaded
// case, so these definitions are just to keep the compiler happy.


#ifndef USORT_NOLOOM_H
#define USORT_NOLOOM_H

#include <inttypes.h>
#include <math.h>

#define loom_create(N,...) ((N)!=1 ? LOOM_EXISTS : LOOM_SUCCESS)
#define loom_create_spmd(N,C,A,...) ((N)!=1 ? LOOM_EXISTS : LOOM_SUCCESS)
#define loom_destroy(OPT)

#define LOOM_SERIAL_WARP (2)
#define loom_exists() (2)
#define loom_default_threads() (1)
#define loom_warp_size() (1)
#define loom_thread_id() (0)
#define loom_warp_id() (0)
#define loom_global_size() (1)
#define loom_global_id() (0)

static void loom_enqueue_parallel(int n, void (*f)(void*), void* x, uint64_t o) { (*f)(x); }
static void loom_enqueue_serial(int n, void* (*f)(void*), void* x, uint64_t o) { (*f)(x); }
static void loom_enqueue_internal(void* (*f)(void*), void* x, uint64_t o) { (*f)(x); }

#define Loom_Execute()
#define Loom_Barrier()
#define Loom_Reduce_Integer(VAL,OP) (VAL)
#define Loom_Scan_Integer(VAL,OP) ((OP)==LOOM_OP_AND ? ~INT64_C(0) : \
                                   (OP)==LOOM_OP_MIN ? INT64_MAX :   \
                                   (OP)==LOOM_OP_MAX ? INT64_MIN : INT64_C(0))
#define Loom_Reduce_Floating(VAL,OP) (VAL)
#define Loom_Scan_Floating(VAL,OP) ((OP)==LOOM_OP_MIN ? HUGE_VAL : \
                                    (OP)==LOOM_OP_MAX ? -HUGE_VAL : 0.0)
#define Loom_Broadcast(ID,N,P)
#define Loom_Begin_Serial() (1)

#define loom_wait()
#define loom_end_serial()

// We sometimes use loomify macros to declare the functions being
// loomified, so we cannot do without the actual macros.
#include "noloomify.h"


/*** Start of loom.h extract ***/

#define LOOM_FOREVER        HUGE_VAL

#define LOOM_SUCCESS        0
#define LOOM_EXISTS         1
#define LOOM_CONTEXT        2
#define LOOM_NOLOOM         3
#define LOOM_SYSTEM         4
#define LOOM_PARTIAL        5
#define LOOM_TIMEDOUT       6
#define LOOM_NOTHING        7
#define LOOM_FINISHED       8
#define LOOM_INVALID        9
#define LOOM_MEMORY        10

#define LOOM_POLL_ASSIST    UINT64_C(0x080)
#define LOOM_FREE           UINT64_C(0x100)
#define LOOM_CLEANUP        UINT64_C(0x200)
#define LOOM_BIND           UINT64_C(0x400)
#define LOOM_QUEUE_LIMIT    UINT64_C(0x800)

typedef enum loom_op_t 
  {
    LOOM_OP_ADD, LOOM_OP_OR, LOOM_OP_AND, LOOM_OP_XOR,
    LOOM_OP_MIN, LOOM_OP_MAX
  } loom_op_t;

/*** End of loom.h extract ***/


#endif
