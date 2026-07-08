#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <pthread.h>

#include "loom.h"

#define PREFIX "tree-1> "

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

int sync_fetch_and_add_int( int *address, int value)
{
  int rtn;

  pthread_mutex_lock( &mutex);

  rtn       = *address;  
  *address += value;

  pthread_mutex_unlock( &mutex);

  return rtn;
}

static int task_id;

static void spawn(void *arg)
{
  int size    = loom_warp_size();
  int id      = loom_thread_id();
  int task    = sync_fetch_and_add_int(&task_id, 1);

  fprintf( stderr, PREFIX "%3u of %3u :: task %3u\n", id, size, task);

  if(size > 1)
    if( id < 2)
      loom_enqueue_parallel( N(size/2), spawn, NULL, 0 );
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(8), 0 ) == 0);
  loom_enqueue_parallel( N(8), spawn, NULL, 0 );
  loom_wait();

  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
