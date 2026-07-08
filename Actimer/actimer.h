// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.

// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


#ifdef __cplusplus
extern "C" {
#endif

#ifndef ACTIMER_CONCAT1
#  define ACTIMER_CONCAT1(X,Y)  ACTIMER_CONCAT2(X,Y)
#  define ACTIMER_CONCAT2(X,Y)  X ## Y
#endif



/********** Process the arguments of this header file **********/

#ifndef ACTIMER_MODULE_NAME
#  error "Must #define ACTIMER_MODULE_NAME for every individual module."
#endif

#undef ACTIMER_SHARED_
#ifdef ACTIMER_SHARED
#  define ACTIMER_SHARED_ 1
#else
#  define ACTIMER_SHARED_ 0
#endif

#undef ACTIMER_PTHREADS_
#if defined(ACTIMER_PTHREADS) && (ACTIMER_PTHREADS == 0)
#  define ACTIMER_PTHREADS_ 0
#else
#  define ACTIMER_PTHREADS_ 1
#endif

#undef ACTIMER_LOCAL_
#if !defined(ACTIMER_MODULE_DETAIL)
#  define ACTIMER_LOCAL_ 0       // no access to module detail
#else
#  if ACTIMER_MODULE_DETAIL + 1 < 1
#    define ACTIMER_LOCAL_ 1     // module detail defined elsewhere
#  elif ACTIMER_MODULE_DETAIL + 1 > 1
#    define ACTIMER_LOCAL_ 2     // module detail defined here
#  elif ACTIMER_CONCAT1(1,ACTIMER_MODULE_DETAIL) > 1
#    define ACTIMER_LOCAL_ 2     // also defined here (explicit 0)
#  else
#    define ACTIMER_LOCAL_ 1     // defined elsewhere (empty expansion)
#  endif
#endif



/********** Make all module-independent declarations **********/

#ifndef ACTIMER_ONCE_PER_FILE_
#define ACTIMER_ONCE_PER_FILE_

#include <inttypes.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/time.h>
#include "bitops.h"

#ifdef __GNUC__
#define ACTIMER_NOWARN_ __attribute__ ((unused))
#define ACTIMER_DEPRECATED_ __attribute__ ((deprecated))
#else
#define ACTIMER_NOWARN_
#define ACTIMER_DEPRECATED_
#endif

typedef struct actimer_t         actimer_t;
typedef struct actimer_context_t actimer_context_t;
typedef struct actimer_sketch_t  actimer_sketch_t;
typedef struct actimer_stats_t   actimer_stats_t;
typedef struct actimer_thread_t  actimer_thread_t;
typedef union  actimer_anchor_t  actimer_anchor_t;
typedef struct actimer_action_t  actimer_action_t;


/*** Public API: Global Functions ***/

extern void   actimer_accumulate_all_modules (void);
extern void   actimer_erase_all_modules (void);
extern void   actimer_release_all_modules (void);
extern void   actimer_cleanup (void);
extern void   actimer_erase_all_totals (void);
extern int    actimer_limit_all_detail (int level);
extern double actimer_measure_tick (int cputime);
extern void   actimer_summarize (FILE* file);
typedef int (actimer_printer_f)(void* target, const char* format, ...);
extern void   actimer_summarize_general (actimer_printer_f* gprintf, void* file);
extern const char actimer_version[];

// For experts only
extern actimer_thread_t* actimer_acquire_totals ( double times[3] );
extern void actimer_print_summary (actimer_printer_f* gprintf, void* file, const char* tag,
                                   actimer_context_t* base, actimer_stats_t* stats,
                                   int which, double times[3]);
extern void actimer_release_totals (actimer_thread_t* totals, bool reset);


/*** Public API: Local Functions (Macros) ***/

#define ACTIMER_MAX_TIMERS    256
#define ACTIMER_DEFAULT_TIMERS 64
#define ACTIMER_UNUSED  0
#define ACTIMER_RUNNING 1
#define ACTIMER_STOPPED 2
#define ACTIMER_SIZEOF(n) (sizeof(actimer_context_t) + (n)*sizeof(actimer_t))

enum {
  actimer_INIT_REQ = 0, actimer_START_REQ, actimer_STOP_REQ, actimer_SWITCH_REQ,
    actimer_FREE_REQ, actimer_ERASE_REQ,
  actimer_TIME_GET = 0, actimer_WORK_GET, actimer_INCL_GET, actimer_EXCL_GET,
    actimer_TOTAL_GET,
  actimer_STATE_INQ = 0, actimer_DETAIL_INQ,
  actimer_NAME_TOT = 0, actimer_ACCUM_TOT, actimer_FREE_TOT, actimer_ERASE_TOT,
};

#define actimer_initialize(TNUM,PTR) \
  ((void) ACTIMERCTL(actimer_INIT_REQ, TNUM, PTR, 0, 0))
#define actimer_start(TNUM,DETAIL) \
  ACTIMERCTL(actimer_START_REQ, TNUM, (void*)ACTIMER_MAKE_STR(TNUM), DETAIL, 0)
#define actimer_stop(TNUM,DETAIL,WORKDONE) \
  ACTIMERCTL(actimer_STOP_REQ, TNUM, (void*)ACTIMER_MAKE_STR(TNUM), DETAIL, WORKDONE)
#define actimer_switch(TNUM,DETAIL,WORKTODO) \
  ACTIMERCTL(actimer_SWITCH_REQ, TNUM, (void*)ACTIMER_MAKE_STR(TNUM), DETAIL, WORKTODO)
#define actimer_start_named(TNUM,DETAIL,TNAME) \
  ACTIMERCTL(actimer_START_REQ, TNUM, (void*)(TNAME), DETAIL, 0)
#define actimer_release() \
  ((void) ACTIMERCTL(actimer_FREE_REQ, 0, NULL, 0, 0))
#define actimer_erase() \
  ((void) ACTIMERCTL(actimer_ERASE_REQ, 0, NULL, 0, 0))

#define actimer_get_time(TNUM) \
  ACTIMERGET(actimer_TIME_GET, TNUM, NULL, NULL)
#define actimer_get_work(TNUM) \
  ACTIMERGET(actimer_WORK_GET, TNUM, NULL, NULL)
#define actimer_get_data(EXCL, TIMES, WORKS) \
  ACTIMERGET(actimer_INCL_GET + !!(EXCL), 0, TIMES, WORKS)
#define actimer_get_time_total(TNUM) \
  ACTIMERGET(actimer_TOTAL_GET + actimer_TIME_GET, TNUM, NULL, NULL)
#define actimer_get_work_total(TNUM) \
  ACTIMERGET(actimer_TOTAL_GET + actimer_WORK_GET, TNUM, NULL, NULL)
#define actimer_get_data_total(EXCL, TIMES, WORKS) \
  ACTIMERGET(actimer_TOTAL_GET + actimer_INCL_GET + !!(EXCL), 0, TIMES, WORKS)

// INQ requests (no initialization)
#define actimer_inquire(TNUM)  ACTIMERINQ(actimer_STATE_INQ, TNUM)
#define actimer_set_module_detail(DETAIL)  ACTIMERINQ(actimer_DETAIL_INQ, DETAIL)

// TOT requests (touching process-wide data)
#define actimer_get_name(TNUM,PTR)  ACTIMERTOT(actimer_NAME_TOT, TNUM, PTR)
#define actimer_accumulate()        ACTIMERTOT(actimer_ACCUM_TOT, 0, NULL)
#define actimer_release_total()     ACTIMERTOT(actimer_FREE_TOT, 0, NULL)
#define actimer_erase_total()       ACTIMERTOT(actimer_ERASE_TOT, 0, NULL)

// Loomified requests
#define loom_actimer_launch_(REQ, TNUM, DETAIL, WORK) \
  do { \
    actimer_action_t _actimer_blob = { & ACTIMERCTL, REQ, TNUM, \
      (void*) ACTIMER_MAKE_STR(TNUM), DETAIL, WORK }; \
    loom_enqueue_parallel(loom_warp_size(), &_actimer_unmarshal, \
                          &_actimer_blob, 0); \
    loom_wait(); \
  } while (0)
#define loom_actimer_start(TNUM, DETAIL) \
  loom_actimer_launch_(actimer_START_REQ, TNUM, DETAIL, 0)
#define loom_actimer_stop(TNUM, DETAIL, WORKDONE) \
  loom_actimer_launch_(actimer_STOP_REQ, TNUM, DETAIL, WORKDONE)


/*** Internal macros and type definitions ***/

#define ACTIMER_MIN_(X,Y) ((X) < (Y) ? (X) : (Y))
#define ACTIMER_MAKE_STR(X)   ACTIMER_MAKE_VAL(X)
#define ACTIMER_MAKE_VAL(X)   #X
// Global variables
#undef ACTIMERCTX
#define ACTIMERCTX ACTIMER_CONCAT1(_actimerctx_, ACTIMER_MODULE_NAME)
#undef ACTIMERLVL
#define ACTIMERLVL ACTIMER_CONCAT1(_actimerlvl_, ACTIMER_MODULE_NAME)
// Functions
#undef ACTIMERCTL
#define ACTIMERCTL ACTIMER_CONCAT1(_actimerctl_, ACTIMER_MODULE_NAME)
#undef ACTIMERGET
#define ACTIMERGET ACTIMER_CONCAT1(_actimerget_, ACTIMER_MODULE_NAME)
#undef ACTIMERINQ
#define ACTIMERINQ ACTIMER_CONCAT1(_actimerinq_, ACTIMER_MODULE_NAME)
#undef ACTIMERTOT
#define ACTIMERTOT ACTIMER_CONCAT1(_actimertot_, ACTIMER_MODULE_NAME)

// Structure representing one timer.
struct actimer_t {
  int64_t start_time;   // if zero or negative, this timer is stopped
  int64_t total_time;   // total time this timer has run
  int64_t exclu_time;   // total time this timer has been at top of stack
  int64_t total_work;   // counts arbitrary "work units" assoc. with this timer
  const char* name;     // name for this timer
  uint32_t errors;      // identifies errors in usage of this timer (for each
                        // timer, we only print the first error of each type)
};

// Structure representing one module that wants timings.  It contains
// the array of timers for that module.
struct actimer_context_t {
  actimer_context_t* next;  // next context in doubly linked list
  actimer_context_t* prev;  // previous context in doubly linked list
  actimer_thread_t* parent; // link to thread state
  const char* name;         // name of this module
  uint32_t errors;          // identifies errors in usage of this context
  int8_t dynamic;           // was this context dynamically allocated?
  int8_t invalid;           // is this context unavailable for use?
  int8_t share;             // share counters with like-named modules?
  int n_timers;             // dimension of the timers[] array
  actimer_t timers[];       // array of timers (C99 flexible array)
};

// Structure representing one thread that wants timings.  It contains
// the stack of running timers.  It points to the base context, which is
// the root of a doubly linked list of contexts ordered by context name.
// Finally, it tracks all *pointers* to contexts so that contexts can be
// safely deallocated.
struct actimer_thread_t {
  actimer_context_t* base;  // the base context, with one basic timer
  double wall;              // initial wall-clock time, in microseconds
  double rusage;            // initial CPU time used, in microseconds
  int64_t latest;           // time of last actimer request
#if ACTIMER_PTHREADS_
  actimer_context_t** contexts;  // dynamic array of context pointers
  int n_contexts;                // the size of that array
#else
  actimer_context_t*** handles;  // dynamic array of context handles
  int n_handles;                 // the size of that array
#endif
  int top;                  // stack pointer (index of top timer)
  int n_stack;              // dimension of the following array
  actimer_t* stack[];       // stack of running timers (C99 flexible array)
};

// Structure that stores static data foreach (module,file) pair
union actimer_anchor_t {
  actimer_context_t* context;
  int                id;
};

// Cross-process summary statistics: one actimer_stats_t per context
struct actimer_sketch_t {
  size_t n_valid;      // size of population being sketched
  double extremes[4];  // two low, two high
  long who[4];         // the corresponding process IDs
  double deciles[9];
};

struct actimer_stats_t {
  struct actimer_stats_t * next;
  int n_digits;  // number of digits in process numbers
  int n_timers;
  // Each of the following pointers ([0] = inclusive, [1] = exclusive)
  // points to an array of length n_timers.
  actimer_sketch_t* time[2];   // in ticks
  actimer_sketch_t* work[2];   // arbitrary units
  actimer_sketch_t* price[2];  // ticks per work unit
};

// Structure to marshal arguments for loom
struct actimer_action_t {
  int64_t (*control)(int, int, void*, int, int64_t);
  int request;
  int timer_no;
  void* pointer;
  int detail;
  int64_t work_units;
};


/*** Internal functions and data ***/

extern int _actimer_global_detail;

// Access to the local context and associated total context
#if ACTIMER_PTHREADS_

extern actimer_context_t** _actimer_get_handle(actimer_anchor_t* state);
#  define ACTIMER_HANDLE _actimer_get_handle(&ACTIMERCTX)
extern void _actimer_lock(void);
extern void _actimer_unlock(void);
extern actimer_context_t* _actimer_total_context(actimer_context_t* context);

#else

#  define ACTIMER_HANDLE (&(ACTIMERCTX.context))
#  define _actimer_lock()
#  define _actimer_unlock()
#  define _actimer_total_context(X) X

#endif

// Find an existing shared context by name, without side effects.
extern actimer_context_t* _actimer_find_context (const char *context_name);

// Find an existing shared context by name; if not found, create a new
// context in the given block of memory or (if NULL) in newly allocated
// memory.  Return the thread's "base" context on error.  If the
// requested number of timers is 0, it means defer to the existing
// context or allocate ACTIMER_DEFAULT_TIMERS if necessary.
extern actimer_context_t* _actimer_new_context
    (actimer_context_t** handle, void* memory, const char *context_name,
     int share, int threaded, int using_rtc, int n_timers);

// Clear all stored timing data for this context.
extern void _actimer_erase_context (actimer_context_t* context);

// Stop all timers in the context and remove them from the thread stack.
extern void _actimer_remove_context (actimer_context_t* context);

// Destroy a context (the caller must remove it first or clear the stack).
extern void _actimer_free_context (actimer_context_t* context);

// Take a snapshot of all running timers, i.e., add their current elapsed
// times (inclusive and exclusive) to the running totals, excluding the
// lowest 'skip' timers.
extern void _actimer_record_stack (actimer_thread_t* actimer, int skip);

#if ACTIMER_PTHREADS_
// Add the data from the given actimer_thread object into the global
// aggregate actimer_thread object, but do not delete it (yet).  If
// context == NULL, merge every context.  Otherwise, only merge the
// base context and the given context.
extern void _actimer_merge (actimer_thread_t* actimer,
                            const actimer_context_t* context);

// Given an actimer_action, call its function with its arguments
extern void _actimer_unmarshal (void* blob);
#endif

// Report an error to the user.  The error can be associated with
// a timer (if neither context nor timer is NULL), a context (if
// context is non-NULL but timer is NULL), or an entire thread
// (if context is NULL).  A timer-specific or context-specific error
// is reported at most once per timer or per context, respectively,
// until the context is released.  (The code parameter is used to
// identify the error.)  A thread-specific error with a nonzero code
// causes the program to exit with that status code.
extern void _actimer_error (int code, actimer_context_t* context,
                            actimer_t* timer, const char* format, ...);

// Allocate or reallocate memory, clearing the new portion
extern void* _actimer_alloc (void* p, size_t oldsize, size_t newsize);

// The basic timing function actimer_rtc(), low-overhead if possible
#if (defined(_rtc) || BITOPS_HAVE_RTC) && (!defined(ACTIMER_USE_RTC) || ACTIMER_USE_RTC != 0)

#  define ACTIMER_USING_RTC_ 1
#  define actimer_rtc() ((int64_t)_rtc())

#else

#  define ACTIMER_USING_RTC_ 0
#  include <sys/times.h>
ACTIMER_NOWARN_ static INLINE int64_t
actimer_rtc (void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return INT64_C(1000000000) * ts.tv_sec + ts.tv_nsec;
}

#endif

#endif  // ACTIMER_ONCE_PER_FILE_



/********** Implementations of local functions **********/

#ifdef ACTIMER_DISABLE

ACTIMER_NOWARN_ static int64_t
ACTIMERCTL (int request, int timer_no, void* pointer,
            int detail, int64_t work_units)
{
  return INT64_C(0);
}

ACTIMER_NOWARN_ static int64_t
ACTIMERGET (int request, int timer_no, int64_t time[], int64_t work[])
{
  return INT64_C(0);
}

ACTIMER_NOWARN_ static int
ACTIMERINQ (int request, int timer_no)
{
  return 0;
}

ACTIMER_NOWARN_ static void
ACTIMERTOT (int request, int timer_no, void* pointer)
{
  ;
}

#else

// Detail level for this module
#if ACTIMER_LOCAL_ == 2
int ACTIMERLVL = ACTIMER_MODULE_DETAIL;
#elif ACTIMER_LOCAL_ == 1
extern int ACTIMERLVL;
#endif

// In the single-threaded case, the state for this module is just
// a pointer to an actimer_context object.  When the context is first
// created, the location ("handle") of this pointer is registered in
// the actimer_thread object so that when the context is destroyed,
// we can erase all references to it.  (If the module is shared,
// its actimer_context may have multiple handles.)

// In the Pthreads case, the state for this module is an integer
// ID that is unique to a (module,file) pair.  It is used as an index
// into the context arrays that belong to actimer_thread objects.  It
// must only be accessed through _actimer_get_handle, which performs the
// appropriate locking.

static actimer_anchor_t ACTIMERCTX;

ACTIMER_NOWARN_ static int64_t
ACTIMERCTL (int request, int timer_no, void* pointer,
            int detail, int64_t work_units)

{
  actimer_thread_t *actimer;
  actimer_context_t *context, **handle;
  actimer_t *timer, *otimer;
  const char* timer_name;
  int64_t now;

  if (detail > _actimer_global_detail)
    return 0;
#if ACTIMER_LOCAL_
  if (detail > ACTIMERLVL)
    return 0;
#endif

  // Find the actimer_context for this thread and module.  If necessary,
  // create it and store a pointer to it in the expected place.
  handle = ACTIMER_HANDLE;
  context = *handle;
  if (context == NULL) {
    if (request == actimer_FREE_REQ ||
        request == actimer_ERASE_REQ)  return 0;
    void* memory = (request == actimer_INIT_REQ ? pointer : NULL);
    int n_timers = (request == actimer_INIT_REQ ? timer_no : 0);
    context = _actimer_new_context
      (handle, memory, ACTIMER_MAKE_STR(ACTIMER_MODULE_NAME),
       ACTIMER_SHARED_, ACTIMER_PTHREADS_, ACTIMER_USING_RTC_, n_timers);
    *handle = context;
    if (request == actimer_INIT_REQ)  return 0;
  }

  // context->invalid means we were unable to allocate context,
  // or were forced to destroy it due to stack overflow
  if (context->invalid)  return 0;

  switch (request) {
  case actimer_INIT_REQ:
    if ((pointer != NULL && pointer != (void*)context) ||
        (timer_no != 0 && timer_no != context->n_timers))
      _actimer_error(6, context, (actimer_t*) NULL, "belated attempt to initialize");
    return 0;

  case actimer_ERASE_REQ:
    _actimer_erase_context(context);
    return 0;

  case actimer_FREE_REQ:
    _actimer_remove_context(context);
    _actimer_free_context(context);
    return 0;

  default:
    break;
  }

  timer_name = (const char*) pointer;
  if (timer_no < 0 || timer_no >= context->n_timers) {
    _actimer_error(0, context, (actimer_t*) NULL, "timer number %d (%s) is out of range"
                   " [0,%d]", timer_no, timer_name, context->n_timers - 1);
    return 0;
  }

  actimer = context->parent;
  timer = &context->timers[timer_no];
  if (timer->name == NULL) {
    if (timer_name == NULL)
      _actimer_error(8, context, (actimer_t*) NULL, "null name for timer number %d", timer_no);
    timer->name = timer_name;
  }
  now = actimer_rtc();
  actimer->stack[actimer->top]->exclu_time += now - actimer->latest;
  actimer->latest = now;

  switch (request) {
  case actimer_START_REQ:
    if (timer->start_time > 0)
      _actimer_error(0, context, timer, "repeated start");
    else if (actimer->top >= actimer->n_stack - 1) {
      _actimer_error(5, context, (actimer_t*) NULL, "stack overflow, dropping this module");
      _actimer_remove_context(context);
      context->invalid = 1;
    } else {
      timer->start_time = now;
      actimer->stack[++actimer->top] = timer;
    }
    break;

  case actimer_STOP_REQ:
    if (timer->start_time <= 0)
      _actimer_error(1, context, timer, "stop without start");
    else if (timer != actimer->stack[actimer->top])
      _actimer_error(2, context, timer, "stop paired with start of %s",
                     actimer->stack[actimer->top]->name);
    else {
      timer->total_time += now - timer->start_time;
      timer->start_time  = 0;
      actimer->top--;
    }
    timer->total_work += work_units;
    break;

  case actimer_SWITCH_REQ:
    timer->total_work += work_units;
    if (actimer->top == 0) {
      _actimer_error(3, context, timer, "switch with no running timer");
      actimer->top++;
    } else {
      otimer = actimer->stack[actimer->top];
      if (timer == otimer)
        return now;
      otimer->total_time += now - otimer->start_time;
      otimer->start_time  = 0;
    }
    if (timer->start_time > 0) {
      _actimer_error(4, context, timer, "repeated start (via switch)");
      actimer->top--;
    } else {
      timer->start_time = now;
      actimer->stack[actimer->top] = timer;
    }
    break;

  default:
    _actimer_error(5, context, timer, "invalid CTL request (%d)", request);
    return 0;
  }

  return now;
}

ACTIMER_NOWARN_ static int64_t
ACTIMERGET (int request, int timer_no, int64_t time[], int64_t work[])

{
  int error = 0;
  int64_t answer = 0;
  actimer_context_t** handle = ACTIMER_HANDLE;
  actimer_context_t* context = *handle;

  if (context == NULL) {
    context = _actimer_new_context
      (handle, NULL, ACTIMER_MAKE_STR(ACTIMER_MODULE_NAME),
       ACTIMER_SHARED_, ACTIMER_PTHREADS_, ACTIMER_USING_RTC_, 0);
    *handle = context;
  }
  int get_total = (request >= actimer_TOTAL_GET);
  if (get_total) {
    _actimer_lock();
    context = _actimer_total_context(context);
    request -= actimer_TOTAL_GET;
  }

  actimer_t* timer = (actimer_t*) NULL;
  if (context != NULL && !context->invalid) {
    actimer_thread_t* actimer = context->parent;

    if (request == actimer_INCL_GET || request == actimer_EXCL_GET) {
      int n;
      int inclusive = (request == actimer_INCL_GET);
      if (!get_total)
        _actimer_record_stack(actimer, 1);
      for (n = 0; n < context->n_timers; n++)
        if (context->timers[n].name != NULL) {
          timer = &context->timers[n];
          if (time != NULL)
            time[n] = inclusive ? timer->total_time : timer->exclu_time;
          if (work != NULL)
            work[n] = timer->total_work;
          answer |= (n < 64) ? INT64_C(1) << n : INT64_C(0);
        }
    }
    else if (timer_no >= 0 && timer_no < context->n_timers) {
      timer = &context->timers[timer_no];
      if (request == actimer_TIME_GET)
        answer = timer->total_time +
          ((timer->start_time > 0) ? actimer_rtc() - timer->start_time : 0);
      else if (request == actimer_WORK_GET)
        answer = timer->total_work;
      else
        error = 1;
    }
  }

  if (get_total)
    _actimer_unlock();
  if (error)
    _actimer_error(6, *handle, timer, "invalid GET request (%d)", request);
  return answer;
}

ACTIMER_NOWARN_ static int
ACTIMERINQ (int request, int timer_no)

{
  if (request == actimer_DETAIL_INQ) {
#if ACTIMER_LOCAL_
    int detail = timer_no;
    int old = ACTIMERLVL;
    if (detail >= 0)
      ACTIMERLVL = detail;
    return old;
#else
    return 0;
#endif
  }

  actimer_context_t* context = *(ACTIMER_HANDLE);

#if ACTIMER_SHARED_
  if (context == NULL)
    context = _actimer_find_context(ACTIMER_MAKE_STR(ACTIMER_MODULE_NAME));
#endif

  if (context == NULL || timer_no < 0 || timer_no >= context->n_timers)
    return ACTIMER_UNUSED;

  actimer_t* timer = &context->timers[timer_no];
  if (timer->name == NULL)
    return ACTIMER_UNUSED;
  else
    return (timer->start_time > 0) ? ACTIMER_RUNNING : ACTIMER_STOPPED;
}

ACTIMER_NOWARN_ static void
ACTIMERTOT (int request, int timer_no, void* pointer)

{
  int error = 0;
  actimer_context_t** handle = ACTIMER_HANDLE;
  actimer_context_t* context = *handle;

  if (context == NULL) {
    context = _actimer_new_context
      (handle, NULL, ACTIMER_MAKE_STR(ACTIMER_MODULE_NAME),
       ACTIMER_SHARED_, ACTIMER_PTHREADS_, ACTIMER_USING_RTC_, 0);
    *handle = context;
  }

  if (request == actimer_NAME_TOT) {
    const char* name = (const char*) NULL;
    if (timer_no >= 0) {
      if (timer_no < context->n_timers)
        name = context->timers[timer_no].name;
      if (name == NULL) {
        _actimer_lock();
        context = _actimer_total_context(context);
        if (context != NULL && timer_no < context->n_timers)
          name = context->timers[timer_no].name;
        _actimer_unlock();
      }
    }
    *(const char**)pointer = name;
    return;
  }
  else if (request == actimer_ACCUM_TOT) {
#if ACTIMER_PTHREADS_
    actimer_thread_t* actimer = context->parent;
    _actimer_merge(actimer, context);
    _actimer_erase_context(context);
    _actimer_erase_context(actimer->base);
#endif
    return;
  }

  // Now we must use the common context, but need not create it
  _actimer_lock();
  actimer_context_t* common = _actimer_total_context(context);
  if (common != NULL) {
    if (request == actimer_FREE_TOT)
      _actimer_free_context(common);
    else if (request == actimer_ERASE_TOT)
      _actimer_erase_context(common);
    else
      error = 1;
  }
  _actimer_unlock();

  if (error)
    _actimer_error(9, context, (actimer_t*) NULL, "invalid TOT request (%d)", request);
}

#endif



/********** Implementations of global functions (ACTIMER_MAIN) **********/

#ifdef ACTIMER_MAIN

#include <math.h>
#include <stdarg.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#ifndef ACTIMER_STACK_SIZE
// We could vary the default stack size according to the platform
#define ACTIMER_STACK_SIZE 64
#endif

int _actimer_global_detail = 0;


/*** The global state and its accessor ****/

#if ACTIMER_PTHREADS_

// In the multithreaded case, the actimer_thread objects and their base
// contexts will be dynamically allocated thread-specific data (TSD).
// We need shared global state to hold the TSD key, and also to assign
// unique numeric IDs to (module,file) pairs.

#include <pthread.h>
static struct {
  pthread_mutex_t   lock;     // a lock for all global data
  pthread_once_t    ready;    // has the key been created?
  int               maxid;    // the largest ID that has been handed out
  actimer_thread_t* total;    // holds aggregate timings
  double            elapsed;  // total microseconds elapsed on all threads
  int               clean;    // has actimer_cleanup() been called?
  pthread_key_t     key;      // for thread-specific data
} _actimer_global = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_ONCE_INIT,
                      0, NULL, 0.0, 0 };

static void _actimer_destroy_thread (void* tsd);

static void _actimer_create_key (void)
{
  pthread_key_create(&_actimer_global.key, &_actimer_destroy_thread);
}

static actimer_thread_t* _actimer_get_thread (void)
{
  actimer_thread_t* actimer;

  pthread_once(&_actimer_global.ready, &_actimer_create_key);
  actimer = pthread_getspecific(_actimer_global.key);
  if (actimer)
    return actimer;

  actimer = _actimer_alloc(NULL, 0, sizeof(actimer_thread_t) +
                           ACTIMER_STACK_SIZE*sizeof(actimer_t*));
  actimer->base = _actimer_alloc(NULL, 0, ACTIMER_SIZEOF(1));
  actimer->base->dynamic = 1;
  actimer->n_contexts = 4;
  actimer->contexts = _actimer_alloc(NULL, 0, 4 * sizeof(actimer_context_t*));
  actimer->contexts[0] = actimer->base;
  pthread_setspecific(_actimer_global.key, actimer);
  return actimer;
}

#else

// In the single-threaded case, the global state can simply be static.

static union {
  actimer_context_t context;
  char data[ACTIMER_SIZEOF(1)];
} _actimer_base;

static union {
  actimer_thread_t state;
  char data[sizeof(actimer_thread_t) + ACTIMER_STACK_SIZE*sizeof(actimer_t*)];
} _actimer_thread = { .state = { .base = &_actimer_base.context } };

static INLINE actimer_thread_t* _actimer_get_thread (void)
{
  return &_actimer_thread.state;
}

#endif // ACTIMER_PTHREADS_


/*** Internal global functions ****/

#if ACTIMER_PTHREADS_

void _actimer_lock (void)
{
  pthread_mutex_lock(&_actimer_global.lock);
}

void _actimer_unlock (void)
{
  pthread_mutex_unlock(&_actimer_global.lock);
}

actimer_context_t** _actimer_get_handle (actimer_anchor_t* state)
{
  actimer_thread_t* actimer = _actimer_get_thread();
  volatile int* idloc = &(state->id);
  int id = *idloc, n = actimer->n_contexts;

  if (id == 0) {
    pthread_mutex_lock(&_actimer_global.lock);
    // Check again -- maybe it was updated just now
    id = *idloc;
    if (id == 0)
      *idloc = id = ++_actimer_global.maxid;
    pthread_mutex_unlock(&_actimer_global.lock);
  }
  // Expand the array if necessary
  if (id >= n) {
    actimer->contexts = _actimer_alloc(actimer->contexts,
                                       n * sizeof(actimer_context_t*),
                                       2*id * sizeof(actimer_context_t*));
    actimer->n_contexts = 2*id;
  }

  return &actimer->contexts[id];
}

#else

actimer_context_t** _actimer_get_handle (actimer_anchor_t* state)
{
  return &(state->context);
}

#endif

// Returns wall-clock time in microseconds
static double _actimer_wall (void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (UINT64_C(1000000000) * ts.tv_sec + ts.tv_nsec) * 0.001;
}

// Returns CPU time in microseconds
static double _actimer_rusage (void)
{
  struct rusage usage;
  getrusage(RUSAGE_SELF, &usage);
  return 1.0e6 * (usage.ru_utime.tv_sec + usage.ru_stime.tv_sec)
    + (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec);
}

// Record the time elapsed on all running timers, as if we stopped and
// restarted them.  This should be harmless (provided that the thread
// structure has been initialized).
void _actimer_record_stack (actimer_thread_t* actimer, int skip)
{
  int n = actimer->top;
  if (n < skip)
    return;
  int64_t now = actimer_rtc();
  actimer->stack[n]->exclu_time += now - actimer->latest;
  // Optionally avoid restarting the base timer, which ruins measure_tick
  for (; n >= skip; n--) {
    actimer_t* timer = actimer->stack[n];
    timer->total_time += now - timer->start_time;
    timer->start_time = now;
  }
  actimer->latest = now;
}

// Erase timing data and reset thread-wide timers; don't change the
// set of running timers, but reset their start times.
static void _actimer_reset_thread (actimer_thread_t* actimer)
{
  actimer_context_t* context;
  for (context = actimer->base; context != NULL; context = context->next)
    _actimer_erase_context(context);

  // Start wall-clock and cpu usage timers
  actimer->wall     = _actimer_wall();
  actimer->rusage   = _actimer_rusage();

  // Restart all running timers
  if (actimer->n_stack > 0) {
    int n;
    int64_t now = actimer_rtc();
    for (n = actimer->top; n >= 0; n--)
      actimer->stack[n]->start_time = now;
    actimer->latest = now;
  }
}

// Set up the stack and the base context, which are initially
// zeroed out except for actimer->base and actimer->base->dynamic.
static void _actimer_init_thread (actimer_thread_t* actimer, int n_stack)
{
  actimer_context_t* base = actimer->base;

  // Initialize the base context
  base->parent   = actimer;
  base->name     = "";  // the lexicographically first string
  base->invalid  = 1;   // this context is not for users
  base->n_timers = 1;

  // Initialize the thread object
  if (n_stack > 0) {
    actimer->top      = 0;
    actimer->n_stack  = n_stack;
    actimer->stack[0] = &base->timers[0];
    _actimer_reset_thread(actimer);
  }
}

// Return NULL if things have not been initialized.
actimer_context_t* _actimer_find_context (const char* module_name)
{
  actimer_thread_t* actimer;
  actimer_context_t* context;

#if ACTIMER_PTHREADS_
  pthread_once(&_actimer_global.ready, &_actimer_create_key);
  actimer = pthread_getspecific(_actimer_global.key);
  if (actimer == NULL)
    return NULL;
#else
  actimer = _actimer_get_thread();
#endif

  if (actimer->latest == 0 || actimer->base == NULL)
    return NULL;

  for (context = actimer->base->next; context != NULL; context = context->next) {
    int order = strcmp(module_name, context->name);
    if (order == 0 && context->share)
      return context;
    if (order <= 0)
      break;
  }

  return NULL;
}

actimer_context_t* _actimer_new_context
    (actimer_context_t** handle, void* memory, const char *module_name,
     int share, int threaded, int using_rtc, int n_timers)
{
  actimer_thread_t* actimer;
  actimer_context_t *base, *context, *mypred;
  size_t size;
  int excessive = 0;

  if (threaded < 0 && ACTIMER_PTHREADS_)
    _actimer_error(2, NULL, NULL, "modules %s and %s have incompatible values "
                   "of ACTIMER_PTHREADS", ACTIMER_MAKE_STR(ACTIMER_MODULE_NAME),
                   module_name);

  actimer = _actimer_get_thread();
  if (actimer->latest == 0)
    _actimer_init_thread(actimer, ACTIMER_STACK_SIZE);
  base = actimer->base;

  if (using_rtc != ACTIMER_USING_RTC_) {
    _actimer_error(0, NULL, NULL, "module %s compiled with wrong clock "
                   "(ACTIMER_USE_RTC), cannot be timed", module_name);
    return base;
  }

  // Register the handle if necessary.
#if !ACTIMER_PTHREADS_
  { int n, n0 = actimer->n_handles;
    for (n = 0; n < n0; n++)
      if (actimer->handles[n] == handle)
        break;
      else if (actimer->handles[n] == NULL) {
        actimer->handles[n] = handle;
        break;
      }
    if (n == n0) {
      n = (n <= 2) ? 4 : 2*n;
      actimer->handles = _actimer_alloc(actimer->handles,
                                        n0 * sizeof(actimer_context_t**),
                                        n * sizeof(actimer_context_t**));
      actimer->handles[n0] = handle;
      actimer->n_handles = n;
    }
  }
#endif

  for (mypred = base, context = base->next; context != NULL;
       mypred = context, context = context->next) {
    int order = strcmp(module_name, context->name);
    if (order < 0) break;
    if (order == 0) {
      if (share && context->share) {
        if (n_timers != 0 && n_timers != context->n_timers)
          _actimer_error(1, context, NULL, "has %d timers, but now wants %d",
                         context->n_timers, n_timers);
        return context;
      }
      _actimer_error(2, context, NULL, "duplicate name, not shared");
      return base;  // Permanently invalidate this context
    }
  }

  // Decide on the number of timers
  if (n_timers > ACTIMER_MAX_TIMERS) {
    excessive = n_timers;
    n_timers = ACTIMER_MAX_TIMERS;
  } else if (n_timers <= 0) {
    if (memory) {
      _actimer_error(0, NULL, NULL, "attempt to initialize module %s ",
                     "with %d timers", module_name, n_timers);
      return base;
    }
    n_timers = ACTIMER_DEFAULT_TIMERS;
  }

  // Grab the memory
  size = ACTIMER_SIZEOF(n_timers);
  if (memory) {
    context = (actimer_context_t*) memory;
    memset(memory, 0, size);
  } else
    context = _actimer_alloc(NULL, 0, size);

  // Report if the number of timers was too large
  if (excessive)
    _actimer_error(3, context, NULL, "wants %d timers, maximum is %d",
                   excessive, ACTIMER_MAX_TIMERS);

  // Add to doubly-linked list
  if (mypred->next)
    mypred->next->prev = context;
  context->next = mypred->next;
  context->prev = mypred;
  mypred->next = context;

  // Fill in the other fields
  context->parent   = actimer;
  context->name     = module_name;
  context->dynamic  = !memory;
  context->invalid  = 0;
  context->share    = share;
  context->n_timers = n_timers;

  return context;
}

void _actimer_remove_context (actimer_context_t* context)
{
  actimer_thread_t* actimer = context->parent;
  int64_t now;
  int m, n;

  if (context == actimer->base) {
    _actimer_error(4, context, NULL, "attempt to remove base context");
    return;
  }

  // Stop all timers in this context
  for (n = 0; n < context->n_timers; n++)
    context->timers[n].start_time = 0;

  // Pop stopped timers off the stack
  while (actimer->top > 0 && actimer->stack[actimer->top]->start_time <= 0)
    actimer->top--;

  // Bump up the exclusive timing of the top remaining timer
  now = actimer_rtc();
  actimer->stack[actimer->top]->exclu_time += now - actimer->latest;
  actimer->latest = now;

  // Look for buried timers and remove them
  for (m = 0, n = 1; n <= actimer->top; n++)
    if (actimer->stack[n]->start_time <= 0)
      _actimer_error(7, context, actimer->stack[n], "released out of order");
    else
      actimer->stack[++m] = actimer->stack[n];
  actimer->top = m;
}

void _actimer_erase_context (actimer_context_t* context)
{
  int n;
  for (n = 0; n < context->n_timers; n++) {
    actimer_t* timer = &context->timers[n];
    timer->total_time = 0;
    timer->exclu_time = 0;
    timer->total_work = 0;
  }
}

void _actimer_free_context (actimer_context_t* context)
{
  actimer_thread_t* actimer = context->parent;
  int n;

  // Get rid of all references to this context
#if ACTIMER_PTHREADS_
  for (n = 0; n < actimer->n_contexts; n++)
    if (actimer->contexts[n] == context)
      actimer->contexts[n] = NULL;
#else
  for (n = 0; n < actimer->n_handles; n++)
    if (actimer->handles[n] && *(actimer->handles[n]) == context)
      *(actimer->handles[n]) = NULL;
#endif

  // Remove the context from the doubly-linked list, and deallocate it
  context->prev->next = context->next;
  if (context->next)
    context->next->prev = context->prev;
  if (context->dynamic)
    free(context);
  else
    memset(context, 0, ACTIMER_SIZEOF(context->n_timers));
}

static void _actimer_free_thread (actimer_thread_t* actimer)
{
  while (actimer->base->next != NULL)
    _actimer_free_context(actimer->base->next);
  if (actimer->base->dynamic)
    free(actimer->base);
#if ACTIMER_PTHREADS_
  free(actimer->contexts);
  free(actimer);
#else
  free(actimer->handles);
  actimer->handles = NULL;
  // Ensure that the state will be reinitialized before use
  actimer->latest = 0;
#endif
}

void _actimer_error (int code, actimer_context_t* context, actimer_t* timer,
                     const char* format, ...)
{
  va_list args;

  if (context) {
    uint32_t* errors = (timer ? &timer->errors : &context->errors);
    if (*errors & (1<<code))  return;
    *errors |= (1<<code);
  }
  printf("actimer>");
#if ACTIMER_PTHREADS_
  // We need a unique identifier for a thread, but pthread_self() is
  // opaque, and gettid() requires _GNU_SOURCE which could be awkward.
  // So we use the address of actimer's thread-specific data.
  actimer_thread_t* actimer = _actimer_get_thread();
  printf(" thread %p", (void*)actimer);
#endif
  if (context)
    printf(" module %s", context->name);
  if (timer)
    printf(" timer %s", timer->name);
  printf(": ");
  va_start(args, format);
  vprintf(format, args);
  va_end(args);
  printf("\n");
  if (!context && code)
    exit(code);
}

void* _actimer_alloc (void* p, size_t oldsize, size_t newsize)
{
  if (newsize <= oldsize)
    return p;
  p = realloc(p, newsize);
  if (p == NULL)
    _actimer_error(3, NULL, NULL, "unable to allocate %zu bytes;"
                   " we're doomed\n", newsize);
  memset((char*)p + oldsize, 0, newsize - oldsize);
  return p;
}

#if ACTIMER_PTHREADS_

// Find the total context corresponding to a local context.  The
// caller is responsible for locking.
actimer_context_t* _actimer_total_context (actimer_context_t* context)
{
  actimer_context_t* result = NULL;
  actimer_thread_t* total = _actimer_global.total;

  if (context != NULL && total != NULL)
    for (result = total->base; result != NULL; result = result->next) {
      int cmp = strcmp(context->name, result->name);
      if (cmp < 0)
        result = NULL;
      if (cmp <= 0)
        break;
    }
  return result;
}

// Initialize _actimer_global.total.  The caller is responsible for locking.
static actimer_thread_t* _actimer_create_total (actimer_thread_t* thread)
{
  actimer_thread_t* total = _actimer_alloc(NULL, 0, sizeof(actimer_thread_t));
  total->base = _actimer_alloc(NULL, 0, ACTIMER_SIZEOF(1));
  total->base->dynamic = 1;
  _actimer_init_thread(total, 0);
  total->wall   = thread->wall;
  total->rusage = thread->rusage;
  _actimer_global.total = total;
  return total;
}

// If total == NULL, merge the data from the local context 'newc' into
// the total context 'oldc'.  Otherwise copy the data from 'newc' into
// a new context whose predecessor in the doubly linked list is 'oldc'.
static void _actimer_merge_context
(actimer_thread_t* total, actimer_context_t* oldc, const actimer_context_t* newc)
{
  int n;

  if (total != NULL) {
    actimer_context_t* spot = oldc;
    // Create an empty context
    oldc = _actimer_alloc(NULL, 0, ACTIMER_SIZEOF(newc->n_timers));
    oldc->parent   = total;
    oldc->name     = newc->name;
    oldc->dynamic  = 1;
    oldc->n_timers = newc->n_timers;
    if (spot->next)
      spot->next->prev = oldc;
    oldc->next = spot->next;
    oldc->prev = spot;
    spot->next = oldc;
  } else if (oldc->n_timers < newc->n_timers) {
    // Expand an old context
    oldc = _actimer_alloc(oldc, ACTIMER_SIZEOF(oldc->n_timers),
                          ACTIMER_SIZEOF(newc->n_timers));
    if (oldc->next)
      oldc->next->prev = oldc;
    if (oldc->prev)
      oldc->prev->next = oldc;
    oldc->n_timers = newc->n_timers;
  }

  for (n = 0; n < newc->n_timers; n++) {
    oldc->timers[n].total_time += newc->timers[n].total_time;
    oldc->timers[n].exclu_time += newc->timers[n].exclu_time;
    oldc->timers[n].total_work += newc->timers[n].total_work;
    if (oldc->timers[n].name == NULL)
      oldc->timers[n].name = newc->timers[n].name;
  }
}

void _actimer_merge (actimer_thread_t* thread,
                     const actimer_context_t* context)
{
  if (thread->latest == 0)
    return;
  _actimer_record_stack(thread, 0);

  _actimer_lock();
  if (!_actimer_global.clean) {
    // Merge timer-independent data, creating a new structure if needed
    actimer_thread_t* total = _actimer_global.total;
    if (total == NULL) {
      total = _actimer_create_total(thread);
    } else {
      total->wall   = ACTIMER_MIN_(total->wall, thread->wall);
      total->rusage = ACTIMER_MIN_(total->rusage, thread->rusage);
    }

    // Aggregate the time intervals measured in microseconds.  Note that
    // 'used' is currently unused because in the usual threading model,
    // getrusage() already aggregates over threads.
    double wall = _actimer_wall();
    _actimer_global.elapsed += wall - thread->wall;
    thread->wall = wall;

    // Merge data from contexts, starting with the base context, which
    // always exists in both the thread and the totals.
    const actimer_context_t* newc = thread->base;
    actimer_context_t* oldc = total->base;
    actimer_context_t* spot = NULL;
    while (newc != NULL) {
      int match;

      for (int cmp = 0; (cmp = oldc ? strcmp(newc->name, oldc->name) : -1,
                         match = (cmp == 0), cmp > 0);
           spot = oldc, oldc = oldc->next);

      _actimer_merge_context(match ? NULL : total, match ? oldc : spot, newc);
      // Maintain the invariant that spot->next = oldc
      if (!match)
        spot = spot->next;

      // Step to the next context we care about
      newc = (context == NULL) ? newc->next :
        (newc == thread->base && context != newc) ? context : NULL;
    }
  }
  _actimer_unlock();
}

// Called automatically when a thread terminates
static void _actimer_destroy_thread (void* tsd)
{
  actimer_thread_t* actimer = (actimer_thread_t*) tsd;
  _actimer_merge(actimer, NULL);
  _actimer_free_thread(actimer);
}

// Helper function for loomified actimer operations
void _actimer_unmarshal (void* blob)
{
  actimer_action_t* a = (actimer_action_t*) blob;
  (*a->control)(a->request, a->timer_no, a->pointer, a->detail, a->work_units);
}

#endif


/*** Printing ***/

static int
_actimer_fprintf(void* file, const char* format, ...)
{
  int n;
  va_list args;
  va_start(args, format);
  n = vfprintf((FILE*)file, format, args);
  va_end(args);
  return n;
}

static bool _actimer_have_stats(actimer_stats_t* stats, int x, int n)
{
  if (stats == NULL || n < 0 || n >= stats->n_timers)
    return false;
  return (stats->time[x][n].n_valid > 1 ||
          stats->work[x][n].n_valid > 1 ||
          stats->price[x][n].n_valid > 1);
}

static bool _actimer_embellish(actimer_printer_f* gprintf, void* file,
                               const char* tag, const char* label, const char* name,
                               int n_digits, double scale, actimer_sketch_t* sketch)
{
  if (sketch->n_valid <= 1)
    return false;
  gprintf(file, "%s %s: %#8.2e[%0*ld]  ", tag, label,
          sketch->extremes[0] * scale, n_digits, sketch->who[0]);
  for (int i = 1; i <= 9; i += 4)
    gprintf(file, (sketch->n_valid < (i==5 ? 3 : 9)) ? "          " : "%#8.2e  ",
            sketch->deciles[i - 1] * scale);
  gprintf(file, "%#8.2e[%0*ld]  %-s\n",
          sketch->extremes[3] * scale, n_digits, sketch->who[3], name);
  return true;
}

static void _actimer_report_stats(actimer_context_t* base, actimer_stats_t* stats,
                                  actimer_printer_f* gprintf, void* file,
                                  const char* tag, const char* header,
                                  double seconds_per_tick, int which)
{
  int d = stats->n_digits;
  gprintf (file, "%s %s:\n", tag, header);
  gprintf (file, "%s      %*smin [minPE]  10%%-tile    "
           "median  90%%-tile %*smax [maxPE]  timer\n",
           tag, d, "", d, "");

  actimer_context_t* context = base->next;
  stats = stats->next;
  for (; context && stats; context = context->next, stats = stats->next) {
    int active = 0;
    for (int n = 0; n < context->n_timers; n++) {
      int x = (which & 1);
      if (! _actimer_have_stats(stats, x, n))
        continue;
      if (0 == active++)
        gprintf (file, "%s module %s\n", tag, context->name);

      const char* name = context->timers[n].name;
      d = stats->n_digits;
      double spt = seconds_per_tick;
      _actimer_embellish(gprintf, file, tag, "time", name, d, spt, stats->time[x] + n);
      _actimer_embellish(gprintf, file, tag, "work", name, d, 1.0, stats->work[x] + n);
      _actimer_embellish(gprintf, file, tag, "cost", name, d, spt, stats->price[x] + n);
    }
  }

  gprintf (file, "%s\n", tag);
}

// which: 1 = exclusive, 2 = inclusive, 3 = both (they are equal)
// 'globaltix' is the number of ticks elapsed on all threads;
// 'localtix' is the length, in ticks, of the interval covered
// by this report

static void _actimer_report(actimer_context_t* base, actimer_stats_t* stats_base,
                            actimer_printer_f* gprintf, void* file, const char* tag,
                            const char* t_header, const char* s_header,
                            double seconds_per_tick, int64_t localtix,
                            int64_t globaltix, int which)
{
  actimer_context_t* context;
  actimer_stats_t* stats;
  actimer_t *timer;
  const char* format;
  int64_t time, work, sum_time;
  int n;
  bool have_stats;

  gprintf (file, "%s %s:\n", tag, t_header);
  gprintf (file, "%s work-units    seconds   per-unit    %%time %s timer\n",
           tag, (ACTIMER_PTHREADS_ ? " %union " : ""));

  sum_time = 0;
  have_stats = false;
  stats = stats_base;
  for (context = base->next; context; context = context->next) {
    int active = 0;
    if (stats)
      stats = stats->next;
    for (n = 0; n < context->n_timers; n++) {
      timer = &context->timers[n];
      time = (which & 2) ? timer->total_time : timer->exclu_time;
      work = timer->total_work;
      if (!context->timers[n].name || (time == 0 && work == 0))
        continue;
      if (0 == active++)
        gprintf (file, "%s module %s\n", tag, context->name);
      format = (work > INT64_C(9999999999)) ? "%s %10.4e %#10.4g " : "%s %10.0f %#10.4g ";
      gprintf (file, format, tag, (double)work, time * seconds_per_tick);
      gprintf (file, (work > 0 ? "%#10.4g " : "         * "),
               (work > 0 ? time * seconds_per_tick / work : 0.0));
      gprintf (file, "%7.2f%% ", time * 100.0 / localtix);
#if ACTIMER_PTHREADS_
      gprintf (file, "%6.2f%% ", time * 100.0 / globaltix);
#endif
      bool extra = _actimer_have_stats(stats, (which & 1), n);
      gprintf (file, " #%d %-s%s\n", n, timer->name, (extra ? "*" : ""));
      sum_time += time;
      have_stats |= extra;
    }
  }

  for (n = 1; n <= 2; n++)
    if (which & n) {
      time = (n == 1 ? sum_time : base->timers[0].total_time);
      gprintf (file, "%s %s   %#10.4g            %7.2f%%",
               tag, (n == 1 ? "totals: " : "overall:"),
               time * seconds_per_tick, time * 100.0 / localtix);
#if ACTIMER_PTHREADS_
      gprintf (file, " %6.2f%%", time * 100.0 / globaltix);
#endif
      gprintf (file, "\n");
    }
  gprintf (file, "%s\n", tag);

  if (have_stats)
    _actimer_report_stats (base, stats_base, gprintf, file, tag, s_header,
                           seconds_per_tick, which);
}

// Here 'elapsed' and 'used' are sums over threads, while 'interval' is the
// length of time covered by this summary.  All are measured in microseconds.
static void _actimer_print_summary(actimer_printer_f* gprintf, void* file, const char* tag,
                                   actimer_context_t* base, actimer_stats_t* stats,
                                   int which, double elapsed, double used, double interval)
{
  actimer_context_t* context;
  double scale;
  int64_t localtix, globaltix;
  int n, nested;

  if (base->next == NULL) {
    gprintf (file, "%s nothing to summarize\n", tag);
    return;
  }

  elapsed  *= 1.0e-6;
  used     *= 1.0e-6;
  interval *= 1.0e-6;
  globaltix = base->timers[0].total_time;
  if (globaltix == 0 || elapsed < 0.5e-6) {
    gprintf (file, "%s can't summarize: time interval too short\n", tag);
    return;
  }
  localtix = (int64_t) (globaltix * (interval / elapsed));
  scale = elapsed / globaltix;

  nested = 0;
  context = base->next;
  for (; context != NULL && !nested; context = context->next)
    for (n = 0; !nested && n < context->n_timers; n++)
      nested |= (context->timers[n].exclu_time !=
                 context->timers[n].total_time);

  if (!nested) {
    _actimer_report (base, stats, gprintf, file, tag, "Timings", "Stats",
                     scale, localtix, globaltix, 3);
  } else {
    if (which != 2)
      _actimer_report (base, stats, gprintf, file, tag, "Exclusive timings",
                       "Exclusive stats", scale, localtix, globaltix, 1);
    if (which != 1)
      _actimer_report (base, stats, gprintf, file, tag, "Inclusive timings",
                       "Inclusive stats", scale, localtix, globaltix, 2);
  }

  gprintf (file, "%s CPU time:  %#10.4g            %7.2f%%",
           tag, used, 100.0 * used / interval);
#if ACTIMER_PTHREADS_
  gprintf (file, " %6.2f%%\n%s elapsed:   %#10.4g",
           100.0 * used / elapsed, tag, interval);
#endif
  gprintf (file, "\n");
}


/*** Public global definitions, in alphabetical order ***/

void actimer_accumulate_all_modules (void)
{
#if ACTIMER_PTHREADS_
  actimer_thread_t* actimer = _actimer_get_thread();
  if (actimer->latest == 0)
    return;
  _actimer_merge(actimer, NULL);
  _actimer_reset_thread(actimer);
#endif
}

void actimer_erase_all_modules (void)
{
  _actimer_reset_thread(_actimer_get_thread());
}

void actimer_release_all_modules (void)
{
  _actimer_free_thread(_actimer_get_thread());
#if ACTIMER_PTHREADS_
  pthread_setspecific(_actimer_global.key, NULL);
#endif
}

void actimer_cleanup (void)
{
  actimer_release_all_modules();

#if ACTIMER_PTHREADS_
  actimer_thread_t* total;
  _actimer_lock();
  _actimer_global.clean = 1;
  total = _actimer_global.total;
  _actimer_global.total = NULL;
  _actimer_unlock();

  if (total != NULL)
    _actimer_free_thread(total);
#endif
}

extern void actimer_erase_all_totals (void)
{
#if ACTIMER_PTHREADS_
  _actimer_lock();
  actimer_thread_t* total = _actimer_global.total;
  if (total != NULL)
    _actimer_reset_thread(total);
  _actimer_global.elapsed = 0.0;
  _actimer_unlock();
#else
  actimer_erase_all_modules();
#endif
}

int actimer_limit_all_detail (int level)
{
  int old = _actimer_global_detail;
  if (level >= 0)
    _actimer_global_detail = level;
  return old;
}

double actimer_measure_tick (int cputime)
{
  // Use the cross-thread totals if possible
#if ACTIMER_PTHREADS_
  _actimer_lock();
  actimer_thread_t* total = _actimer_global.total;
  if (total != NULL && total->base != NULL) {
    actimer_t* timer = &total->base->timers[0];
    if (timer->total_time > 0 && _actimer_global.elapsed > 0.0) {
      double ratio = _actimer_global.elapsed / (1.0e6 * timer->total_time);
      _actimer_unlock();
      return ratio;
    }
  }
  _actimer_unlock();
#endif

  // Make sure thread timer is running and has been running long enough
  actimer_thread_t* actimer = _actimer_get_thread();
  int64_t start = actimer->base->timers[0].start_time;
  if (start == 0)
    return 0.0;
  int64_t ticks = actimer_rtc() - start;
  if (ticks <= 0)
    return 0.0;

  if (cputime && !ACTIMER_PTHREADS_)
    return (_actimer_rusage() - actimer->rusage) / (1.0e6 * ticks);
  else
    return (_actimer_wall() - actimer->wall) / (1.0e6 * ticks);
}

void actimer_summarize (FILE* file)
{
  actimer_summarize_general(&_actimer_fprintf, (void*)file);
  fflush(file);
}

void actimer_summarize_general (actimer_printer_f* gprintf, void* file)
{
  actimer_thread_t* actimer = _actimer_get_thread();
  double elapsed, used;

#if !ACTIMER_PTHREADS_
  if (actimer->latest == 0)
    return;
  _actimer_record_stack(actimer, 0);
  elapsed = _actimer_wall() - actimer->wall;
  used = _actimer_rusage() - actimer->rusage;
  _actimer_print_summary(gprintf, file, "actimer>", actimer->base, NULL,
                         3, elapsed, used, elapsed);
  _actimer_reset_thread(actimer);
#else
  _actimer_merge(actimer, NULL);
  _actimer_lock();
  {
    actimer_thread_t* total = _actimer_global.total;
    if (total == NULL)
      gprintf(file, "actimer> nothing to summarize\n");
    else {
      double interval = _actimer_wall() - total->wall;
      elapsed = _actimer_global.elapsed;
      used = _actimer_rusage() - total->rusage;
      if (total->base->timers[0].total_time > 0)
        _actimer_print_summary(gprintf, file, "actimer>", total->base, NULL,
                               3, elapsed, used, interval);
      _actimer_reset_thread(total);
      _actimer_global.elapsed = 0.0;
    }
  }
  _actimer_unlock();
  if (actimer->latest != 0)
    _actimer_reset_thread(actimer);
#endif
}

#if ACTIMER_PTHREADS_
actimer_thread_t* actimer_acquire_totals ( double times[3] )
{
  _actimer_lock();
  actimer_thread_t* totals = _actimer_global.total;
  if (times != NULL) {
    times[0] = _actimer_global.elapsed;
    times[1] = _actimer_rusage() - totals->rusage;
    times[2] = _actimer_wall() - totals->wall;
  }
  return totals;
}

void actimer_print_summary (actimer_printer_f* printer, void* target, const char* tag,
                            actimer_context_t* base, actimer_stats_t* stats,
                            int which, double times[3])
{
  if (base && base->timers[0].total_time > 0)
    _actimer_print_summary(printer, target, tag, base, stats, which,
                           times[0], times[1], times[2]);
}

void actimer_release_totals (actimer_thread_t* totals, bool reset)
{
  if (reset) {
    _actimer_reset_thread(_actimer_global.total);
    _actimer_global.elapsed = 0.0;
  }
  _actimer_unlock();
}
#endif

#if ACTIMER_LIBRARY
const char actimer_version[] = PACKAGE_VERSION;
#else
const char actimer_version[] = "unknown";
#endif

#endif  // ACTIMER_MAIN

#ifdef __cplusplus
}
#endif
