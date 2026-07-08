#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "loom.h"

#define PREFIX "corp-0> "

void C( void *arg)
{
  char *m = (char *) arg;
  printf( PREFIX "%u/%u %s\n", loom_thread_id(), loom_warp_size(), m);
  Loom_Execute();
}

void *a( void *arg)
{
  char *m = (char *) arg;
  printf( PREFIX "%u/%u %s\n", loom_thread_id(), loom_warp_size(), m);
  
  loom_enqueue_parallel( N(3), C, "call B", 0 );
  loom_enqueue_parallel( N(2), C, "call B", 0 );
  loom_enqueue_parallel( N(5), C, "call B", 0 );

  loom_wait();

  return NULL;
}


int main( int argc, char *argv[])
{
  assert(loom_create( N(8), 0 ) == 0);

  loom_enqueue_parallel( N(3), C, "call A", 0 );
  loom_enqueue_serial( N(5), a, "call a", 0 );

  loom_wait();

  assert(loom_destroy( LOOM_CLEANUP ) == 0);
  
  return 0;
}
