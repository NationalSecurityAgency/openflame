#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "spmd-1> "

void check_error_p( void *argument )
{
  assert( loom_create_spmd( N(4), 0, NULL, 0 ) == LOOM_CONTEXT );
}

void* check_error_s( void *argument )
{
  assert( loom_create_spmd( N(4), 0, NULL, 0 ) == LOOM_CONTEXT );
  return NULL;
}

int main( int argc, char *argv[])
{
  assert( loom_create_spmd( N(4), argc, argv, 0 ) == 0 );

  fprintf( stderr, PREFIX "I am spmd thread %u of %u\n", loom_thread_id(), loom_warp_size());

  loom_enqueue_parallel( N(4), check_error_p, NULL, 0 );

  Loom_Barrier();

  fprintf( stderr, PREFIX "%u after barrier\n", loom_thread_id() );

  loom_enqueue_serial( N(4), check_error_s, NULL, 0 );

  Loom_Barrier();

  fprintf( stderr, PREFIX "%u after barrier\n", loom_thread_id() );

  return 0;
}
