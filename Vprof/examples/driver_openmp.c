#include <omp.h>
#include <vprof.h>

#define MODULE_ID 0  // Application takes module 0 by convention

// Declare an enum with the names of each operation to profile
enum { prof_outer, prof_work };

int main(int argc, char *argv[])
{
  // Default detail level (-1) disables profiling
  int detail_level = -1;
  if (argc > 1) {
    detail_level = atoi(argv[1]);
  }
  if (argc > 2) {
    omp_set_num_threads(atoi(argv[2]));
  }

#pragma omp parallel
  {
    printf("Running on thread %d of %d\n", omp_get_thread_num(), omp_get_num_threads());
  }

  vprof_status status =
      vprof_init(argc, (const char **)argv, detail_level, 0, omp_get_thread_num, NULL);

  printf("vprof_init() status: %s\n", vprof_strerror(status));

  vprof_t sample = vprof_new(0);

  // Do some work
  uint64_t total_work = 1ul << 28;
  uint64_t work_chunk = 1ul << 10;
  uint64_t sum = 0;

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
  printf("sum: %ld\n", sum);

  // Stop the sample started before the outer loop
  vprof_stop(&sample, MODULE_ID, prof_outer, total_work);

  vprof_summarize(stdout);

  vprof_finalize();
}
