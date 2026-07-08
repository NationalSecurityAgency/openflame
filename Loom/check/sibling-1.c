#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <inttypes.h>
#include <pthread.h>

#include "loom.h"

#define PREFIX "sibling-1> "

static void child(void *arg)
{
  uint64_t value = Loom_Scan_Integer( 1, LOOM_OP_ADD );

  fprintf( stderr, PREFIX "%016"PRIx64" Child[%3u] (warp %2d) [%"PRIu64"]\n", (uint64_t) pthread_self(), loom_thread_id(), loom_warp_id(), value);
  
  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);
}

static void sibling(void *arg)
{
  fprintf( stderr, PREFIX "%016"PRIx64" Sibling[%3u] (warp %2d)\n", (uint64_t) pthread_self(), loom_thread_id(), loom_warp_id());

  if( loom_thread_id() == 0)
    loom_enqueue_parallel( N(2), child, NULL, 0 );

  if( loom_thread_id() == 1)
    loom_enqueue_parallel( N(2), child, NULL, 0 );

  Loom_Execute();
}

static void *f(void *arg)
{
  loom_enqueue_parallel( N(2), sibling, NULL, 0 );
  loom_enqueue_parallel( N(4), sibling, NULL, 0 );
  loom_enqueue_parallel( N(6), sibling, NULL, 0 );
  loom_enqueue_parallel( N(7), sibling, NULL, 0 );

  loom_wait();

  return NULL;
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(8), 0 ) == 0);
  loom_enqueue_serial( loom_warp_size(), f, NULL, 0 );
  loom_wait();
  assert(loom_destroy( LOOM_CLEANUP ) == 0);
  return 0;
}
