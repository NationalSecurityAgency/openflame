#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>

#include "loom.h"

typedef struct control_t
{
  double   tolerance;
  uint32_t iterations;
  uint64_t seed;
} control_t;

void scatter(void *argument);

int main( int argc, char *argv[])
{
  int threads = N(4);

  control_t control = { .tolerance  = 1e-6,
                        .iterations = 1 << 16,
                        .seed       = 0x123 };
  
  assert(loom_create( threads, 0 ) == 0);
  loom_enqueue_parallel( threads, scatter, &control, 0 );
  assert(loom_destroy( LOOM_CLEANUP ) == 0);

  return 0;
}

void scatter(void *argument)
{
  control_t *control  = (control_t *) argument;
  double     pi       = 0.0;
  uint64_t   in       = 0;
  uint64_t   out      = 0;

  uint64_t   global_in;
  uint64_t   global_out;
  double     last;
  char       bytes[256];

  int32_t r_x;
  int32_t r_y;
#if HAVE_RANDOM_R
  struct random_data rng = { .state = NULL };
  initstate_r( control->seed ^ loom_thread_id(), bytes, 256, &rng );
# define randomize_x_y() do { \
  random_r(&rng, &r_x); \
  random_r(&rng, &r_y); \
} while (0)
#elif HAVE_RAND_R
  unsigned int state = (unsigned int)(control->seed^loom_thread_id());
# define randomize_x_y() do { \
  r_x = rand_r(&state); \
  r_y = rand_r(&state); \
} while(0)
#else
# error This test requires a reentrant random number generation facility.
#endif

  do
    {
      last = pi;
      for( uint64_t i = 0; i < control->iterations; i++)
        {
          randomize_x_y();

          double x = 2.0 * r_x/RAND_MAX - 1.0;
          double y = 2.0 * r_y/RAND_MAX - 1.0;
          if   (x*x + y*y <= 1.0) in  += 1;
          else                    out += 1;
        }

      global_in  = Loom_Reduce_Integer( in , LOOM_OP_ADD );
      global_out = Loom_Reduce_Integer( out, LOOM_OP_ADD );

      pi = (double) 4.0 * global_in / (global_in + global_out);

      if( loom_thread_id() == 0)
        printf( "Pi = %10.8lf  %lu :: %lu\n", pi, global_in, global_out);
    }
  while( fabs(pi - last)/pi >= control->tolerance);
}

