#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"

#define PREFIX "tree-0> "

static void f2(void *arg)
{
  fprintf( stderr, PREFIX "Start %s %3u of %3u\n", __func__, loom_thread_id(), loom_warp_size());

  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);

  fprintf( stderr, PREFIX "Stop  %s %3u of %3u\n", __func__, loom_thread_id(), loom_warp_size());
}

static void f3(void *arg)
{
  fprintf( stderr, PREFIX "Start %s %3u of %3u\n", __func__, loom_thread_id(), loom_warp_size());
  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);

  fprintf( stderr, PREFIX "Stop  %s %3u of %3u\n", __func__, loom_thread_id(), loom_warp_size());
}

static void f0(void *arg)
{
  fprintf( stderr, PREFIX "Start %s %3u of %3u\n", __func__, loom_thread_id(), loom_warp_size());

  if( loom_thread_id() == 0)
    {
      loom_enqueue_parallel( N(3), f2, NULL, 0 );
      loom_enqueue_parallel( N(2), f3, NULL, 0 );
    }

  fprintf( stderr, PREFIX "Stop  %s %3u of %3u\n", __func__, loom_thread_id(), loom_warp_size());
}

static void f1(void *arg)
{
  fprintf( stderr, PREFIX "Start %s %3u of %3u\n", __func__, loom_thread_id(), loom_warp_size());
  
  struct timespec s = { .tv_sec = 0, .tv_nsec = 100000000 };
  nanosleep( &s, NULL);

  fprintf( stderr, PREFIX "Stop  %s %3u of %3u\n", __func__, loom_thread_id(), loom_warp_size());
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(8), 0 ) == 0);

  fprintf( stderr, PREFIX "Start %s\n", __func__);

  loom_enqueue_parallel( N(6), f0, NULL, 0 );
  loom_enqueue_parallel( N(2), f1, NULL, 0 );

  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
