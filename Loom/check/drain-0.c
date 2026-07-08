#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include <sys/time.h>
#include <pthread.h>

#include "loom.h"

#define PREFIX "drain-0> "

static void one(void *a)
{
  char *str = (char *) a;

  printf( PREFIX "One '%s' on %u\n", str, (int) pthread_self());

  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);
}

static void Four(void *a)
{
  printf( PREFIX "Four START %u of %u\n", loom_thread_id(), loom_warp_size());
  
  if( loom_thread_id() == 0)
    {
      loom_enqueue_parallel( N(1), one, "call 0", 0 );
      loom_enqueue_parallel( N(1), one, "call 1", 0 );
      loom_enqueue_parallel( N(1), one, "call 2", 0 );
      loom_enqueue_parallel( N(1), one, "call 3", 0 );
      loom_enqueue_parallel( N(1), one, "call 4", 0 );
      loom_enqueue_parallel( N(1), one, "call 5", 0 );
      loom_enqueue_parallel( N(1), one, "call 6", 0 );
    }

  Loom_Execute();

  printf( PREFIX "Four END   %u of %u\n", loom_thread_id(), loom_warp_size());

}

int main( int argc, char *argv[])
{
  assert(loom_create( N(8), 0 ) == 0);
  loom_enqueue_parallel( N(4), Four, NULL, 0 );
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
