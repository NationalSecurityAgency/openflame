#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "loom.h"

#define PREFIX "reduce-0> "

void reduce( void *argument )
{
  uint64_t id = loom_thread_id();
  uint64_t v  = Loom_Reduce_Integer( id, LOOM_OP_ADD );

  printf( PREFIX " %lu on %lu\n", v, id );
}

int main( int argc, char *argv[] )
{
  assert(loom_create( N(12), LOOM_OVERSUBSCRIBE ) == 0);

  loom_enqueue_parallel( N(12), reduce, NULL, 0 );
  
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
