#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "global> "

static void Echo(void)
{
  printf( PREFIX "Hello from %u of %u\n", loom_global_id(), loom_global_size() );
}
LOOMIFY_PARALLEL( static, Echo, void );

int main( int argc, char *argv[])
{
  assert( loom_create( N(8), 0 ) == 0 );
  
  loom_enqueue_parallel( loom_warp_size(), LOOM_TASK( Echo ) );
  
  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  return 0;
}
