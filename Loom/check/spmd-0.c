#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "spmd-0> "

int main( int argc, char *argv[] )
{
  assert( loom_create_spmd( N(4), argc, argv, 0 ) == 0 );

  fprintf( stderr, PREFIX "I am spmd thread %u of %u\n", loom_thread_id(), loom_warp_size());

  Loom_Barrier();

  fprintf( stderr, PREFIX "%u after barrier\n", loom_thread_id() );

  return 0;
}
