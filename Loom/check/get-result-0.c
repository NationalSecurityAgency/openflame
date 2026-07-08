#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "loom.h"

#define PREFIX "get-result-0> "

void *post_it( void * argument )
{
  uint64_t *p = malloc(sizeof(uint64_t));
  loom_post_result( p, 0 );

  return malloc(sizeof(uint64_t));
}

static void generate( void * argument )
{
  loom_enqueue_serial( N(1), post_it, NULL, 0 );

  Loom_Execute();

  uint64_t i = 0, *p;

  uint64_t total = loom_warp_size() * 2;

  while( Loom_Reduce_Integer( i, LOOM_OP_ADD ) < total )
    {
      if( (p = loom_get_result()) != NULL )
        {
          printf( "%2u of %2u : %16p\n", loom_thread_id(), loom_warp_size(), p );
          free(p);

          i += 1;
        }
    }
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(8), 0 ) == 0);
  
  loom_enqueue_parallel( N(8), generate, NULL, 0 );

  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
