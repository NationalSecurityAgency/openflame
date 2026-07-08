#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "loom.h"

#define PREFIX "reduce-1> "

#define MIN(a,b) ((a) < (b) ? (a) : (b))
#define MAX(a,b) ((a) > (b) ? (a) : (b))

void reduce( void *argument )
{
  uint64_t id = loom_thread_id();
  uint64_t s  = loom_warp_size();
  uint64_t i, u, r;
  double   v, d;

  u = Loom_Reduce_Integer( id, LOOM_OP_ADD ); for( r = 0, i = 1; i < s; r += i, ++i ) {}; assert( r == u );
  u = Loom_Reduce_Integer( id, LOOM_OP_OR  ); for( r = 0, i = 1; i < s; r |= i, ++i ) {}; assert( r == u );
  u = Loom_Reduce_Integer( id, LOOM_OP_AND ); for( r = 0, i = 1; i < s; r &= i, ++i ) {}; assert( r == u );
  u = Loom_Reduce_Integer( id, LOOM_OP_XOR ); for( r = 0, i = 1; i < s; r ^= i, ++i ) {}; assert( r == u );
  u = Loom_Reduce_Integer( id, LOOM_OP_MIN ); for( r = 0, i = 1; i < s; r = MIN(i,r), ++i ) {}; assert( r == u );
  u = Loom_Reduce_Integer( id, LOOM_OP_MAX ); for( r = 0, i = 1; i < s; r = MAX(i,r), ++i ) {}; assert( r == u );

  u = Loom_Scan_Integer( id, LOOM_OP_ADD ); for( r = 0, i = 1; i < id; r += i, ++i ) {}; assert( r == u );
  u = Loom_Scan_Integer( id, LOOM_OP_OR  ); for( r = 0, i = 1; i < id; r |= i, ++i ) {}; assert( r == u );
  u = Loom_Scan_Integer( id, LOOM_OP_AND ); for( r = -1, i = 0; i < id; r &= i, ++i ) {}; assert( r == u );
  u = Loom_Scan_Integer( id, LOOM_OP_XOR ); for( r = 0, i = 1; i < id; r ^= i, ++i ) {}; assert( r == u );
  u = Loom_Scan_Integer( id, LOOM_OP_MIN ); for( r = -1, i = 0; i < id; r = MIN(i,r), ++i ) {}; assert( r == u );
  u = Loom_Scan_Integer( id, LOOM_OP_MAX ); for( r = 0, i = 1; i < id; r = MAX(i,r), ++i ) {}; assert( r == u );

  d = Loom_Reduce_Floating( id, LOOM_OP_ADD ); for( v = 0, i = 1; i < s; v += i, ++i ) {}; assert( v == d );
  d = Loom_Reduce_Floating( id, LOOM_OP_MIN ); for( v = 0, i = 1; i < s; v = MIN(i,v), ++i ) {}; assert( v == d );
  d = Loom_Reduce_Floating( id, LOOM_OP_MAX ); for( v = 0, i = 1; i < s; v = MAX(i,v), ++i ) {}; assert( v == d );

  d = Loom_Scan_Floating( id, LOOM_OP_ADD ); for( v = 0, i = 1; i < id; v += i, ++i ) {}; assert( v == d );
  d = Loom_Scan_Floating( id, LOOM_OP_MIN ); for( v = HUGE_VAL, i = 0; i < id; v = MIN(i,v), ++i ) {}; assert( v == d );
  d = Loom_Scan_Floating( id, LOOM_OP_MAX ); for( v = -HUGE_VAL, i = 0; i < id; v = MAX(i,v), ++i ) {}; assert( v == d );
}

int main( int argc, char *argv[] )
{
  assert(loom_create( N(12), LOOM_OVERSUBSCRIBE ) == 0);

  loom_enqueue_parallel( N(12), reduce, NULL, 0 );

  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
