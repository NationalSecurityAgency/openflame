#include <assert.h>
#include <bitops.h>
#include <libgen.h>
#include <loom.h>
#include <mpp_utilV4.h>
#include <mpp_utilV4_loom.h>
#include <stdatomic.h>
#include <stdio.h>
#include <vprof.h>

#define MODULE_ID 0  // Application takes module 0 by convention
#define MAX(A, B) ((A) > (B) ? (A) : (B))

enum { driver_loom = MODULE_ID };

typedef enum {
  prof_init,
  prof_task1,
  prof_task2,
} prof_e;

typedef enum {
  step1 = 1,
  step2,
  complete,
} step_e;

static int get_thread_id() { return loom_exists() ? loom_global_id() : 0; }

static void mpp_barrier_wrapper(void) { mpp_barrier(1); }

typedef struct info_t {
  size_t id;
  step_e step;
} info_t;

/**
 * @brief Do step 1
 *
 * @param [out] step2_queue     Queue of work for step 2 (holds index into array of info_t
 * structs)
 * @param [in,out] info         Item to do step one work for
 * @param [in] info_index       Index of item in the full list of work
 * @param [in] num_active_step1 Num
 * @param [in] step2_queue_idx
 * @return void* Return NULL
 */
static void *task1(size_t *step2_queue, info_t *info, size_t info_index,
                   atomic_long *step2_queue_idx)
{
  vprof_t sample = vprof_new(0);
  {
    // Do some interesting work that takes some time for step 1
    printf("doing task %d in %s\n", info->step, __func__);
    usleep(12000);
  }

  // Update step and save off index into step 2 queue
  int64_t index = atomic_fetch_add(step2_queue_idx, 1);
  step2_queue[index] = info_index;  // Save off index of info array that was completed by
                                    // this task (step 2 will use this save array)

  // printf("saving %ld to queue position %ld\n", info_index, index);

  // Mark the task as ready for step2
  info->step = step2;
  vprof_stop(&sample, MODULE_ID, prof_task1, info->id);
  return NULL;
}
LOOMIFY_SERIAL(static, task1, size_t *, step2_queue, info_t *, info, size_t, info_index,
               atomic_long *, step2_queue_idx)

static void *task2(info_t *info)
{
  vprof_t sample = vprof_new(0);
  {
    // Do some interesting work that takes some time for step 2
    printf("doing task %d in %s\n", info->step, __func__);
    usleep(4000);
  }

  // Mark the task as complete
  info->step = complete;

  vprof_stop(&sample, MODULE_ID, prof_task2, info->id);
  return NULL;
}
LOOMIFY_SERIAL(static, task2, info_t *, info)

/**
 * @brief Start up task for step 1.
 *
 * @param [out] step2_queue  Queue of work for step 2 (holds index into array of info_t
 * structs)
 * @param [in,out] info      Array of task data structures
 * @param [in] ntasks        Number of tasks in the \p tasks array
 *
 * @return void*  Return NULL
 */
static void *driver1(size_t *step2_queue, info_t *info, size_t ntasks)
{
  static atomic_long step2_queue_idx = 0;
  step2_queue_idx = 0;  // Make this function reentrant

  for (size_t i = 0; i < ntasks; ++i) {
    // Enqueue all the work for step 1
    loom_ravel(LOOM_TASK(task1, step2_queue, &info[i], i, &step2_queue_idx));
  }
  return NULL;
}
LOOMIFY_TANGLED(static, driver1, size_t *, step2_queue, info_t *, info, size_t, ntasks)

/**
 * @brief Do step 2 tasks.
 *
 * @param [in] step2_queue  Queue of work for step 2 (holds index into array of info_t
 * structs)
 * @param [in,out] tasks    Array of task data structures
 * @param [in] ntasks       Number of tasks in the \p tasks array
 *
 * @return void*  Return NULL
 */
static void *driver2(size_t *step2_queue, info_t *tasks, size_t ntasks)
{
  // Loop through list of task ids, working on task 2 in the order that they finished task
  // 1
  for (size_t i = 0; i < ntasks;) {
    size_t next_task_id = step2_queue[i];
    // Check that the next task has a valid id and is ready for step 2
    if ((next_task_id < ntasks) && (tasks[next_task_id].step == step2)) {
      // Launch task 2
      loom_ravel(LOOM_TASK(task2, &tasks[next_task_id]));
      i++;
    }
    else {
      // Sleep for a bit to wait for next task to be ready
      usleep(1000);
    }
  }
  return NULL;
}
LOOMIFY_TANGLED(static, driver2, size_t *, step2_queue, info_t *, tasks, size_t, ntasks)

int main(int argc, char *argv[])
{
  // Default detail level (-1) disables profiling
  int detail_level = -1;
  if (argc > 1) {
    detail_level = atoi(argv[1]);
  }
  loom_create(0, 0);
  printf("created %d threads\n", loom_warp_size());

  // Initialize mpp_util
  mpp_util_init(argc, argv, mpp_init_loom(MPP_THREAD_MULTIPLE, true));

  // Agree on dirname
  char dirname[128] = { 0 };
  vprof_mp_timestamp_dirname(dirname, 128, basename(argv[0]), mpp_accum_long, PROCS);

  // Register application module name
  vprof_status status = vprof_register_module(driver_loom);
  printf("Register module status : %s\n", vprof_strerror(status));

  // Initialize vprof
  vprof_init(argc, (const char **)argv, detail_level, MY_PROC, get_thread_id, NULL);

  // Need barrier after vprof_init()
  mpp_barrier(1);

  // Set up tasks to complete
  vprof_t sample = vprof_new(0);

  size_t ntasks = 1024;
  info_t *tasks = malloc(ntasks * sizeof(*tasks));
  assert(tasks);

  size_t *step2_queue = calloc(ntasks, sizeof(*step2_queue));
  assert(step2_queue);

  for (size_t i = 0; i < ntasks; ++i) {
    tasks[i].id = i;
    tasks[i].step = step1;
    step2_queue[i] = ntasks + 1;
  }
  vprof_stop(&sample, MODULE_ID, prof_init, 0);

  assert(loom_warp_size() > 8);
  int task2_threads = 5;
  int task1_threads = loom_warp_size() - task2_threads;

  loom_enqueue_tangled(task1_threads, LOOM_TASK(driver1, step2_queue, tasks, ntasks));
  loom_enqueue_tangled(task2_threads, LOOM_TASK(driver2, step2_queue, tasks, ntasks));
  loom_wait();
  mpp_barrier(1);

  // Print vprof summary
  vprof_mp_summarize(stdout, mpp_barrier_wrapper, mpp_accum_long);

  free(tasks);
  free(step2_queue);

  // Finalize vprof
  vprof_finalize();

  // Finalize mpp_util
  mpp_util_end();

  // Clean up loom thread pool
  loom_destroy(LOOM_CLEANUP);
  return 0;
}
