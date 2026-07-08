#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <sys/select.h>

#include "loom.h"
#include "hardware.h"

#define PREFIX "bind-0> "

void parallel( void *argument )
{
  char buf[4096];
  int  j = 0;
  
  j += snprintf( &buf[j], sizeof(buf) - j, PREFIX "thread (%2u,%2u) : ", loom_warp_id(), loom_thread_id() );
  
  int  i, size;
  int *lid = NULL;
  int *pid = NULL;

  size = loom_hw_get_thread_binding( &pid, &lid );

  for( i = 0; i < size; ++i )
      j += snprintf( &buf[j], sizeof(buf) - j, "%u/%u ", pid[i], lid[i] );

  j += snprintf( &buf[j], sizeof(buf) - j, "\n" );

  printf( "%s", buf );

  free(lid);
  free(pid);

  struct timespec timeout = { .tv_nsec = 100000000 };
  pselect( 0, NULL, NULL, NULL, &timeout, NULL );
}


int main( int argc, char *argv[])
{
  assert( loom_create( N(8), LOOM_BIND ) == 0 );

  printf( PREFIX "warp size: %u\n", loom_warp_size());

  loom_enqueue_parallel( N(4), parallel, NULL, 0 );
  loom_enqueue_parallel( N(4), parallel, NULL, 0 );
  loom_enqueue_parallel( N(4), parallel, NULL, 0 );
  loom_enqueue_parallel( N(4), parallel, NULL, 0 );

  loom_wait();

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );

  return 0;
}
