#include <libgen.h>
#include <shmem.h>
#include <stdio.h>
#include <vprof.h>

#define MODULE_ID 0  // Application takes module 0 by convention

#define prof_stop(sample, usr_opcode, data) \
  vprof_stop(sample, MODULE_ID, usr_opcode, data)

enum { driver_shmem = MODULE_ID };

typedef enum { prof_work } prof_e;

static int get_thread_id() { return 0; }

static long source;
static long dest;
// use .+1 instead of max(.,1) for simplicity
static long work_array[SHMEM_REDUCE_MIN_WRKDATA_SIZE + 1];
static long sync_array[SHMEM_REDUCE_SYNC_SIZE];

/**
 * @brief Wrapper for shmem_long_sum_to_all()
 *
 * @param [in] val  Value to accumulate across all processes
 *
 * @return int64_t  Returns the sum of \p val across all processes.
 */
static int64_t accum_long(int64_t val)
{
  for (long i = 0; i < SHMEM_REDUCE_SYNC_SIZE; i++) {
    sync_array[i] = SHMEM_SYNC_VALUE;
  }
  source = val;
  shmem_barrier_all();
  shmem_long_sum_to_all(&dest, &source, 1, 0, 0, shmem_n_pes(), work_array, sync_array);
  int64_t ret = dest;
  shmem_barrier_all();
  return ret;
}

int main(int argc, char *argv[])
{
  // Default detail level (-1) disables profiling
  int detail_level = -1;
  if (argc > 1) {
    detail_level = atoi(argv[1]);
  }

  // Initialize shmem
  shmem_init();

  // Agree on dirname (all PEs need the same directory)
  char dirname[128] = { 0 };
  vprof_mp_timestamp_dirname(dirname, 128, basename(argv[0]), accum_long, shmem_n_pes());

  // Register application module name
  vprof_status status = vprof_register_module(driver_shmem);
  if (0 == shmem_my_pe()) {
    printf("Register module status : %s\n", vprof_strerror(status));
  }

  // Initialize vprof
  vprof_init(argc, (const char **)argv, detail_level, shmem_my_pe(), get_thread_id,
             dirname);

  // Need barrier after vprof_init()
  shmem_barrier_all();

  int64_t data_sum = 0;
  size_t data_size = 1 << 30;

  vprof_t sample = vprof_new(0);
  for (size_t i = 0; i < data_size; ++i) {
    data_sum += i;
  }

  prof_stop(&sample, prof_work, data_size);
  data_sum = accum_long(data_sum);

  if (0 == shmem_my_pe()) {
    printf("data sum : %ld\n", data_sum);
  }

  // Print vprof summary
  vprof_mp_summarize(stdout, shmem_barrier_all, accum_long);

  // Finalize vprof
  vprof_finalize();

  // Finalize shmem
  shmem_finalize();
  return 0;
}
