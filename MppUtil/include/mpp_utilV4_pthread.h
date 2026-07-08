#ifndef MPP_UTILV4_PTHREAD_H
#define MPP_UTILV4_PTHREAD_H

#include <mpp_utilV4.h>
#include <pthread.h>

static void *mpp_pthread_create_lock (void)
{
  pthread_mutex_t *m;

  m = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
  if (NULL != m)
    pthread_mutex_init(m, NULL);
  return m;
}

static int mpp_pthread_destroy_lock (void *m)
{
  if (NULL == m)
    return -1;
  free(m);
  return 0;
}

static int mpp_pthread_lock (void *m)
{
  return pthread_mutex_lock((pthread_mutex_t *)m);
}

static int mpp_pthread_unlock (void *m)
{
  return pthread_mutex_unlock((pthread_mutex_t *)m);
}

// implement 0-up thread id

static pthread_key_t  mpp_tid_key;  // thread id key
static pthread_once_t once_tid_key = PTHREAD_ONCE_INIT;

static void destroy_mpp_tid (void *ptr)
{
  if (NULL != ptr)
    free(ptr);
}

static void mpp_make_key (void)
{
  pthread_key_create(&mpp_tid_key, destroy_mpp_tid);
}

static long mpp_pthread_tid (void)
{
  long *ptr;
  static pthread_mutex_t m=PTHREAD_MUTEX_INITIALIZER;
  static long next_id=0;

  // first guy needs to create a key
  pthread_once(&once_tid_key, mpp_make_key);

  ptr = (long *)pthread_getspecific(mpp_tid_key);
  if (NULL == ptr) {
    ptr = (long *)malloc(sizeof(long));  // Note: never freed, so this is a (small) leak
    if (NULL == ptr) {
      printf("id> fatal error\n");
      exit(1);
    }
    pthread_mutex_lock(&m);
    *ptr = next_id++;
    pthread_mutex_unlock(&m);

    pthread_setspecific(mpp_tid_key, ptr);
  }
  return *ptr;
}

static MPP4_NOWARN
mpp_threading_t *mpp_init_pthread (int level)
{
  static mpp_threading_t t;

  // scalars
  t.safe                     = true;  // thread-safe
  t.level                    = level;
  // pointers to functions:
  t.create_lock              = mpp_pthread_create_lock;
  t.destroy_lock             = mpp_pthread_destroy_lock;
  t.lock                     = mpp_pthread_lock;
  t.unlock                   = mpp_pthread_unlock;
  t.tid                      = mpp_pthread_tid;
  // optional worker control functions / arguments
  t.worker_ctl               = NULL;
  t.worker_init              = 0;
  t.worker_accum             = 0;
  t.worker_accum_all_modules = 0;
  t.worker_fin               = 0;

  // Note: for raw pthreads, setup of timers and comms registration must be addressed by user

  return &t;
}

#endif  // def: MPP_UTILV4_PTHREAD_H

