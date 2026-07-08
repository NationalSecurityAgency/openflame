#include <errno.h>
#include <inttypes.h>
#include <libgen.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <bitops.h>
#include <mpp_utilV4.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

int do_test (uint64_t seed, ulong niters, bool with_eureka, bool with_exit)
{
  int ret;
  brand_t br;
  uint64_t job, answer=_maskr(64);
  static mpp_job_t mpp_job;

  brand_init(&br, seed);

  if (with_eureka) {
    answer  = brand(&br) % niters;
    answer &= _maskr(32);
    mprint(0, 0, "seed %016lx  niters %10ld  exit %d  answer %016lx\n",
            seed, niters, with_exit, answer);
  }
  else {
    mprint(0, 0, "seed %016lx  niters %10ld  exit %d\n", seed, niters, with_exit);
  }

  if (mpp_job_init(&mpp_job, 0, 1, niters, MPP_JOB_DEFAULT(), MPP_JOB_CP_DISABLE())) {
    mprint(0, 0, "mpp_job_init failed\n");
    return -1;
  }

  // a simple test of initializing job history info:
  mpp_job_history_set(&mpp_job, 32, 1.);

  ret = 0;
  while ((job = mpp_job_next(&mpp_job, false)) != MPP_JOB_NONE) {
    ret += job;
    if (answer == job) {
      mprint(MY_PROC, 0, "found answer %016lx\n", answer);
      if (with_eureka)
        mpp_job_post_eureka(&mpp_job, with_exit);
    }
  }
  mprint(0, 0, "ret %d\n", ret);

  return ret;
}

int do_crash_test (uint64_t shared_seed)
{
  int bad_pe = -1;
  brand_t br;
  int ret=0;

  brand_init(&br, shared_seed);
  bad_pe = brand(&br) % PROCS;

  if (MY_PROC == bad_pe) {
    long i;
    char *p;

    // access memory randomly!!!
    for (i = 0; i < (1L<<60); i++) {
      p = (char *)brand(&br);
      mprint(MY_PROC, 1, "p is %p\n", p);
      ret += *p;
    }
  }
  alarm(60);
  mpp_barrier(1);
  alarm(0);

  return ret;
}

int do_hang_test (uint64_t shared_seed, int exit_val)
{
  int     exit_pe = -1;
  brand_t br;
  int     ret = 0;

  brand_init(&br, shared_seed);
  exit_pe = brand(&br) % PROCS;

  mprint_np(0, 0, "PE %d will exit with value %d  rest will sleep then call mpp_exit\n",
             exit_pe, exit_val);
  if (MY_PROC == exit_pe) {
    exit(exit_val);
  }
  sleep(30);
  mpp_exit(0);

  return ret;
}

int do_mpp_exit_test (uint64_t shared_seed, int exit_val)
{
  int     exit_pe = -1;
  brand_t br;
  int     ret = 0;

  brand_init(&br, shared_seed);
  exit_pe = brand(&br) % PROCS;

  mprint_np(0, 0, "PE %d will mpp_exit with value %d  rest will sleep for 30 seconds\n",
             exit_pe, exit_val);
  sleep(1);
  if (MY_PROC == exit_pe) {
    mpp_exit(exit_val);
    mprint(MY_PROC, 0, "ERROR: I didn't exit!!!\n");
  }
  else {
    sleep(30);
  }
  mprint(MY_PROC, 0, "ERROR: no one should get here!!!\n");

  return ret;
}

void do_abort_test (uint64_t shared_seed)
{
  int abort_pe = -1;
  brand_t br;

  brand_init(&br, shared_seed);
  abort_pe = brand(&br) % PROCS;

  if (MY_PROC == abort_pe) {
    sleep(1);
    abort();
  }
  else {
    mpp_barrier(1);
  }
}

void do_assert_test (uint64_t shared_seed)
{
  int assert_pe = -1;
  brand_t br;

  brand_init(&br, shared_seed);
  assert_pe = brand(&br) % PROCS;

  if (MY_PROC == assert_pe) {
    sleep(1);
    mpp_assert(0 == 1);
  }
  else {
    mpp_barrier(1);
  }
}

void do_assert_msg_test (uint64_t shared_seed)
{
  int assert_pe = -1;
  brand_t br;

  brand_init(&br, shared_seed);
  assert_pe = brand(&br) % PROCS;

  if (MY_PROC == assert_pe) {
    sleep(1);
    mpp_assert_msg(MY_PROC == PROCS, "MY_PROC (%ld) != PROCS (%ld)", MY_PROC,
                   PROCS);
  }
  else {
    mpp_barrier(1);
  }
}

int main (int argc, char *argv[])
{
  int mode      = -1;
  int main_exit =  0;
  uint64_t seed;

  argc = mpp_util_init(argc, argv, NULL);

  if (argc < 2 || argc > 3) {
  USAGE:
    mprint_np(0, 0,
              "Usage:\t%s mode [main_exit_int(default=99)]\n"
              "\t\n"
              "\tmodes: 0->normal exit\n"
              "\t 1->eureka\n"
              "\t 2->eureka+exit\n"
              "\t 3->segfault+barrier\n"
              "\t 4->exit(0)+sleep\n"
              "\t 5->exit(1)+sleep\n"
              "\t 6->sleep(1), then one mpp_exit(0) (others sleep)\n"
              "\t 7->sleep(1), then one mpp_exit(1) (others sleep)\n"
              "\t 8->one does sleep(1) and abort, rest in barrier\n"
              "\t 9->one does sleep(1) and assert(failure), rest in barrier\n"
              "\t10->one does sleep(1) and assert_msg(failure), rest in barrier\n"
              "\t\n"
              , basename(argv[0]));
    // print MPP options and exit<-true
    mpp_usage(true);
  }

  mode = atoi(argv[1]);
  if (argc >= 3) {
    main_exit = atoi(argv[2]);
  }
  seed = mpp_get_seed();        // per-PE seeds
  seed = mpp_accum_long(seed);  // now all have same seed
  mprint(0, 0, "mode %d  main_exit_int %3d  seed is %016lx\n", mode, main_exit, seed);
  
  switch(mode) {
    case 0: do_test(seed, 1L<<30, false, false);   break;  // no eureka, no exit
    case 1: do_test(seed, 1L<<30, true,  false);   break;  // eureka,    no exit
    case 2: do_test(seed, 1L<<62, true,  true );   break;  // eureka,    exit
    case 3: do_crash_test(seed);                   break;
    case 4: do_hang_test(seed, 0);                 break;
    case 5: do_hang_test(seed, 1);                 break;
    case 6: do_mpp_exit_test(seed, 0);             break;
    case 7: do_mpp_exit_test(seed, 1);             break;
    case 8: do_abort_test(seed);                   break;
    case 9: do_assert_test(seed);                  break;
    case 10: do_assert_msg_test(seed);             break;
      
    default:
      mprint(0, 0, "ERROR: invalid mode(%d)\n", mode);
      goto USAGE;
      break;
  }

  mprint(0, 0, "AFTER do_test\n");

  int ret = mpp_util_fin();

  if (ret == 99)
    return ret;
  else
    return main_exit;
}
