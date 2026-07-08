#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <time.h>

#include "loom.h"

#define PREFIX "poll-0> "

void *now( void *argument )
{
  printf( PREFIX "now is posting\n" );

  return (void *) 1;
}

void *sec( void * argument )
{
  struct timespec timeout = { .tv_nsec = 100000000 };

  printf( PREFIX "sec is sleeping\n" );
  pselect( 0, NULL, NULL, NULL, &timeout, NULL );
  printf( PREFIX "sec is posting\n" );
  
  return (void *) 2;
}

int main( int argc, char *argv[] )
{
  assert( loom_create( N(1), 0 ) == 0 );
  
  loom_enqueue_serial( N(1), now, NULL, 0 );
  loom_wait();

  void *x = NULL; 

  assert( loom_poll_result( &x, 0, LOOM_POLL_ANY | LOOM_POLL_ASSIST ) == LOOM_SUCCESS );
  printf( PREFIX "%p\n", x );

  loom_enqueue_serial( N(1), sec, NULL, 0 );
  assert( loom_poll_result( &x, 0, LOOM_POLL_ANY | LOOM_POLL_ASSIST ) == LOOM_NOTHING );

  assert( loom_poll_result( &x, 2, LOOM_POLL_ANY | LOOM_POLL_ASSIST ) == LOOM_SUCCESS );
  printf( PREFIX "%p\n", x );

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );
  
  return 0;
}
