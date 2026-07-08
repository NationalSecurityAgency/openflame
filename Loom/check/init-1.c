#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "init-1> "

int main( int argc, char *argv[])
{
  assert( loom_create( N(4), 0 ) == 0 );

  assert( loom_create( N(4), 0 ) == LOOM_EXISTS );

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  return 0;
}
