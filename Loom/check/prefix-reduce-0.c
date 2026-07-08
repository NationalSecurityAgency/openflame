#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "loom.h"

#define PREFIX "prefix-reduce-0> "

// thread   0   1   2   3   4   5   6   7
// value   -7  -5  -3  -1   1   3   5   7 
// add      0  -7 -12 -15 -16 -15 -12  -7
// OR       0  -7  -5  -1  -1  -1  -1  -1
// AND     -1  -7  -7  -7  -7   1   1   1 
// XOR      0  -7   2  -1   0   1   2   7
// MINi     I  -7  -5  -1   1   1   1   1  <-- note the argument is UNSIGNED
// MINf     I  -7  -7  -7  -7  -7  -7  -7
// MAXi     0  -7  -5  -3  -1  -1  -1  -1  <-- note the argument is UNSIGNED
// MAXf    -I  -7  -5  -3  -1   1   3   5

const uint64_t result_integer[][8] = 
{ [LOOM_OP_ADD] = {0, -7, -12, -15, -16, -15, -12, -7},
  [LOOM_OP_OR]  = {0, -7, -5, -1, -1, -1, -1, -1},
  [LOOM_OP_AND] = {-1, -7, -7, -7, -7, 1, 1, 1},
  [LOOM_OP_XOR] = {0, -7, 2, -1, 0, 1, 2, 7},
  [LOOM_OP_MIN] = {UINT64_MAX, -7, -7, -7, -7, 1, 1, 1},
  [LOOM_OP_MAX] = {0, -7, -5, -3, -1, -1, -1, -1}
};

const double result_floating[][8] = 
{ [LOOM_OP_ADD] = {0, -7, -12, -15, -16, -15, -12, -7},
  [LOOM_OP_MIN] = {HUGE_VAL, -7, -7, -7, -7, -7, -7, -7},
  [LOOM_OP_MAX] = {-HUGE_VAL, -7, -5, -3, -1, 1, 3, 5}
};

void prefix_reduce( void *argument )
{
  uint64_t id = loom_thread_id();
  uint64_t v;
  double   f;
  
  v = Loom_Scan_Integer( -7 + 2*id, LOOM_OP_ADD );
  printf( PREFIX "ADD %ld on %ld\n", v, id );
  assert( v == result_integer[LOOM_OP_ADD][id] );

  f = Loom_Scan_Floating( -7.0 + 2.0*id, LOOM_OP_ADD );
  printf( PREFIX "ADD %f on %ld\n", f, id );
  assert( f == result_floating[LOOM_OP_ADD][id] );

  v = Loom_Scan_Integer( -7 + 2*id, LOOM_OP_OR );
  printf( PREFIX "OR  %ld on %ld\n", v, id );
  assert( v == result_integer[LOOM_OP_OR][id] );

  v = Loom_Scan_Integer( -7 + 2*id, LOOM_OP_AND );
  printf( PREFIX "AND %ld on %ld\n", v, id );
  assert( v == result_integer[LOOM_OP_AND][id] );

  v = Loom_Scan_Integer( -7 + 2*id, LOOM_OP_XOR );
  printf( PREFIX "XOR %ld on %ld\n", v, id );
  assert( v == result_integer[LOOM_OP_XOR][id] );

  v = Loom_Scan_Integer( -7 + 2*id, LOOM_OP_MIN );
  printf( PREFIX "MIN %ld on %ld\n", v, id );
  assert( v == result_integer[LOOM_OP_MIN][id] );
  
  f = Loom_Scan_Floating( -7.0 + 2.0*id, LOOM_OP_MIN );
  printf( PREFIX "MIN %f on %ld\n", f, id );
  assert( f == result_floating[LOOM_OP_MIN][id] );

  v = Loom_Scan_Integer( -7 + 2*id, LOOM_OP_MAX );
  printf( PREFIX "MAX %ld on %ld\n", v, id );
  assert( v == result_integer[LOOM_OP_MAX][id] );
  
  f = Loom_Scan_Floating( -7.0 + 2.0*id, LOOM_OP_MAX );
  printf( PREFIX "MAX %f on %ld\n", f, id );
  assert( f == result_floating[LOOM_OP_MAX][id] );
}

int main( int argc, char *argv[] )
{
  assert(loom_create( N(8), 0 ) == 0);

  loom_enqueue_parallel( N(8), prefix_reduce, NULL, 0 );
  
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
