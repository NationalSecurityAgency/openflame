#include "broadcast.h"
#include "worker.h"
#include <bitops.h>
#include <libgen.h>
#include <loom.h>
#include <mpp_utilV4.h>
#include <mpp_utilV4_loom.h>
#include <stdatomic.h>
#include <stdio.h>
#include <vprof.h>

#define MODULE_ID 0  // Application takes module 0 by convention

#define prof_stop(sample, usr_opcode, data) \
  vprof_stop(sample, MODULE_ID, usr_opcode, data)

enum { driver_mpputil = MODULE_ID };

typedef enum {
  prof_warmup,
  prof_worker,
} prof_e;

int main(int argc, char *argv[])
{
  // Create a thread pool
  loom_create(0, 0);

  // Initialize mpp_util
  mpp_util_init(argc, argv, mpp_init_loom(MPP_THREAD_MULTIPLE, true));

  // Register application module name
  vprof_status status = vprof_register_module(driver_mpputil);
  mprint(0, 0, "Register module status : %s\n", vprof_strerror(status));

  // Initialize libraries with unique module ID values
  broadcast_vprof_init(MODULE_ID + 1, 1);
  worker_vprof_init(MODULE_ID + 2);

  int root = 0;
  size_t data_size = 1 << 30;

  uint64_t *data = mpp_alloc(data_size);

  if (NULL == data) {
    mprint(0, 0, "mpp_alloc failed\n");
    mpp_exit(1);
  }
  else {
    mprint(0, 0, "allocated %ld data bytes\n", data_size);
  }

  {
    // Use worker library to show example of using multiple libraries that also use vprof
    uint64_t work = 1ul << 26;
    vprof_t sample = vprof_new(0);
    loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(Thread_Work, work));
    loom_wait();
    prof_stop(&sample, prof_worker, work);
  }

  // Warm up the network
  vprof_t sample = vprof_new(0);
  xpmem_warmup((uint8_t *)data, data_size);
  mprint(0, 0, "completed xpmem_warmup()\n");
  prof_stop(&sample, prof_warmup, data_size);

  vprof_flush();
  mpp_barrier(1);

  // Do a broadcast
  bcast(data, data_size, root);

  brand_t br;
  brand_init(&br, MY_PROC);
  test_broadcast(bcast, "bcast", data, data_size, root, 8192, &br);

  // Accumulate times
  mpp_barrier(1);

  // Finalize mpp_util
  mpp_util_end();

  // Clean up loom thread pool
  loom_destroy(LOOM_CLEANUP);
  return 0;
}
