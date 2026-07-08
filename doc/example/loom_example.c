#include <loom.h>
#include <stdio.h>
#include <stdlib.h>

void parallel_task(void *arg) {
  long *nums = (long *)arg;
  int step = (512 / loom_warp_size());
  long *sum = malloc(sizeof(long));
  *sum = 0;
  for (int idx = step * loom_thread_id(); idx < step * (loom_thread_id() + 1);
       idx++)
    (*sum) += nums[idx];
  loom_post_result(sum, 0);
}

void *task(void *arg) {
  long *nums = (long *)arg;
  long *sum = malloc(sizeof(long));
  (*sum) = 0;
  for (int i = 0; i < 512 / 16; i++)
    (*sum) += nums[i];
  return sum;
}

int main(int argc, char *argv[]) {

  static long numbers[512];
  numbers[0] = 0;
  for (int i = 0; i < 512; ++i) {
    numbers[i] = i;
  }

  if (loom_create(16, 0)) {
    fprintf(stderr, "Failed to create loom");
    return -1;
  }
  for (int i = 0; i < 512; i += (512 / 16)) {
    loom_enqueue_serial(1, task, &numbers[i], 0);
  }
  loom_wait();

  long sum = 0;
  long *result;
  for (int i = 0; i < 16; i++) {
    result = loom_get_result();
    printf("%d, %lx\n", i, *result);
    sum += *result;
    free(result);
  }

  long sum2 = 0;
  for (int i = 0; i < 512; i++) {
    sum2 += numbers[i];
  }

  loom_enqueue_parallel(16, parallel_task, numbers, 0);
  loom_wait();

  long sum3 = 0;
  for (int i = 0; i < 16; i++) {
    result = loom_get_result();
    printf("%d, %lx\n", i, *result);
    sum3 += *result;
    free(result);
  }

  printf("%ld, %ld, %ld\n", sum, sum2, sum3);
  return 0;
}
