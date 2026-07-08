// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "loom.h"

void Hello(void *not_used) {
  printf("hello from %d of %d (%d of %d) on cpu %d\n",
         loom_thread_id(), loom_warp_size(), loom_global_id(),
         loom_global_size(), loom_current_cpu());
  sleep(1);
  printf("done\n");
}

int main(int argc, char *argv[]) {
  int extra = argc >= 2 ? atoi(argv[1]) : 0;
  int num_threads = 8;
  loom_create(num_threads, 0);
  loom_enqueue_parallel(extra + num_threads / 2, Hello, NULL, 0);
  loom_enqueue_parallel(extra + num_threads / 2, Hello, NULL, 0);
  loom_wait();
  loom_destroy(0);
  return 0;
}
