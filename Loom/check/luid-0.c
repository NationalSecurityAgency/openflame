#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include "loom.h"

#define PREFIX "luid-0> "

void Node(void *argument)
{
  int tid = loom_thread_id();
  int wid = loom_warp_id();

  printf( PREFIX "%d : %d\n", tid, wid );

  uint32_t v = 1664525 * tid + 1013904223;
  double   x = v / 4294967296.0;

  struct timespec a = { .tv_sec = 0, .tv_nsec = x * wid };
  nanosleep( &a, NULL );
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(14), LOOM_OVERSUBSCRIBE ) == 0);
  
  int i;

  for( i = 0; i < 100; i++)
    loom_enqueue_parallel( N((i % 4) + 1), Node, NULL, 0 );
  
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
