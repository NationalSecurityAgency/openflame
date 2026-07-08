#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

#include "loom.h"

#define PREFIX "cache-1> "

static void Show(int i)
{
  printf( "%2d of %2d\n", loom_thread_id(), loom_warp_size() );
}
LOOMIFY_PARALLEL( static, Show, int, i );


int main(int argc, char *argv[])
{
  int i;

  for( i = 0; i < 20; ++i )
  {
    assert( loom_create( i + 1, LOOM_OVERSUBSCRIBE ) == 0 );
    loom_enqueue_parallel( loom_warp_size(), LOOM_TASK( Show, 0 ) );
    loom_wait();
    assert( loom_destroy( 0 ) == 0 );
  }

  assert( loom_create( i + 1, LOOM_OVERSUBSCRIBE ) == 0 );
  loom_enqueue_parallel( loom_warp_size(), LOOM_TASK( Show, 0 ) );
  loom_wait();
  assert( loom_destroy( LOOM_CLEANUP ) == 0 );
  
  return 0;
}
