#define _GNU_SOURCE
#define ACTIMER_MODULE_NAME vprof_bench
#include <actimer.h>
#include <loom.h>
#include <sched.h>
#include <vprof.h>

enum {
  bench,
  ac_init,
  ac_first_touch,
  ac_enabled_detail,
  ac_disabled_detail,
  ac_disabled_module,
  ac_new_only,
  ac_start_only,
  ac_parallel_start_stop,
  ac_parallel_summary,
  ac_summary_enabled,
  ac_flush,
  ac_finalize
};

static void Parallel_Start_Stop(int n)
{
  // Flush and disable vprof summary
  if (0 == loom_thread_id()) {
    vprof_flush();
    vprof_disable_summary();
  }
  Loom_Barrier();

  // Starts and stops without summary data
  actimer_start(ac_parallel_start_stop, 0);
  for (int i = 0; i < n; ++i) {
    vprof_t sample = vprof_new(0);
    vprof_stop(&sample, 0, ac_parallel_start_stop, 1);
  }
  actimer_stop(ac_parallel_start_stop, 0, n);

  // Flush and enable vprof summary
  Loom_Barrier();
  if (0 == loom_thread_id()) {
    vprof_flush();
    vprof_enable_summary();
  }
  Loom_Barrier();

  // Start and stop with summary data accumulation
  actimer_start(ac_parallel_summary, 0);
  for (int i = 0; i < n; ++i) {
    vprof_t sample = vprof_new(0);
    vprof_stop(&sample, 0, ac_parallel_summary, 1);
  }
  actimer_stop(ac_parallel_summary, 0, n);

  // Flush and disable again
  Loom_Barrier();
  if (0 == loom_thread_id()) {
    vprof_flush();
    vprof_disable_summary();
  }
  Loom_Barrier();

  // Accumulate thread data for actimer
  actimer_accumulate();
}
LOOMIFY_PARALLEL(static, Parallel_Start_Stop, int, n)

int main(int argc, char *argv[])
{
  loom_create(0, 0);

  // Initialize vprof
  actimer_start(ac_init, 0);
  vprof_init(argc, (const char **)argv, 0, 0, sched_getcpu, NULL);
  actimer_stop(ac_init, 0, 1);

  vprof_t long_sample = vprof_new(0);

  // Set buffer capacity
  size_t buffer_capacity = (1uL << 20) + 1;
  vprof_status ret;
  if (VPROF_SUCCESS != (ret = vprof_set_buffer_capacity(buffer_capacity))) {
    printf("ERROR: %s\n", vprof_strerror(ret));
    return 1;
  }

  int n = buffer_capacity - 1;

  // Time samples being saved
  actimer_start(ac_first_touch, 0);
  for (int i = 0; i < n; i++) {
    vprof_t sample = vprof_new(0);
    vprof_stop(&sample, 0, ac_first_touch, 1);
  }
  actimer_stop(ac_first_touch, 0, n);

  // Time flush
  actimer_start(ac_flush, 0);
  vprof_flush();
  actimer_stop(ac_flush, 0, n);

  // Time samples being saved
  actimer_start(ac_enabled_detail, 0);
  for (int i = 0; i < n; i++) {
    vprof_t sample = vprof_new(0);
    vprof_stop(&sample, 0, ac_enabled_detail, 1);
  }
  actimer_stop(ac_enabled_detail, 0, n);

  // Time flush
  actimer_start(ac_flush, 0);
  vprof_flush();
  actimer_stop(ac_flush, 0, n);

  // Time samples not being saved (disabled by detail)
  actimer_start(ac_disabled_detail, 0);
  for (int i = 0; i < n; i++) {
    vprof_t sample = vprof_new(1);
    vprof_stop(&sample, 0, ac_disabled_detail, 1);
  }
  actimer_stop(ac_disabled_detail, 0, n);

  // Time flush
  actimer_start(ac_flush, 0);
  vprof_flush();
  actimer_stop(ac_flush, 0, n);

  // Time samples not being saved (disabled by detail)
  uint8_t disabled_module = 1;
  vprof_disable_module(disabled_module);
  actimer_start(ac_disabled_module, 0);
  for (int i = 0; i < n; i++) {
    vprof_t sample = vprof_new(0);
    vprof_stop(&sample, disabled_module, ac_disabled_module, 1);
  }
  actimer_stop(ac_disabled_module, 0, n);

  // Time flush
  actimer_start(ac_flush, 0);
  vprof_flush();
  actimer_stop(ac_flush, 0, n);

  // Time samples not being saved (just starts)
  actimer_start(ac_new_only, 0);
  for (int i = 0; i < n; i++) {
    vprof_t sample = vprof_new(0);
    (void)sample;
  }
  actimer_stop(ac_new_only, 0, n);

  // Time samples not being saved (just starts)
  vprof_t sample;
  actimer_start(ac_start_only, 0);
  for (int i = 0; i < n; i++) {
    vprof_start(&sample, 0);
  }
  actimer_stop(ac_start_only, 0, n);

  // Time samples being saved and summarized
  vprof_enable_summary();
  n = buffer_capacity - 1;
  actimer_start(ac_summary_enabled, 0);
  for (int i = 0; i < n; i++) {
    vprof_t sample = vprof_new(0);
    vprof_stop(&sample, 0, ac_summary_enabled, 1);
  }
  actimer_stop(ac_summary_enabled, 0, n);

  // Run parallel tests
  vprof_disable_summary();
  n = (buffer_capacity - 1) / loom_warp_size();
  loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(Parallel_Start_Stop, n));
  loom_wait();

  // Print vprof timings
  vprof_enable_summary();
  vprof_stop(&long_sample, 0, bench, 1);
  vprof_summarize(stdout);

  size_t count = vprof_get_sample_saved_count();
  printf("Saved %ld samples\n", count);

  actimer_start(ac_finalize, 0);
  vprof_finalize();
  actimer_stop(ac_finalize, 0, 1);

  // Print actimer timings
  actimer_summarize(stdout);

  loom_destroy(LOOM_CLEANUP);
  return 0;
}