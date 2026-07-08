#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "init-0> "

int main( int argc, char *argv[])
{
  assert( loom_create( N(8), 0 ) == 0 );

  printf( PREFIX "warp size: %u\n", loom_warp_size());
  assert( loom_warp_size() == 8 );

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  return 0;
}
