///
/// Tests the following functions:
///   mpp_wait_eq, mpp_wait_gt, mpp_wait_ge
///   mpp_test_eq, mpp_test_gt, mpp_test_ge
///

#include <unistd.h>

#include <mpp_utilV4.h>

#define ALARM_SECS        6
#define TEST_PRINT_LEVEL  1
#define TEST_EXIT_FAILURE 1

static int
do_wait (void)
{
  static long waitvar;
  waitvar = 0;
  mpp_barrier(0);

  for (int pe = 0; pe < PROCS; ++pe)
  {
    mpp_long_fadd(&waitvar, 1, pe);
  }

  alarm(ALARM_SECS);

  mprint(MY_PROC, TEST_PRINT_LEVEL, "1: long_wait_eq\n");
  mpp_long_wait_eq(&waitvar, PROCS);

  mprint(MY_PROC, TEST_PRINT_LEVEL, "1: long_wait_ge\n");
  mpp_long_wait_ge(&waitvar, PROCS);

  if (mpp_long_test_gt(&waitvar, PROCS))
  {
    mprint(MY_PROC, 0, "1: Error: test_gt failed\n");
    return 1;
  }

  mpp_barrier(0);
  mpp_long_fadd(&waitvar, 1, (MY_PROC + 1) % PROCS);

  mprint(MY_PROC, TEST_PRINT_LEVEL, "2: long_wait_gt\n");
  mpp_long_wait_gt(&waitvar, PROCS);

  mprint(MY_PROC, TEST_PRINT_LEVEL, "2: long_wait_ge\n");
  mpp_long_wait_ge(&waitvar, PROCS);

  mprint(MY_PROC, TEST_PRINT_LEVEL, "2: long_wait_eq\n");
  mpp_long_wait_eq(&waitvar, PROCS + 1);

  alarm(0);
  mprint_all(0, "OK\n");
  return 0;
}

static int
do_test (void)
{
  static long waitvar;

  waitvar = 0;
  mpp_barrier(0);

  mprint(MY_PROC, TEST_PRINT_LEVEL, "1: test_eq\n");
  int done = 0;
  for (int pe = 0; pe < PROCS; ++pe)
  {
    mpp_long_fadd(&waitvar, 1, pe);

    if (!done && mpp_long_test_eq(&waitvar, PROCS))
    {
      done = 1;
    }
  }

  alarm(ALARM_SECS);

  while (!done)
  {
    if (mpp_long_test_eq(&waitvar, PROCS))
      done = 1;
  }

  if (!mpp_long_test_ge(&waitvar, PROCS))
  {
    mprint(MY_PROC, 0, "1: Error: test_ge failed\n");
    return 1;
  }

  if (mpp_long_test_gt(&waitvar, PROCS))
  {
    mprint(MY_PROC, 0, "1: Error: test_gt failed\n");
    return 1;
  }

  mpp_barrier(0);
  mpp_long_fadd(&waitvar, 1, (MY_PROC + 1) % PROCS);

  while (!mpp_long_test_gt(&waitvar, PROCS)) { }

  if (!mpp_long_test_ge(&waitvar, PROCS))
  {
    mprint(MY_PROC, 0, "2: Error: test_ge failed\n");
    return 1;
  }

  if (!mpp_long_test_eq(&waitvar, PROCS + 1))
  {
    mprint(MY_PROC, 0, "2: Error: test_eq failed\n");
    return 1;
  }

  alarm(0);
  mprint_all(0, "OK\n");
  return 0;
}

int
main (int argc, char *argv[])
{
  argc = mpp_util_init(argc, argv, mpp_init_null(0));

  if (0 != do_wait()) // mpp_long_wait_{eq,gt,ge}
  {
    mprint(MY_PROC, 0, "Error in do_wait\n");
    mpp_exit(TEST_EXIT_FAILURE);
  }

  if (0 != do_test()) // mpp_long_test_{eq,gt,ge}
  {
    mprint(MY_PROC, 0, "Error in do_test\n");
    mpp_exit(TEST_EXIT_FAILURE);
  }

  mpp_util_end();  // this exits
}
