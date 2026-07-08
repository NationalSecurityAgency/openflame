// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include "loom.h"

void DoIt(void *ignore)
{
  printf("Hello from %d of %d (warp id %d)\n",
         loom_thread_id(), loom_warp_size(), loom_warp_id());
}

int main(int argc, char *argv[])
{ 
  loom_create(8,0);

  printf("after loom create: %d\n", loom_warp_size());

  for (int i = 0; i < 2; ++i)
    loom_enqueue_parallel(loom_warp_size(), DoIt, NULL, 0);
  
  loom_wait();

  loom_destroy(0);
  return 0;
}
