#define _GNU_SOURCE
#undef NDEBUG
#include <assert.h>
#include <pthread.h>
#include <stdio.h>

#include "loom.h"

#define PREFIX "bind-1> "

// Redhat 5 suport
#ifndef CPU_EQUAL
#include <string.h>
#define CPU_EQUAL(A,B) (0 == memcmp(A,B,sizeof(cpu_set_t)))
#endif

void print_affinity( const char* tag, cpu_set_t* cpu_set )
{
  char buf[4096];
  int  j = 0;
  
  j += snprintf( &buf[j], sizeof(buf) - j, PREFIX "%s: ", tag);
  if( loom_exists() )
    j += snprintf( &buf[j], sizeof(buf) - j, "thread (%2u,%2u) of %2u: ",
                   loom_warp_id(), loom_thread_id(), loom_warp_size() );
  int       i;

  for( i = 0; i < CPU_SETSIZE; ++i )
    if( CPU_ISSET( i, cpu_set ) )
      j += snprintf( &buf[j], sizeof(buf) - j, "%u ", i );

  j += snprintf( &buf[j], sizeof(buf) - j, "\n" );

  printf( "%s", buf );
}

void test(void)
{
  int n = loom_default_threads();

  cpu_set_t base_cpu_set, cpu_set;
  assert( pthread_getaffinity_np( pthread_self(), sizeof(cpu_set_t), &base_cpu_set ) == 0 );

  print_affinity( "Initially", &base_cpu_set );

  assert( loom_create( n, LOOM_BIND ) == 0 );
  assert( loom_default_threads() == n );
  assert( pthread_getaffinity_np( pthread_self(), sizeof(cpu_set_t), &cpu_set ) == 0 );
  print_affinity( "After creating loom", &cpu_set );

  assert( loom_destroy( 0 ) == 0 );
  assert( loom_default_threads() == n );
  assert( pthread_getaffinity_np( pthread_self(), sizeof(cpu_set_t), &cpu_set ) == 0 );
  print_affinity( "After destroying loom", &cpu_set );
  assert( CPU_EQUAL( &base_cpu_set, &cpu_set ) );

  assert( loom_create( n, LOOM_BIND ) == 0 );
  assert( loom_default_threads() == n );
  assert( pthread_getaffinity_np( pthread_self(), sizeof(cpu_set_t), &cpu_set ) == 0 );
  print_affinity( "After resuming loom", &cpu_set );

  assert( loom_destroy( LOOM_CLEANUP ) == 0 );
  assert( loom_default_threads() == n );
  assert( pthread_getaffinity_np( pthread_self(), sizeof(cpu_set_t), &cpu_set ) == 0 );
  print_affinity( "After cleanup", &cpu_set );
  assert( CPU_EQUAL( &base_cpu_set, &cpu_set ) );

  // loom_default_threads reinits loom_hw.  want it destroyed so
  // we can modify environment for testing.
  assert( loom_create( n, LOOM_BIND ) == 0 );
  assert( loom_destroy( LOOM_CLEANUP ) == 0 );
}

int main( int argc, char *argv[] )
{
  test();
  
  assert( 0 == setenv("LOOM_LOCALITY_SET", "0x1", 1) );
  test();
  
  return 0;
}
