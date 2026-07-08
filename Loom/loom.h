// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_H_INCLUDED
#define LOOM_H_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// define LOOMIFY macros
#include "loomify.h"

#define LOOM_AVAILABLE    UINT64_C(0x001)
#define LOOM_ENTIRE_SET   UINT64_C(0x001)
#define LOOM_CPU_SET      UINT64_C(0x002)
#define LOOM_LOCALITY_SET UINT64_C(0x004)
#define LOOM_POLL_ANY     (0)
#define LOOM_POLL_ASSIST  UINT64_C(0x080)
#define LOOM_FREE         UINT64_C(0x100)
#define LOOM_CLEANUP      UINT64_C(0x200)
#define LOOM_BIND         UINT64_C(0x400)
#define LOOM_OVERSUBSCRIBE UINT64_C(0x800)

#define LOOM_MAX_DEPTH_ 0xF
#define LOOM_MAX_TEAM_  0x3FF
#define LOOM_MAX_LIMIT_ 0xFFFFFFFF
#define LOOM_CLAMP(N,LIMIT) ((N)<0 ? 0 : (N)>(LIMIT) ? (LIMIT) : (N))
#define LOOM_CORE_DEPTH(D)  (LOOM_CLAMP(D,LOOM_MAX_DEPTH_) * UINT64_C(0x1000))
#define LOOM_TEAM_SIZE(T)   (LOOM_CLAMP(T,LOOM_MAX_TEAM_) * UINT64_C(0x10000))
#define LOOM_QUEUE_LIMIT(L) (LOOM_CLAMP(L,LOOM_MAX_LIMIT_) * UINT64_C(0x100000000))

#define LOOM_FOREVER HUGE_VAL

// Return values for loom_exists()
enum {
  LOOM_PARALLEL_WARP = 1,
  LOOM_SERIAL_WARP,
  LOOM_TANGLED_WARP,
};

typedef enum loom_op_t {
  LOOM_OP_ADD = 0,
  LOOM_OP_OR,
  LOOM_OP_AND,
  LOOM_OP_XOR,
  LOOM_OP_MIN,
  LOOM_OP_MAX,
} loom_op_t;

// Creation and Destruction
int loom_create(int n_threads, uint64_t options);
int loom_create_spmd(int n_threads, int argc, char* argv[], uint64_t options);
int loom_create_tangled(int n_threads, uint64_t options);
int loom_destroy(uint64_t options);

// Accessors
int loom_exists(void);
int loom_default_threads(void);
int loom_warp_size(void);
int loom_thread_id(void);
int loom_global_size(void);
int loom_global_id(void);
int loom_warp_id(void);
int loom_threads_per_core(void);
int loom_current_cpu(void);
int loom_get_affinity(uint64_t options, uint64_t cpu_mask[]);
const char* loom_error_string(int);
extern const char loom_version[];

// Operations on Task Queues
void loom_enqueue_parallel(int n, void (*Parallel)(void*), void* arg, uint64_t options);
void loom_enqueue_parallel_with_affinity(int n, void (*Parallel)(void*), void* arg,
        uint64_t options, const uint64_t cpu_mask[]);
void loom_enqueue_serial(int n, void* (*serial)(void*), void* arg, uint64_t options);
void loom_enqueue_tangled(int n, void* (*tangled)(void*), void* arg, uint64_t options);
void loom_ravel(void* (*tangled)(void*), void* arg, uint64_t options);
void loom_wait(void);
void Loom_Execute(void);

// Operations on Result Queues
void* loom_get_result(void);
int loom_poll_result(void** result, double wait, uint64_t options);
void loom_post_result(void* result, uint64_t options);

// Operations for Parallel Tasks
void Loom_Barrier(void);
uint64_t Loom_Reduce_Integer(uint64_t value, loom_op_t op);
uint64_t Loom_Scan_Integer(uint64_t value, loom_op_t op);
double Loom_Reduce_Floating(double value, loom_op_t op);
double Loom_Scan_Floating(double value, loom_op_t op);
void Loom_Broadcast(int source, size_t n_bytes, void* data);
bool Loom_Begin_Serial(void);
int Loom_Split(int color, uint64_t options);
void Loom_Join(void);

// Operations for Serial Tasks
void loom_end_serial(void);
void loom_begin_pattern(uint64_t options);
void loom_end_pattern(void);

// Return codes (for create, destroy, poll)
#define LOOM_SUCCESS   0
#define LOOM_EXISTS    1
#define LOOM_CONTEXT   2
#define LOOM_NOLOOM    3
#define LOOM_SYSTEM    4
#define LOOM_PARTIAL   5
#define LOOM_TIMEDOUT  6
#define LOOM_NOTHING   7
#define LOOM_FINISHED  8
#define LOOM_INVALID   9
#define LOOM_TOOMANY  10

#ifdef __cplusplus
}
#endif
#endif
