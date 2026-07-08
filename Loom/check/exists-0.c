#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "exists-0> "

int main( int argc, char *argv[])
{
  assert( loom_exists() == 0 );

  assert( loom_create( N(2), 0 ) == 0 );

  assert( loom_exists() == LOOM_SERIAL_WARP );

  assert( loom_destroy( 0 ) == 0 );
  
  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  assert( loom_exists() == 0 );

  return 0;
}
