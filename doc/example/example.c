#include <mpp_utilV4.h>
#define ACTIMER_MODULE_NAME example
#define ACTIMER_MAIN
#include <actimer.h>

enum {
  sum,
};

static mpp_job_t job;

int main(int argc, char *argv[]) {

  static long random_numbers[512];

  mpp_util_init(argc, argv, NULL);

#ifdef MPP_PROFILE
  static mpp_profile_t sample;
  mpp_profile_start(&sample);
#else
  actimer_initialize(1, NULL);
  actimer_start(sum, 0);
#endif
  random_numbers[0] = 42 + MY_PROC;

  for (int i = 0; i < 511; ++i) {
    random_numbers[i + 1] = random_numbers[i] * 0x12345678 + 0x9abcdef;
  }

  mpp_accumv_long(random_numbers, random_numbers, 0);
  for (int i = 1; i < 512; ++i) {
    random_numbers[0] += random_numbers[i];
  }

  mprint(0, 0, "Sum is %ld", random_numbers[0]);

#ifdef MPP_PROFILE
  mpp_profile_stop(&sample, sum, -1, 0);
#else
  actimer_stop(sum, 0, 512);
#endif

  mpp_util_end();
}
