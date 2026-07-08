#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"

#define PREFIX "post-0> "

typedef struct post_t
{
  int     thread_id;
  int     warp_size;
  int64_t id;

} post_t;

static void generate(void *a)
{
  int64_t i = (int64_t) a;
  post_t *p = malloc(sizeof(post_t));

  p->thread_id = loom_thread_id();
  p->warp_size = loom_warp_size();
  p->id        = i;

  loom_post_result( p, 0 );
}

int main( int argc, char *argv[])
{
  assert(loom_create( N(8), 0 ) == 0);

  int64_t rc, i, n = 1024;
  
  for( i = 0; i < n; i++)
    loom_enqueue_parallel( N(2), generate, (void *) i, 0 );

  int64_t totals[2] = { 0, 0 };
  while (1) {
    void *q = NULL;
    rc = loom_poll_result( &q, 0.0, LOOM_POLL_ANY | LOOM_POLL_ASSIST );
    assert( rc == LOOM_SUCCESS || rc == LOOM_NOTHING || rc == LOOM_FINISHED );

    if ( rc == LOOM_SUCCESS ) {
      post_t *p = (post_t *)q;
      printf( "%6u %6u %6lu\n", p->thread_id, p->warp_size, p->id);
      assert(p->thread_id >= 0 && p->thread_id < 2 && p->warp_size == 2);
      totals[p->thread_id] += p->id;
      free(p);
    }
    else if (rc == LOOM_NOTHING )
      printf( "Nothing\n" );
    else {
      printf( "Finished\n" );
      break;
    }
  }
  fflush(stdout);

  int64_t expect = n * (n - 1) / 2;
  assert(totals[0] == expect && totals[1] == expect);
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}
