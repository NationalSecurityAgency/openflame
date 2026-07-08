#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sched.h>

#include "loom.h"

#define PREFIX "poll-1> "

static volatile int gate = 0;

void *now( void *argument )
{
  printf( PREFIX "now is posting\n" );

  return (void *) 1;
}

void *sec( void * argument )
{
  __sync_fetch_and_add( &gate, 1 );

  printf( PREFIX "sec is waiting on gate\n" );
  
  while( gate == 1 );

  printf( PREFIX "sec past gate\n" );

  return (void *) 2;
}

int main( int argc, char *argv[] )
{
  assert(loom_create( N(2), 0 ) == 0);
  
  loom_enqueue_serial( N(1), now, NULL, 0 );
  loom_wait();

  void *x = NULL; 

  assert( loom_poll_result( &x, 0, LOOM_POLL_ANY ) == LOOM_SUCCESS );
  printf( PREFIX "%p\n", x );

  loom_enqueue_serial( N(1), sec, NULL, 0 );

  assert( loom_poll_result( &x, 0, LOOM_POLL_ANY ) == LOOM_NOTHING );

  while( gate == 0 );

  printf( PREFIX "main past gate\n" );

  assert( loom_poll_result( &x, 0.1, LOOM_POLL_ANY ) == LOOM_TIMEDOUT );

  __sync_fetch_and_add( &gate, -1 );

  assert( loom_poll_result( &x, LOOM_FOREVER, LOOM_POLL_ANY ) == LOOM_SUCCESS );
  printf( PREFIX "%p\n", x );

  assert(loom_destroy( LOOM_CLEANUP ) == 0);
  
  return 0;
}
