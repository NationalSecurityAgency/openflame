#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"

#define PREFIX "auto-drain-0> "

static void target_p( void *argument )
{
  fprintf( stderr, PREFIX "Running %2d (warp %2d)\n", loom_thread_id(), loom_warp_id() );

  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);
}

static void *target_s( void *argument )
{
  fprintf( stderr, PREFIX "Running %2d (warp %2d)\n", loom_thread_id(), loom_warp_id() );

  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);

  return NULL;
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(11), LOOM_OVERSUBSCRIBE ) == 0);
  loom_enqueue_parallel( N(3), target_p, NULL, 0 );
  loom_enqueue_serial( N(3), target_s, NULL, 0 );
  loom_enqueue_parallel( N(3), target_p, NULL, 0 );
  loom_enqueue_serial( N(3), target_s, NULL, 0 );
  loom_enqueue_parallel( N(3), target_p, NULL, 0 );
  loom_enqueue_serial( N(3), target_s, NULL, 0 );
  loom_enqueue_parallel( N(3), target_p, NULL, 0 );
  loom_enqueue_serial( N(3), target_s, NULL, 0 );
  loom_enqueue_parallel( N(3), target_p, NULL, 0 );
  loom_enqueue_serial( N(3), target_s, NULL, 0 );
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
