#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "version> "

int main( int argc, char *argv[])
{
  assert( loom_create( N(8), 0 ) == 0 );
  
  printf( PREFIX "loom version is '%s'\n", loom_version );

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  return 0;
}
