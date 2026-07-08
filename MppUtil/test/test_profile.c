#include <loom.h>
#include <mpp_utilV4.h>
#include <mpp_utilV4_loom.h>
#include <mpp_utilV4_profile.h>

enum { prof_PE0_sample = 0xb0, prof_PE1_sample = 0xb1, prof_PE2_sample = 0xb2 };

int main(int argc, char *argv[]) {
  loom_create(0, 0);

  // Initialize mpp_util
  mpp_util_init(argc, argv, mpp_init_loom(MPP_THREAD_MULTIPLE, true));

  size_t data_size = 1 << 30;
  uint64_t *data = mpp_alloc(data_size);

  if (NULL == data) {
    mprint(0, 0, "mpp_alloc failed\n");
    mpp_exit(1);
  } else {
    mprint(0, 0, "allocated %ld data bytes\n", data_size);
  }

  if (0 == MY_PROC) {
    mpp_profile_t sample = mpp_profile_new();
    mpp_profile_stop(&sample, prof_PE1_sample, 0, 1);
    // Module id 1
    vprof_register_module_name(MY_PROC, "PE0_module");
    vprof_t sample2 = vprof_new(0);
    vprof_stop(&sample2, MY_PROC, prof_PE0_sample, 1);
  }
  if (1 == MY_PROC) {
    mpp_profile_t sample = mpp_profile_new();
    mpp_profile_stop(&sample, prof_PE1_sample, 0, 1);
    // Module id 1
    vprof_register_module_name(MY_PROC, "PE1_module");
    vprof_t sample2 = vprof_new(0);
    vprof_stop(&sample2, MY_PROC, prof_PE1_sample, 1);
  }
  if (2 == MY_PROC) {
    mpp_profile_t sample = mpp_profile_new();
    mpp_profile_stop(&sample, prof_PE2_sample, PROCS - 1, 1);
    // Module id 2
    vprof_register_module_name(MY_PROC, "PE2_module");
    vprof_t sample2 = vprof_new(0);
    vprof_stop(&sample2, MY_PROC, prof_PE2_sample, 1);
  }

  mpp_profile_flush();

  // Finalize mpp_util
  mpp_util_end();

  // Clean up loom thread pool
  loom_destroy(LOOM_CLEANUP);
  return 0;
}
