#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// wall-clock time

#define EPOCH_INVALID  DBL_MAX  // invalid value

// **************************************************************************
// Note: for performance and return-type reasons (double vs. int64_t)
//       we have a separate similar copy of this in profile.c.  Changes made
//       here should probably propogate there as well.
// **************************************************************************

double wall (void)
{
  // we ignore data races here as we're happy
  // that one or more guys set our 'epoch'
  static double epoch = EPOCH_INVALID;

  struct timespec ts;
  //memset(&ts, 0, sizeof(ts));  // omit because we can't recover if gettime fails
  
  clock_gettime(CLOCK_MONOTONIC, &ts);
  double ret = ts.tv_sec + ts.tv_nsec*1.0e-9;
  
  double e = epoch;  // a private copy
  if (EPOCH_INVALID == e) {
    epoch = e = ret;  // by default, set current time to our epoch
    //printf("epoch %f\n", epoch);
    
    if (0) {
      // optionally, let's try to use getimeofday to set our epoch
      // (for now I prefer to _not_ us gettimeofday as our base)
      epoch = e = ret - gtod();
    }
  }

  ret = MAX(ret - e, 1.0e-9);  // make sure it's positive...
  return ret;
}

// currently just for internal use in warm-up, and possibly init of wall()
double gtod (void)
{
  struct timeval tp;
  memset(&tp, 0, sizeof(tp));
      
  gettimeofday(&tp, NULL);
  double t = tp.tv_sec + tp.tv_usec*1.0e-6;
  //printf("gtod is %.3f\n", t);
  return t;
}

// cpu time for this process (used to include system as well...)

double cpus (void)
{
  double ret;

  struct timespec ts;
  memset(&ts, 0, sizeof(ts));  // omit because we can't recover if gettime fails
  
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
  ret = ts.tv_sec + ts.tv_nsec*1.0e-9;
  
  return ret;
}

#if defined(__x86_64__)
#include <x86intrin.h>
#define CPU_PAUSE() _mm_pause()
#elif defined(__aarch64__) || defined(__arm__)
#define CPU_PAUSE() __asm__ __volatile__("yield" ::: "memory")
#else
#define CPU_PAUSE() ((void)0)
#endif

int mpp_nanosleep2 (long nsec, const mpp_ns_opts_t opts)
{
  if (nsec <= 0) {
    return 0;
  }

  // Spin for short sleeps
  if (nsec <= opts.spin_thresh_nsec) {
    btimer_t bt = btimer_init();
    double done = nsec * 1.0e-9;

    while (btimer_elapsed(&bt) < done) {
      if (!opts.no_pause) {
        CPU_PAUSE();
      }
    }
    return 0;
  }
    
  // For longer durations, actually sleep
  // Note: measurements in 2026 suggest ~60 usecs is the shortest possible sleep amount,
  //       which is why we have the option to spin for shorter durations
  struct timespec req;
  const long billion = 1000000000;
  req.tv_sec  = nsec / billion;
  req.tv_nsec = nsec - billion * req.tv_sec;

  int count = 0;
  while (1) {
    struct timespec rem = {0};
    if (0 == nanosleep(&req, &rem)) {
      return 0;  // success
    }
    if (errno != EINTR || ++count >= opts.max_eintr_retries) {
      return -1;  // give up
    }
    // EINTR && retry allowed && retries left:
    req = rem;  // update with remaining time
  }
}

double scale_time (double secs, const char **scale)
{
  int i;
  static const char *units[8] = {" seconds", " minutes", " hours", " days",  " years", " millennia"};
  static const double divs[8] = {  60.,        60.,        24.,      365.24,   1000.,    0.       };

  if (scale == NULL)
    return secs;

  i = 0;
  while (divs[i] > 0) {
    if (secs <= 99.9)
      break;  // within desired range
    
    secs /= divs[i++];
  }
  *scale = units[i];
  return secs;
}

double scale_time_short  (double secs, const char **scale)
{
  int i;
  static const char *units[8] = {" secs", " mins", " hrs", " days", " yrs",  " Kyrs"};
  static const double divs[8] = {  60.,     60.,     24.,    365.24,  1000.,   0.   };

  if (scale == NULL)
    return secs;

  i = 0;
  while (divs[i] > 0) {
    if (secs <= 99.9)
      break;  // within desired range
    
    secs /= divs[i++];
  }
  *scale = units[i];
  return secs;
}

// return a per-PE seed

uint64_t mpp_get_seed (void)
{
#if BITOPS_HAVE_RAND
  uint64_t seed;

  if (0 == rand_get_system(&seed, 1, rand_default))
    return seed;  // success

  if (mpp_util_exists()) {
    mprint(MY_PROC, 0, "ERROR: failed to get a random seed - exiting\n");
    mpp_exit(1);
  }
  fprintf(stdout, "ERROR: failed to get a random seed - aborting\n");
  fprintf(stderr, "ERROR: failed to get a random seed - aborting\n");
  abort();
  
#else  // old code (can eventually be removed):  
  enum  { e_pid, e_time, e_urand, e_count };
  uint64_t items[e_count] = {0};

  // 1. pid
  items[e_pid] = getpid();

  // 2. realtime
  {
    struct timespec ts;
  
    clock_gettime(CLOCK_REALTIME, &ts);
    items[e_time]  = ts.tv_sec;
    items[e_time] *= 1.0e9;
    items[e_time] += ts.tv_nsec;
  }
  
  // 3. use /dev/urandom if possible (warn otherwise)
  {
    static const char path[] = "/dev/urandom";  // Note: we avoid /dev/random as it can block

    int fd = open(path, O_RDONLY);
    if (fd < 0)
      printf("WARNING: open of %s failed - %s\n", path, strerror(errno));

    if (fd >= 0) {
      //printf("reading %zd bytes\n", sizeof(uint64_t));
      ssize_t ret = read(fd, &items[e_urand], sizeof(uint64_t));
      if (ret < 0)
        printf("WARNING: read of %s failed - %s\n", path, strerror(errno));
      close(fd);  
    }
  }

  uint64_t seed = mpp_hash_bytes(items, sizeof(items));
  
  if (0) {
    for (int i = 0; i < e_count; i++)
      printf("%d %016"PRIx64"\n", i, items[i]);
    printf("count %d  size %zd  hashed result %016lx\n", e_count, sizeof(items), seed);
  }

  return seed;
#endif  
}
