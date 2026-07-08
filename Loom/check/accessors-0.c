#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "accessors-0> "

void parallel( void *argument )
{
  printf( PREFIX "PARALLEL warp size: %u\n", loom_warp_size() );
  printf( PREFIX "PARALLEL thread id: %u\n", loom_thread_id() );
  printf( PREFIX "PARALLEL warp id  : %u\n", loom_warp_id() );
  printf( PREFIX "Global id     : %u\n", loom_global_id() );
  printf( PREFIX "Global size   : %u\n", loom_global_size() );
}

void *serial( void *argument )
{
  printf( PREFIX "SERIAL warp size: %u\n", loom_warp_size() );
  printf( PREFIX "SERIAL thread id: %u\n", loom_thread_id() );
  printf( PREFIX "SERIAL warp id  : %u\n", loom_warp_id() );
  printf( PREFIX "Global id     : %u\n", loom_global_id() );
  printf( PREFIX "Global size   : %u\n", loom_global_size() );

  return NULL;
}

int main( int argc, char *argv[])
{
  assert( loom_create( N(7), 0 ) == 0 );

  printf( PREFIX "EXISTS        : %u\n", loom_exists() );
  printf( PREFIX "DEFAULT       : %u\n", loom_default_threads() );
  printf( PREFIX "threads/core  : %u\n", loom_threads_per_core() );
  printf( PREFIX "ROOT warp size: %u\n", loom_warp_size() );
  printf( PREFIX "ROOT thread id: %u\n", loom_thread_id() );
  printf( PREFIX "ROOT warp id  : %u\n", loom_warp_id() );
  printf( PREFIX "Global id     : %u\n", loom_global_id() );
  printf( PREFIX "Global size   : %u\n", loom_global_size() );

  loom_enqueue_parallel( N(7), parallel, NULL, 0 );
  loom_enqueue_serial( N(7), serial, NULL, 0 );
 
  loom_wait();

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  return 0;
}
