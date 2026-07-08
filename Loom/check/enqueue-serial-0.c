#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"

#define PREFIX "enqueue-serial-0> "

static void *child( void *argument )
{
  fprintf( stderr, PREFIX "%2d of %2d (warp %2d)\n", loom_thread_id(), loom_warp_size(), loom_warp_id() );

  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);

  return NULL;
}

static void *parent( void *arg)
{
  loom_enqueue_serial( N(1), child, NULL, 0 );
  loom_enqueue_serial( N(2), child, NULL, 0 );
  loom_enqueue_serial( N(3), child, NULL, 0 );

  return NULL;
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(6), 0 ) == 0);
  loom_enqueue_serial( N(6), parent, NULL, 0 );
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
