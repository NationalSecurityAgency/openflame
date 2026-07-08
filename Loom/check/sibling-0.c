#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"

#define PREFIX "sibling-0> "

static void *call0( void *arg)
{
  fprintf( stderr, PREFIX "Hello   from %2d (warp %2d)\n", loom_thread_id(), loom_warp_id());

  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);
  
  fprintf( stderr, PREFIX "Goodbye from %2d (warp %2d)\n", loom_thread_id(), loom_warp_id());

  return NULL;
}

static void F( void *arg)
{
  loom_enqueue_serial( N(2), call0, NULL, 0 );
  loom_enqueue_serial( N(2), call0, NULL, 0 );

  Loom_Execute();
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(6), 0 ) == 0);
  loom_enqueue_parallel( N(6), F, NULL, 0 );
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
