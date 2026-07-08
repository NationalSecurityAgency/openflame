#include <mpp_utilV4.h>
#include <mpp_utilV4_pthread.h>
#include <pthread.h>

void *Lock(void *args)
{
  static long lock = 0;
  for (int i = 0; i < 100; i++) {
    mpp_set_pe_lock(&lock);
    mpp_clear_pe_lock(&lock);
  }
  return NULL;
}

void *Increment(void *args)
{
  static long value = 0;
  for (int i = 0; i < 100; i++) {
    mpp_long_add(&value, 1, 0);
  }
  return NULL;
}

/**
 * This is a probabilistic test for deadlock/crash interaction between
 * SHMEM locks and atomics called in different threads.
 *
 * Specifically, in OpenSHMEM 1.3 locks and
 * atomics are not thread safe. Cray implementation was
 * thread safe however.
 */
void mpp_threadsafe_lock() {
  for (int i=0; i < 10; ++i) {
    pthread_t threads[2];
    pthread_create(&threads[0], NULL, Lock, NULL);
    pthread_create(&threads[1], NULL, Increment, NULL);
    pthread_join(threads[0], NULL);
    pthread_join(threads[1], NULL);
  }
}

int main(int argc, char *argv[])
{
  mpp_util_init(argc, argv, mpp_init_pthread(MPP_THREAD_MULTIPLE));

  mpp_threadsafe_lock();

  int ret = mpp_util_fin();

  return ret;
}
