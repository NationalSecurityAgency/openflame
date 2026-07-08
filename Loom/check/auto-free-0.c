#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"

#define PREFIX "auto-free-0> "

static void target_p( void *argument )
{
  uint64_t *value = (uint64_t *) argument;

  fprintf( stderr, PREFIX "%2d of %2d %16p\n", loom_thread_id(), loom_warp_size(), value );
}

static void *target_s( void *argument )
{
  uint64_t *value = (uint64_t *) argument;

  fprintf( stderr, PREFIX "%2d of %2d %16p\n", loom_thread_id(), loom_warp_size(), value );

  return NULL;
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(13), LOOM_OVERSUBSCRIBE ) == 0);

  int i;

  for( i = 0; i < 6; ++i )
    {
      {
        uint64_t *value = (uint64_t *) malloc( sizeof(uint64_t) );
        *value = i;

        loom_enqueue_parallel( N(4), target_p, value, LOOM_FREE );
      }

      {
        uint64_t *value = (uint64_t *) malloc( sizeof(uint64_t) );
        *value = i;
        
        loom_enqueue_serial( N(4), target_s, value, LOOM_FREE );
      }
    }

  loom_wait();

  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
