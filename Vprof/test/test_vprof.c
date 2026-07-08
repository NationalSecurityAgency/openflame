#include <omp.h>
#include <vprof.h>

#define VPROF_CHECK_EQ(a, b)                                                          \
  do {                                                                                \
    if ((a) != (b)) {                                                                 \
      printf("ERROR: %s:%d\n  Expected %ld = %ld\n", __FILE__, __LINE__, (uint64_t)a, \
             (uint64_t)b);                                                            \
    }                                                                                 \
  } while (0);

#define VPROF_CHECK(expected_status, status_ret_statement, msg)              \
  do {                                                                       \
    vprof_status ret = status_ret_statement;                                 \
    if (expected_status != ret) {                                            \
      printf("ERROR: %s:%d\n  %s (%d : %s)\n", __FILE__, __LINE__, msg, ret, \
             vprof_strerror(ret));                                           \
    }                                                                        \
  } while (0);

#define MODULE_ID 0  // Application takes module 0 by convention

// Declare an enum with the names of each operation to profile
enum { prof_outer, prof_work, prof_extra_thread_opcode };

int main(int argc, char *argv[])
{
#pragma omp parallel
  {
    if (0 == omp_get_thread_num()) {
      printf("Running on thread %d of %d\n", omp_get_thread_num(), omp_get_num_threads());
    }
  }

  uint64_t total_work = 1ul << 28;
  uint64_t work_chunk = 1ul << 10;
  uint64_t sum = 0;

  vprof_register_module_name(MODULE_ID, "test_vprof_module_name");

  size_t capacity = 10000;
  VPROF_CHECK(VPROF_UNINITIALIZED, vprof_set_buffer_capacity(capacity),
              "vprof should not set capacity before vprof_init()");  // No effect

  printf("First init\n");
  VPROF_CHECK(VPROF_SUCCESS,
              vprof_init(argc, (const char **)argv, 0, 0, omp_get_thread_num, NULL),
              "vprof_init() failed");

  // NOTE: vprof is considered initialized after calling vprof_init() only when detail
  // level is >= 0
  if (vprof_is_initialized()) {
    VPROF_CHECK(VPROF_SUCCESS, vprof_set_buffer_capacity(capacity),
                "Failed to set buffer capacity");
    VPROF_CHECK_EQ(capacity, vprof_get_buffer_capacity());
  }

  vprof_t sample = vprof_new(0);

  // Do the some work with OpenMP threads
#pragma omp parallel for reduction(+ : sum)
  for (uint64_t i = 0; i < total_work; i += work_chunk) {
    // Using a higher detail level because higher volume of data
    vprof_t sample2 = vprof_new(1);
    uint64_t my_sum = 0;
    for (uint64_t j = 0; j < work_chunk; j++) {
      my_sum += i + j;
    }
    sum += my_sum;
    vprof_stop(&sample2, MODULE_ID, prof_work, work_chunk);
  }

  VPROF_CHECK_EQ(sum, total_work * (total_work - 1) / 2);

  // Stop the sample started before the outer loop
  vprof_stop(&sample, MODULE_ID, prof_outer, total_work);

  if (vprof_is_summary_enabled()) {
    vprof_summarize(stdout);
    uint64_t *_cnts = vprof_get_summary_counts();
    uint64_t(*cnts)[VPROF_NUM_OPCODES] = (uint64_t(*)[VPROF_NUM_OPCODES])(_cnts);
    uint64_t outer_count = cnts[MODULE_ID][prof_outer];
    uint64_t work_count = cnts[MODULE_ID][prof_work];

    uint64_t *_data = vprof_get_summary_data();
    uint64_t(*data)[VPROF_NUM_OPCODES] = (uint64_t(*)[VPROF_NUM_OPCODES])(_data);
    uint64_t outer_data = data[MODULE_ID][prof_outer];
    uint64_t work_data = data[MODULE_ID][prof_work];

    int detail = vprof_get_detail();
    if (0 <= detail) {
      VPROF_CHECK_EQ(1, outer_count);
      VPROF_CHECK_EQ(total_work, outer_data);
    }
    else {
      VPROF_CHECK_EQ(0, outer_count);
      VPROF_CHECK_EQ(0, outer_data);
    }
    if (1 <= detail) {
      VPROF_CHECK_EQ(total_work / work_chunk, work_count);
      VPROF_CHECK_EQ(total_work, work_data);
    }
  }

  // Get values before finalize that will determine what we expect on second init
  char *dirname = vprof_get_dirname();
  bool data_enabled = vprof_is_data_enabled();

  size_t count = vprof_get_sample_saved_count();
  printf("Saved %ld samples\n", count);

  vprof_finalize();

  // Stopping after finalize should be safe but do nothing
  vprof_stop(&sample, MODULE_ID, prof_extra_thread_opcode, 1);

  // Initializing a second time should fail since we use the same directory
  printf("Second init\n");
  VPROF_CHECK(
      ((vprof_get_detail() < 0) || (!data_enabled)) ? VPROF_SUCCESS : VPROF_FILE_ERROR,
      vprof_init(argc, (const char **)argv, 0, 0, omp_get_thread_num, dirname),
      "Unexpected return code from vprof_init()\n");

  free(dirname);

  // Stopping after init save sample
  vprof_stop(&sample, MODULE_ID, prof_extra_thread_opcode, 1);
  if (vprof_is_initialized()) {
    printf("Initialized\n");
  }
  else {
    printf("Not initialized\n");
  }
  vprof_summarize(stdout);

  // Finalize after multiple times to test safety
  vprof_finalize();
  vprof_finalize();
}
