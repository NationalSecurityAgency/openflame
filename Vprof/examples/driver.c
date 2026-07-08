#include "worker.h"
#include <bitops.h>
#include <loom.h>
#include <stdatomic.h>
#include <stdio.h>
#include <vprof.h>

#define MODULE_ID 0  // Application takes module 0 by convention

#define prof_stop(sample, usr_opcode, data) \
  vprof_stop(sample, MODULE_ID, usr_opcode, data)
#define prof_mp_stop(sample, usr_opcode, other_pe, data) \
  vprof_mp_stop(sample, MODULE_ID, usr_opcode, other_pe, data)

enum { driver = MODULE_ID };
enum { prof_test, prof_unused_name, prof_other_name, prof_extra_thread_opcode };

static int get_thread_id() { return loom_exists() ? loom_global_id() : 0; }

int main(int argc, char *argv[])
{
  loom_create(0, 0);
  int thread_count = loom_warp_size();

  // Set worker library module ID
  worker_vprof_init(MODULE_ID + 1);

  // Default detail level (0) enables profiling
  int detail_level = 0;
  if (argc > 1) {
    detail_level = atoi(argv[1]);
  }

  char *val = NULL;
  int64_t MY_PROC = 0;
  if ((val = getenv("SLURM_PROCID")) != NULL) {
    int slurm_proc = atoi(val);
    MY_PROC = slurm_proc;
  }
  if ((val = getenv("MY_PROC")) != NULL) {
    int proc_val = atoi(val);
    MY_PROC = proc_val;
  }

  // Register names
  vprof_register_module(driver);
  vprof_register_opcode(MODULE_ID, prof_unused_name);

  vprof_status status =
      vprof_init(argc, (const char **)argv, detail_level, MY_PROC, get_thread_id, NULL);
  if (VPROF_SUCCESS != status) {
    printf("ERROR: %s\n", vprof_strerror(status));
  }

  status = vprof_set_buffer_capacity(100000);
  if (VPROF_SUCCESS != status) {
    printf("WARNING: vprof_set_buffer_capacity() failed (%s)\n", vprof_strerror(status));
  }

  // Sleep for second (start time 1 should catch everything)
  usleep(1000000);

  if (0 == MY_PROC) {
    printf("thread : %d of %d\n", loom_global_id(), loom_warp_size());
  }

  vprof_t sample = vprof_new(0);
  loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(Thread_Work, 1ul << 28));
  loom_wait();
  prof_mp_stop(&sample, prof_test, 2, 10);

  // Clean up loom thread pool
  loom_destroy(LOOM_CLEANUP);
  vprof_flush();

  // Sleep another second (VPROF_TIMES=1,1 should not get anything after this)
  usleep(1000000);

  // Set the thread id manually
  vprof_t sample2;
  vprof_start_for_thread(&sample2, 0, thread_count);
  prof_stop(&sample2, prof_extra_thread_opcode, 1);

  // Write summary data to stdout
  vprof_summarize(stdout);

  // Finalize after loom has been destroyed to test get_thread_id() safety
  vprof_finalize();

  return 0;
}
