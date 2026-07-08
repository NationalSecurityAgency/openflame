#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <micro64.h>
#include <bitops.h>

#include "dynamic_strings/int_list.h"

int main (int argc, char *argv[])

{
  int64_t ret, i, j, count;
  mpp_int_list *r=NULL, *s=NULL, *t=NULL;

  r = mpp_int_list_create( " ", NULL );
  if (r)  printf( "r: %ld\n", mpp_int_list_count( r ) );
  else    printf(" r: failed\n" );

  s = mpp_int_list_create( "", NULL );
  if (s)  printf( "s: %ld\n", mpp_int_list_count( s ) );
  else    printf(" s: failed\n" );

  for (i = 1; i < argc; i++) {
    printf( "will parse: %s\n", argv[i] );
    t = mpp_int_list_create( argv[i], NULL );

    if (NULL == t) {
      printf(" t: failed\n" );
      exit( 1 );
    }
    count = mpp_int_list_count( t );
    printf( "t: %ld  [forward]\n", count );
    for (j = 0; j < count; j++) {
      ret = mpp_int_list_next( t );
      if (ret < 0) {
        printf(" ERROR: %ld\n", ret );
        break;
      }
      printf( "t: %12ld -> %12ld\n", j, ret );
    }

#if 0
    mpp_int_list_reset( t );
    printf( "t: %ld  [again]\n", count );
    for (j = 0; j < count; j++) {
      ret = mpp_int_list_next( t );
      if (ret < 0) {
        printf(" ERROR: %ld\n", ret );
        break;
      }
      printf( "t: %12ld -> %12ld\n", j, ret );
    }
#endif

    printf( "t: %ld  [backwards]\n", count );
    for (j = count-1; j >= 0; j--) {
      ret = mpp_int_list_ith( t, j );
      if (ret < 0) {
        printf(" ERROR: %ld\n", ret );
        break;
      }
      printf( "t: %12ld -> %12ld\n", j, ret );
    }

    ret = mpp_int_list_destroy( t );
  }
  
  ret = mpp_int_list_destroy( r );
  ret = mpp_int_list_destroy( s );
}

