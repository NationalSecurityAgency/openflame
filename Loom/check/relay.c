#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include "loom.h"

typedef struct in_t
{
  int *x;
  int  min;
  int  max;
} in_t;

typedef struct out_t
{
  int a_min;
  int a_max;
  int b_min;
  int b_max;
} out_t;

void *assign( void * argument )
{
  in_t *info = (in_t *) argument;

  if( info->max - info->min < 3 )
    {
      for( int i = info->min; i < info->max; ++i )
        info->x[i] = i;
      return NULL;
    }
  else
    {
      out_t *next = malloc( sizeof(out_t) );
      
      next->a_min = info->min;
      next->a_max = next->a_min + (info->max - info->min) / 2;

      next->b_min = next->a_max;
      next->b_max = info->max;

      return next;
    }
}

int main( int argc, char *argv[] )
{
  assert(loom_create( N(11), LOOM_OVERSUBSCRIBE ) == 0);

  int size = 1 << 16;
  int *x   = malloc( size * sizeof(int) );

  in_t *next = (in_t *) malloc( sizeof(in_t) );
  next->x = x;
  next->min = 0;
  next->max = size;

  loom_enqueue_serial( N(1), assign, next, LOOM_FREE );

  int rc;
  do {
    void *result = NULL;
    rc = loom_poll_result( &result, 1e-10, LOOM_POLL_ANY | LOOM_POLL_ASSIST );

    if ( rc == LOOM_SUCCESS ) {
      out_t *prev = (out_t *)result;
      next      = (in_t *) malloc( sizeof(in_t) );
      next->x   = x;
      next->min = prev->a_min;
      next->max = prev->a_max;

      loom_enqueue_serial( N(1), assign, next, LOOM_FREE );

      next      = (in_t *) malloc( sizeof(in_t) );
      next->x   = x;
      next->min = prev->b_min;
      next->max = prev->b_max;

      loom_enqueue_serial( N(1), assign, next, LOOM_FREE );

      free(prev);
    }
  } while ( rc != LOOM_FINISHED );
  
  for( int i = 0; i < size; i++)
    assert( x[i] == i );

  free(x);

  assert(loom_destroy( LOOM_CLEANUP ) == 0);
  return 0;
}
