#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sys/time.h>

#include "loom.h"

#define PREFIX "post-1> "

typedef struct post_t
{
  int tid;
  int id;
} post_t;

static void generate(void *a)
{
  post_t *p = malloc(sizeof(post_t));
  p->tid    = loom_thread_id();
  p->id     = 0;

  struct timespec s = { .tv_sec = 0, .tv_nsec = 80000000};
  nanosleep( &s, NULL);
  loom_post_result( p, 0 );

  post_t *q = malloc(sizeof(post_t));
  q->tid    = loom_thread_id();
  q->id     = 1;

  struct timespec t = { .tv_sec = 0, .tv_nsec = 80000000};
  nanosleep( &t, NULL);
  loom_post_result( q, 0 );
}

int main( int argc, char *argv[])
{
  int rc, i, n = 16;

  assert(loom_create( N(8), 0 ) == 0);

  for( i = 0; i < n; i++)
    loom_enqueue_parallel( N(2), generate, NULL, 0 );

  int counts[2] = { 0, 0 };
  while (1) {
    void *q = NULL;
    rc = loom_poll_result( &q, 0.05, LOOM_POLL_ANY | LOOM_POLL_ASSIST );
    assert( rc == LOOM_SUCCESS || rc == LOOM_TIMEDOUT || rc == LOOM_FINISHED );

    if ( rc == LOOM_SUCCESS ) {
      post_t *p = (post_t *)q;
      printf( "%6u %6u\n", p->tid, p->id);
      assert( p->id == 0 || p->id == 1 );
      counts[p->id] += 1;
      free(p);
    }
    else if ( rc == LOOM_TIMEDOUT )
      printf( "Timeout\n" );
    else {
      printf( "Finished\n" );
      break;
    }
  }
  fflush(stdout);

  assert(counts[0] == 2 * n && counts[1] == 2 * n);
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
