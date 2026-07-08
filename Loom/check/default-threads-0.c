#include <stdio.h>
#include "loom.h"

#define PREFIX "default-threads-0> "

int main( int argc, char *argv[])
{
  int default_threads = loom_default_threads();

  fprintf( stderr, PREFIX "default threads = %u\n", default_threads );

  return 0;
}
