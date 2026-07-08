#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "loom.h"

#define PREFIX "broadcast-0> "

void broadcast( void *argument )
{
  uint64_t id = loom_thread_id();
  
  Loom_Broadcast( 0, sizeof(uint64_t), &id );
  assert(id == 0);

  printf( PREFIX " %lu on %u\n", id, loom_thread_id() );
}

int main( int argc, char *argv[] )
{
  assert(loom_create( 8, 0 ) == 0);

  loom_enqueue_parallel( 8, broadcast, NULL, 0 );
  
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
