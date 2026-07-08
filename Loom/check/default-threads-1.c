#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "loom.h"

#define PREFIX "default-threads-1> "

static void call0( void *arg)
{
  fprintf( stderr, PREFIX "Hello from %d\n", loom_thread_id() );
}

int main( int argc, char *argv[])
{
  assert( loom_create( 0, 0 ) == 0 );

  loom_enqueue_parallel( loom_warp_size(), call0, NULL, 0 );

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  return 0;
}
