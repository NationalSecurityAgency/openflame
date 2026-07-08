// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_LOOMIFY_H
#define LOOM_LOOMIFY_H

#include <stdlib.h>
#include <string.h>

#ifdef __GNUC__
#define LOOMIFY_NOWARN __attribute__ ((unused))
#else
#define LOOMIFY_NOWARN
#endif

// Invalid number of arguments

#define LOOMIFY_WAS_MISUSED()
#define LOOMIFY_SERIAL_X(Q,F,...) \
  _Pragma("message \"error: LOOMIFY_SERIAL was invoked with an odd number of arguments\"") \
  LOOMIFY_WAS_MISUSED(X)
#define LOOMIFY_PARALLEL_X(Q,F,...) \
  _Pragma("message \"error: LOOMIFY_PARALLEL was invoked with an odd number of arguments\"") \
  LOOMIFY_WAS_MISUSED(X)

// Special case of zero arguments (void)

#define LOOMIFY_SERIAL_0(Q,F,VOID) \
  Q void* F(void); \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { return F(); }
#define LOOMIFY_PARALLEL_0(Q,F,VOID) \
  Q void F(void); \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { F(); }
#define LOOM_TASK_0(func) & func ## _shim , NULL, 0

// One or more arguments

#define _LOOMIFY_ARGS_1(T,X) T X
#define _LOOMIFY_DECL_1(T,X) T X;
#define _LOOMIFY_CALL_1(T,X) args->X

#define _LOOMIFY_ARGS_2(T,X,...) T X, _LOOMIFY_ARGS_1(__VA_ARGS__)
#define _LOOMIFY_DECL_2(T,X,...) T X; _LOOMIFY_DECL_1(__VA_ARGS__)
#define _LOOMIFY_CALL_2(T,X,...) args->X, _LOOMIFY_CALL_1(__VA_ARGS__)
#define _LOOMIFY_ARGS_3(T,X,...) T X, _LOOMIFY_ARGS_2(__VA_ARGS__)
#define _LOOMIFY_DECL_3(T,X,...) T X; _LOOMIFY_DECL_2(__VA_ARGS__)
#define _LOOMIFY_CALL_3(T,X,...) args->X, _LOOMIFY_CALL_2(__VA_ARGS__)
#define _LOOMIFY_ARGS_4(T,X,...) T X, _LOOMIFY_ARGS_3(__VA_ARGS__)
#define _LOOMIFY_DECL_4(T,X,...) T X; _LOOMIFY_DECL_3(__VA_ARGS__)
#define _LOOMIFY_CALL_4(T,X,...) args->X, _LOOMIFY_CALL_3(__VA_ARGS__)
#define _LOOMIFY_ARGS_5(T,X,...) T X, _LOOMIFY_ARGS_4(__VA_ARGS__)
#define _LOOMIFY_DECL_5(T,X,...) T X; _LOOMIFY_DECL_4(__VA_ARGS__)
#define _LOOMIFY_CALL_5(T,X,...) args->X, _LOOMIFY_CALL_4(__VA_ARGS__)
#define _LOOMIFY_ARGS_6(T,X,...) T X, _LOOMIFY_ARGS_5(__VA_ARGS__)
#define _LOOMIFY_DECL_6(T,X,...) T X; _LOOMIFY_DECL_5(__VA_ARGS__)
#define _LOOMIFY_CALL_6(T,X,...) args->X, _LOOMIFY_CALL_5(__VA_ARGS__)
#define _LOOMIFY_ARGS_7(T,X,...) T X, _LOOMIFY_ARGS_6(__VA_ARGS__)
#define _LOOMIFY_DECL_7(T,X,...) T X; _LOOMIFY_DECL_6(__VA_ARGS__)
#define _LOOMIFY_CALL_7(T,X,...) args->X, _LOOMIFY_CALL_6(__VA_ARGS__)
#define _LOOMIFY_ARGS_8(T,X,...) T X, _LOOMIFY_ARGS_7(__VA_ARGS__)
#define _LOOMIFY_DECL_8(T,X,...) T X; _LOOMIFY_DECL_7(__VA_ARGS__)
#define _LOOMIFY_CALL_8(T,X,...) args->X, _LOOMIFY_CALL_7(__VA_ARGS__)
#define _LOOMIFY_ARGS_9(T,X,...) T X, _LOOMIFY_ARGS_8(__VA_ARGS__)
#define _LOOMIFY_DECL_9(T,X,...) T X; _LOOMIFY_DECL_8(__VA_ARGS__)
#define _LOOMIFY_CALL_9(T,X,...) args->X, _LOOMIFY_CALL_8(__VA_ARGS__)
#define _LOOMIFY_ARGS_10(T,X,...) T X, _LOOMIFY_ARGS_9(__VA_ARGS__)
#define _LOOMIFY_DECL_10(T,X,...) T X; _LOOMIFY_DECL_9(__VA_ARGS__)
#define _LOOMIFY_CALL_10(T,X,...) args->X, _LOOMIFY_CALL_9(__VA_ARGS__)
#define _LOOMIFY_ARGS_11(T,X,...) T X, _LOOMIFY_ARGS_10(__VA_ARGS__)
#define _LOOMIFY_DECL_11(T,X,...) T X; _LOOMIFY_DECL_10(__VA_ARGS__)
#define _LOOMIFY_CALL_11(T,X,...) args->X, _LOOMIFY_CALL_10(__VA_ARGS__)
#define _LOOMIFY_ARGS_12(T,X,...) T X, _LOOMIFY_ARGS_11(__VA_ARGS__)
#define _LOOMIFY_DECL_12(T,X,...) T X; _LOOMIFY_DECL_11(__VA_ARGS__)
#define _LOOMIFY_CALL_12(T,X,...) args->X, _LOOMIFY_CALL_11(__VA_ARGS__)
#define _LOOMIFY_ARGS_13(T,X,...) T X, _LOOMIFY_ARGS_12(__VA_ARGS__)
#define _LOOMIFY_DECL_13(T,X,...) T X; _LOOMIFY_DECL_12(__VA_ARGS__)
#define _LOOMIFY_CALL_13(T,X,...) args->X, _LOOMIFY_CALL_12(__VA_ARGS__)
#define _LOOMIFY_ARGS_14(T,X,...) T X, _LOOMIFY_ARGS_13(__VA_ARGS__)
#define _LOOMIFY_DECL_14(T,X,...) T X; _LOOMIFY_DECL_13(__VA_ARGS__)
#define _LOOMIFY_CALL_14(T,X,...) args->X, _LOOMIFY_CALL_13(__VA_ARGS__)
#define _LOOMIFY_ARGS_15(T,X,...) T X, _LOOMIFY_ARGS_14(__VA_ARGS__)
#define _LOOMIFY_DECL_15(T,X,...) T X; _LOOMIFY_DECL_14(__VA_ARGS__)
#define _LOOMIFY_CALL_15(T,X,...) args->X, _LOOMIFY_CALL_14(__VA_ARGS__)
#define _LOOMIFY_ARGS_16(T,X,...) T X, _LOOMIFY_ARGS_15(__VA_ARGS__)
#define _LOOMIFY_DECL_16(T,X,...) T X; _LOOMIFY_DECL_15(__VA_ARGS__)
#define _LOOMIFY_CALL_16(T,X,...) args->X, _LOOMIFY_CALL_15(__VA_ARGS__)
#define _LOOMIFY_ARGS_17(T,X,...) T X, _LOOMIFY_ARGS_16(__VA_ARGS__)
#define _LOOMIFY_DECL_17(T,X,...) T X; _LOOMIFY_DECL_16(__VA_ARGS__)
#define _LOOMIFY_CALL_17(T,X,...) args->X, _LOOMIFY_CALL_16(__VA_ARGS__)
#define _LOOMIFY_ARGS_18(T,X,...) T X, _LOOMIFY_ARGS_17(__VA_ARGS__)
#define _LOOMIFY_DECL_18(T,X,...) T X; _LOOMIFY_DECL_17(__VA_ARGS__)
#define _LOOMIFY_CALL_18(T,X,...) args->X, _LOOMIFY_CALL_17(__VA_ARGS__)
#define _LOOMIFY_ARGS_19(T,X,...) T X, _LOOMIFY_ARGS_18(__VA_ARGS__)
#define _LOOMIFY_DECL_19(T,X,...) T X; _LOOMIFY_DECL_18(__VA_ARGS__)
#define _LOOMIFY_CALL_19(T,X,...) args->X, _LOOMIFY_CALL_18(__VA_ARGS__)
#define _LOOMIFY_ARGS_20(T,X,...) T X, _LOOMIFY_ARGS_19(__VA_ARGS__)
#define _LOOMIFY_DECL_20(T,X,...) T X; _LOOMIFY_DECL_19(__VA_ARGS__)
#define _LOOMIFY_CALL_20(T,X,...) args->X, _LOOMIFY_CALL_19(__VA_ARGS__)
#define _LOOMIFY_ARGS_21(T,X,...) T X, _LOOMIFY_ARGS_20(__VA_ARGS__)
#define _LOOMIFY_DECL_21(T,X,...) T X; _LOOMIFY_DECL_20(__VA_ARGS__)
#define _LOOMIFY_CALL_21(T,X,...) args->X, _LOOMIFY_CALL_20(__VA_ARGS__)
#define _LOOMIFY_ARGS_22(T,X,...) T X, _LOOMIFY_ARGS_21(__VA_ARGS__)
#define _LOOMIFY_DECL_22(T,X,...) T X; _LOOMIFY_DECL_21(__VA_ARGS__)
#define _LOOMIFY_CALL_22(T,X,...) args->X, _LOOMIFY_CALL_21(__VA_ARGS__)
#define _LOOMIFY_ARGS_23(T,X,...) T X, _LOOMIFY_ARGS_22(__VA_ARGS__)
#define _LOOMIFY_DECL_23(T,X,...) T X; _LOOMIFY_DECL_22(__VA_ARGS__)
#define _LOOMIFY_CALL_23(T,X,...) args->X, _LOOMIFY_CALL_22(__VA_ARGS__)
#define _LOOMIFY_ARGS_24(T,X,...) T X, _LOOMIFY_ARGS_23(__VA_ARGS__)
#define _LOOMIFY_DECL_24(T,X,...) T X; _LOOMIFY_DECL_23(__VA_ARGS__)
#define _LOOMIFY_CALL_24(T,X,...) args->X, _LOOMIFY_CALL_23(__VA_ARGS__)

#define LOOMIFY_SERIAL_1(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_1(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_1(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_1(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_1(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_1(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_1(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_1(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_2(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_2(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_2(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_2(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_2(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_2(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_2(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_2(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_3(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_3(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_3(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_3(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_3(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_3(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_3(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_3(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_4(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_4(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_4(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_4(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_4(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_4(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_4(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_4(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_5(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_5(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_5(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_5(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_5(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_5(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_5(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_5(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_6(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_6(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_6(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_6(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_6(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_6(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_6(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_6(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_6(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_6(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_6(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_6(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_7(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_7(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_7(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_7(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_7(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_7(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_7(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_7(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_8(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_8(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_8(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_8(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_8(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_8(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_8(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_8(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_9(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_9(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_9(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_9(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_9(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_9(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_9(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_9(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_10(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_10(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_10(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_10(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_10(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_10(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_10(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_10(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_11(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_11(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_11(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_11(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_11(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_11(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_11(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_11(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_12(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_12(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_12(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_12(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_12(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_12(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_12(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_12(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_13(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_13(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_13(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_13(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_13(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_13(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_13(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_13(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_14(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_14(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_14(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_14(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_14(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_14(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_14(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_14(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_15(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_15(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_15(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_15(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_15(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_15(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_15(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_15(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_16(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_16(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_16(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_16(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_16(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_16(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_16(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_16(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_17(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_17(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_17(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_17(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_17(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_17(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_17(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_17(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_18(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_18(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_18(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_18(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_18(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_18(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_18(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_18(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_19(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_19(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_19(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_19(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_19(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_19(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_19(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_19(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_20(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_20(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_20(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_20(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_20(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_20(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_20(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_20(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_21(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_21(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_21(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_21(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_21(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_21(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_21(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_21(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_22(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_22(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_22(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_22(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_22(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_22(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_22(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_22(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_23(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_23(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_23(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_23(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_23(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_23(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_23(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_23(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_SERIAL_24(Q,F,...) \
  Q void* F( _LOOMIFY_ARGS_24(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_24(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void* F ## _shim (void* blob) { \
        F ## _args_t * args = (F ## _args_t *) blob;    \
    return F( _LOOMIFY_CALL_24(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)
#define LOOMIFY_PARALLEL_24(Q,F,...) \
  Q void F( _LOOMIFY_ARGS_24(__VA_ARGS__) ); \
  typedef struct { _LOOMIFY_DECL_24(__VA_ARGS__) } F ## _args_t ; \
  LOOMIFY_NOWARN static void F ## _shim (void* blob) { \
    F ## _args_t * args = (F ## _args_t *) blob; \
    F( _LOOMIFY_CALL_24(__VA_ARGS__) ); \
  } \
  _LOOMIFY_HELPER(F)

#define _LOOMIFY_HELPER(F)                                       \
  LOOMIFY_NOWARN static void* F ## _dupl ( F ## _args_t blob ) { \
    return memcpy( malloc(sizeof(blob)), &blob, sizeof(blob) ); \
  }

#define LOOM_TASK_1(func,...) & func ## _shim , \
  func ## _dupl ( ( func ## _args_t ) { __VA_ARGS__ } ), \
  LOOM_FREE

#define _LOOMIFY_COUNT(scope,name,X1,Y1,X2,Y2,X3,Y3,X4,Y4,X5,Y5,X6,Y6,X7,Y7,X8,Y8,X9,Y9,Xa,Ya,Xb,Yb\
,Xc,Yc,Xd,Yd,Xe,Ye,Xf,Yf,Xg,Yg,Xh,Yh,Xi,Yi,Xj,Yj,Xk,Yk,Xl,Yl,Xm,Ym,Xn,Yn,Xo,Yo,N,...) N
#define _LOOMIFY_N_ARGS(...) _LOOMIFY_COUNT(__VA_ARGS__,24,X,23,X,22,X,21,X,20,X,19,X,18,X,17,X,16,\
X,15,X,14,X,13,X,12,X,11,X,10,X,9,X,8,X,7,X,6,X,5,X,4,X,3,X,2,X,1,0,X)

#define _LOOMIFY_TEST(name,X1,X2,X3,X4,X5,X6,X7,X8,X9,Xa,Xb,Xc,Xd,Xe,Xf,Xg,Xh,Xi,Xj,Xk,Xl,Xm,Xn,Xo,\
N,...) N
#define _LOOMIFY_ANY_ARGS(...) _LOOMIFY_TEST(__VA_ARGS__,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,\
1,1,1,0,X)

#define _LOOMIFY_CAT_(x,y) x##y
#define _LOOMIFY_CAT(x,y) _LOOMIFY_CAT_(x,y)

#define LOOMIFY_PARALLEL(...) _LOOMIFY_CAT(LOOMIFY_PARALLEL_,_LOOMIFY_N_ARGS(__VA_ARGS__))(__VA_ARG\
S__)
#define LOOMIFY_SERIAL(...) _LOOMIFY_CAT(LOOMIFY_SERIAL_,_LOOMIFY_N_ARGS(__VA_ARGS__))(__VA_ARGS__)
#define LOOMIFY_TANGLED(...) _LOOMIFY_CAT(LOOMIFY_SERIAL_,_LOOMIFY_N_ARGS(__VA_ARGS__))(__VA_ARGS__)
#define LOOM_TASK(...) _LOOMIFY_CAT(LOOM_TASK_,_LOOMIFY_ANY_ARGS(__VA_ARGS__))(__VA_ARGS__)

#endif
