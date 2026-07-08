// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_PRIVATE_H
#define LOOM_PRIVATE_H

#include <stdatomic.h>
#include <pthread.h>
#include "loom.h"
#include "configure.h"

#ifndef LOOM_HIDE
#define LOOM_HIDE
#define LOOM_HIDE_GLOBAL extern
#else
#define LOOM_HIDE_GLOBAL LOOM_HIDE
#endif

#ifndef MIN
#define MIN(X,Y) ((X) < (Y) ? (X) : (Y))
#endif
#ifndef MAX
#define MAX(X,Y) ((X) > (Y) ? (X) : (Y))
#endif
#define OPT_TO_DEPTH(OPT) (((OPT) / LOOM_CORE_DEPTH(1)) & LOOM_MAX_DEPTH_)
#define OPT_TO_TEAM(OPT)  (((OPT) / LOOM_TEAM_SIZE(1)) & LOOM_MAX_TEAM_)

typedef struct barrier barrier_t;
typedef struct bigtask bigtask_t;
typedef struct context context_t;
typedef struct lcrq lcrq_t;
typedef struct pattern pattern_t;
typedef struct reorg reorg_t;
typedef struct resultq resultq_t;
typedef struct rq_class rq_class_t;
typedef struct role role_t;
typedef struct sleep sleep_t;
typedef struct task task_t;
typedef struct team team_t;
typedef struct warp warp_t;
typedef struct warp_class warp_class_t;
typedef struct xtask xtask_t;
typedef _Atomic int64_t counter_t;


/*** Major Data Types ***/

typedef union task_func {
  void* (*serial)(void*);
  void  (*Parallel)(void*);
  void* (*tangled)(void*);
} task_func_t;

// Thread-specific data maintained by Loom
struct context {
  int thread_id;
  int global_id;
  warp_t* warp;
  counter_t* children;  // number of unfinished subtasks
  void* taskq;          // can be NULL (lazy creation)
  void* poolq;          // can be NULL
  resultq_t* resultq;   // can be NULL
  resultq_t* parentq;   // NULL only if root warp
  context_t* restore;   // used by Split/Join and Begin/end
};

struct resultq {
  const rq_class_t* methods;
};

struct task {
  uint16_t zero;
  int16_t warp_type;
  int n_threads;
  task_func_t func;
  void* arg;
  uint64_t options;
};

struct warp {
  const warp_class_t* methods;
  int type;
  int size;
  int warp_id;
  int depth;      // negative => undefined; otherwise divides the size
  int width;      // size / depth, if depth > 0
  int team_size;  // for upcoming subtasks
  sleep_t* dorm;  // for reducing core depth
  team_t* teams;  // array of team_t
};


/*** Minor Data Types ***/

// A 'bigtask' is a task for more than one thread.  It comes with
// an entrance barrier of sorts (an atomic pointer to the warp, set
// by the last thread to join and waited on by the others), and an
// exit counter to elect the thread that will dispose of the task.
struct bigtask {
  struct augmented_task {
    task_t task;
    int n_teams;
    warp_t* _Atomic warp;
  } _;
  char pad[L1D_LINESIZE - sizeof(struct augmented_task) % L1D_LINESIZE];
  atomic_int complete;
  uint16_t iota[];
};

// A common type of result queue
struct lcrq {
  resultq_t rq;
  struct mpdq * mpdq;
  int thread_id;
};

struct pattern {
  int depth;
  int team_size;
  int width;
};

struct role {
  int team_id;
  int worker_id;
};

// The team communication mechanism
struct team {
  counter_t counter;
  char pad1[L1D_LINESIZE - sizeof(counter_t)];
  // Information that a team member needs to execute a task
  struct team_work {
    task_t* task;  // always a bigtask
    int team_id;
  } _;
  char pad2[L1D_LINESIZE - sizeof(struct team_work)];
};

// Methods for a warp
struct warp_class {
  void (*init)(context_t* self, warp_t* warp);
  void (*enter)(context_t* self, task_t* task);
  void (*dispose)(context_t* self);
  void (*enqueue)(context_t* self, task_t* task);
  void (*ravel)(context_t* self, task_t* task);
  bool (*assist)(context_t* self);
  void (*close)(context_t* self);
  void (*work)(context_t* self);
  void (*free)(warp_t* warp);
};

// Methods for a result queue (FIFO of non-NULL void* pointers)
typedef struct rq_class {
  void* (*dequeue)(resultq_t* self);  // returns NULL if empty
  void  (*enqueue)(resultq_t* self, void* item);
  void  (*free)(resultq_t* self);
} rq_class_t;


/*** Various Functions ***/

// General functions
LOOM_HIDE void loom_setup(void);
LOOM_HIDE context_t* loom_new_context(int thread_id, int global_id,
                                      warp_t* warp, resultq_t* parentq);

// Barrier functions
LOOM_HIDE barrier_t* barrier_new(int n_threads);
LOOM_HIDE void barrier_await(barrier_t* barrier, int id,
                             void (*critical)(void*), void* arg);
LOOM_HIDE void barrier_free(barrier_t* barrier);

LOOM_HIDE reorg_t* reorg_new(int n_threads);
LOOM_HIDE void reorg_begin(reorg_t* reorg);
LOOM_HIDE void reorg_await(reorg_t* reorg, int id);
LOOM_HIDE void reorg_free(reorg_t* reorg);

// Dormitory functions
LOOM_HIDE sleep_t* dorm_new(int n_beds);
LOOM_HIDE void dorm_sleep(sleep_t* dorm);
LOOM_HIDE void dorm_awaken(sleep_t* dorm);
LOOM_HIDE void dorm_free(sleep_t* dorm);

// Error-handling functions
enum {
  loom_warn_ROOTPOST = 0,
  loom_warn_NOPATTERN,
  loom_warn_EXTRAPATTERN,
  loom_warn_DISAGREE,
  loom_warn_BIGDEPTH,
  loom_warn_NODEPTH,
  loom_warn_LOWDEPTH,
  loom_warn_WRONGTEAM,
  loom_warn_BIGTEAM,
  loom_warn_BADSPLIT,
  loom_warn_BADHEXSTRING,
  loom_warn_BADOPTIONS,
  loom_warn_NOAFFINITY,
  loom_warn_BADMASK,
  loom_warn_LIMIT,
};
LOOM_HIDE void loom_warn(int warning);
LOOM_HIDE void loom_abort(const char* format, ...);
LOOM_HIDE void loom_pcheck(int error, const char* name);

// Result queue functions
LOOM_HIDE resultq_t* lcrq_new(int n_threads, int thread_id);


/*** Task Functions ***/

LOOM_HIDE task_t* task_new(task_t* data, const warp_t* warp);
LOOM_HIDE xtask_t* xtask_new(task_t* task, lcrq_t* parentq, counter_t* complete);
LOOM_HIDE int task_get_teams(const task_t* task);

LOOM_HIDE void worker_execute(context_t* my, resultq_t* rq, int warp_id,
                              task_t* task, int team_id, int worker_id);
LOOM_HIDE void team_execute(context_t* my, resultq_t* rq, int warp_id,
                            task_t* task, int team_id, team_t* team);


/*** Team Functions ***/

LOOM_HIDE void warp_make_teams(warp_t* warp);
// team_launch does nothing if team == NULL
LOOM_HIDE void team_launch(team_t* team, task_t* task, int team_id);
LOOM_HIDE void team_await(team_t* team, uint64_t value);
LOOM_HIDE void warp_free_teams(warp_t* warp);


/*** Warp Functions ***/

LOOM_HIDE warp_t* warp_new(warp_t* parent, task_t* task, int warp_id);
// The following functions initialize the warp_id to 0
LOOM_HIDE warp_t* warp_new_serial(warp_t* parent, int n_threads, uint64_t options);
LOOM_HIDE warp_t* warp_new_parallel(warp_t* parent, int n_threads, uint64_t options);
LOOM_HIDE warp_t* warp_new_tangled(warp_t* parent, int n_threads, uint64_t options);

LOOM_HIDE pattern_t warp_initial_pattern(warp_t* parent, int n_threads, uint64_t options);

// Finish executing the parallel task associated with the given context
LOOM_HIDE void Parallel_Finish(context_t* self);

// Set up teams if necessary
LOOM_HIDE void serial_organize(warp_t* warp);

// Initialize the total number of subtasks in a tangled warp to n_tasks
LOOM_HIDE void tangled_inherit(warp_t* warp, size_t n_tasks);

// Execute an extended task within a tangled warp
LOOM_HIDE void entangle_task(context_t* self, xtask_t* xtask);


/*** Loom Global State ***/

LOOM_HIDE_GLOBAL atomic_int loom_root_size;
LOOM_HIDE_GLOBAL pthread_key_t loom_key;

#endif
