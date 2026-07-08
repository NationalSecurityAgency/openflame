// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Main part of test harness for actimer.h and libactimer.
// Should compile in three modes: as ACTIMER_MAIN; as ACTIMER_MAIN
// with ACTIMER_PTHREADS=0; and against libactimer.

#include <errno.h>
#include <stdarg.h>
#include <time.h>
#include "tester.h"


/*** Communication Functions ***/

int current_state = 0;

#if USE_PTHREAD

#define USE_PTHREAD 1
#include <pthread.h>
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  cond = PTHREAD_COND_INITIALIZER;

void tell_minion(int phase)
{
  pthread_mutex_lock(&lock);
  current_state = 2 * phase;
  pthread_cond_signal(&cond);
  pthread_mutex_unlock(&lock);
}

void wait_for_driver(int phase)
{
  pthread_mutex_lock(&lock);
  while (current_state != 2 * phase)
    pthread_cond_wait(&cond, &lock);
  pthread_mutex_unlock(&lock);
}

void tell_driver(int phase)
{
  pthread_mutex_lock(&lock);
  current_state = 2 * phase + 1;
  pthread_cond_signal(&cond);
  pthread_mutex_unlock(&lock);
}

void wait_for_minion(int phase)
{
  pthread_mutex_lock(&lock);
  while (current_state != 2 * phase + 1)
    pthread_cond_wait(&cond, &lock);
  pthread_mutex_unlock(&lock);
}

#else

void tell_minion(int phase) {
  current_state = 2 * phase;
  execute(phase);
}

void wait_for_driver(int phase) { }

void wait_for_minion(int phase)
{
  current_state = 2 * phase + 1;
}

void tell_driver(int phase) { }

#endif


/*** Shared Module and Wrapper Functions ***/

#define ACTIMER_MODULE_NAME shared
#define ACTIMER_MODULE_DETAIL 1
#define ACTIMER_SHARED
#include "actimer.h"

int64_t tester_clock(void) { return actimer_rtc(); }

static int bitbucket(void* target, const char* format, ...) { return 0; }

static void test_shared_init(void)
{
  const char* name;
  check(actimer_inquire(0) == ACTIMER_STOPPED, "should see the shared timer");
  check(actimer_get_work(0) == 4, "get_work(0) should be 4 [shared]");
  check(actimer_get_time(0) > 0, "get_time(0) should be positive [shared]");
  actimer_get_name(0, &name);
  check(strcmp(name, "X") == 0, "get_name(0) should be \"X\" [shared]");
  check(actimer_set_module_detail(-1) == 3, "shared module detail should be 3");
}

static void make_shared_data(void)
{
  actimer_start(3, 0); laze();
  actimer_switch(0, 0, 1); laze();
  actimer_switch(3, 0, 0);
  actimer_stop(3, 0, 2);
}

static void accum_shared(void)
{
  actimer_accumulate();
}

static void test_shared_accum(void)
{
  check(actimer_get_data_total(0, NULL, NULL) == 0x9, "accumulated mask is wrong");
  check(actimer_get_work_total(0) == 5, "get_work_total(0) should be 5");
  check(actimer_get_work_total(3) == 2, "get_work_total(3) should be 2");
}

static void test_shared_data(bool nonzero)
{
  int64_t time[5], work[5];
  int n;

#if USE_PTHREAD
  for (n = 0; n < 5; n++)
    time[n] = work[n] = -1;
  check(actimer_get_data(0, time, work) == 0x9, "shared timers 0,3 have been used locally");
  for (n = 0; n < 5; n++) {
    if (n == 0 || n == 3)
      check(time[n] == 0 && work[n] == 0, "local shared data didn't get cleared");
    else
      check(time[n] == -1 && work[n] == -1, "get_data overwrote something it shouldn't");
  }
#endif

  for (n = 0; n < 5; n++)
    time[n] = work[n] = -1;
  check(actimer_get_data_total(0, time, work) == 0xB, "shared timers 0,1,3 have been summed");
  check(time[4] == -1 && work[4] == -1, "get_data_total overwrote something it shouldn't");
  for (n = 0; n < 4; n++)
    check((time[n] > 0) == (nonzero && n != 2), "shared total times are wrong");
  check(work[0] == 9*nonzero && work[1] == 4*nonzero && work[2] == -1 && work[3] == 2*nonzero,
        "shared total work values are wrong");
}


/*** Local Module ***/

#undef ACTIMER_MAIN
#undef ACTIMER_MODULE_NAME
#undef ACTIMER_MODULE_DETAIL
#undef ACTIMER_SHARED
#define ACTIMER_MODULE_DETAIL 0
#define ACTIMER_MODULE_NAME driver
#include "actimer.h"

static void make_driver_data(void)
{
  actimer_start(1, 0); laze();
  actimer_start(0, 0); laze();
  actimer_stop(0, 0, 1); laze();
  actimer_stop(1, 0, 2);
}

static void test_driver_data(bool nonzero)
{
  for (int i = 0; i < 2; i++) {
    check(actimer_inquire(i) == ACTIMER_STOPPED, "a driver timer was forgotten");
#if USE_PTHREAD
    check(actimer_get_time(i) == 0, "a driver timer was not erased");
    check(actimer_get_work(i) == 0, "a driver timer was not erased");
#endif
    check((actimer_get_time_total(i) > 0) == nonzero, "trouble with driver total time");
    check((actimer_get_work_total(i) > 0) == nonzero, "trouble with driver total work");
  }
}

static void doze(unsigned int milliseconds)
{
  struct timespec req, rem;
  req.tv_sec = milliseconds / 1000;
  req.tv_nsec = 1000*1000 * (milliseconds % 1000);
  while (nanosleep(&req, &rem) == EINTR)
    req = rem;
}

/*** Main Program ***/

int main(void)
{
  const char* name;
  int64_t imask, emask, incl[3], excl[3], work[3], Incl[3], Excl[3], Work[3];
  double tick;

#if USE_PTHREAD
  pthread_t minion;
  int error = pthread_create(&minion, NULL, &iterate, NULL);
  check(!error, "thread creation failed");
#endif

  // PHASE 0: BASIC TESTS OF DATA RETRIEVAL AND DETAIL LEVELS

  check(actimer_limit_all_detail(1) == 0, "initial global detail should be 0");
  check(actimer_limit_all_detail(-1) == 1, "now the global detail should be 1");
  check(actimer_inquire(0) == ACTIMER_UNUSED, "initially, inquire should say UNUSED");
  check(actimer_measure_tick(0) == 0.0, "actimer should not be initialized yet");
  actimer_start(0, 0);
  check(actimer_inquire(0) == ACTIMER_RUNNING, "inquire(0) should be RUNNING");
  check(actimer_inquire(1) == ACTIMER_UNUSED, "inquire(1) should be UNUSED");
  laze();
  doze(10);  // wait for 0.01 second
  tick = actimer_measure_tick(0);
  // printf("first estimate: %g ticks per second\n", 1.0 / tick);
  check(tick > 0.0, "measure_tick should work now");
  actimer_stop(0, 0, 5);
  actimer_start(1, 1);    // should be ignored due to ACTIMER_MODULE_DETAIL
  laze();
  actimer_stop(1, 1, 1);
  check(actimer_inquire(0) == ACTIMER_STOPPED, "inquire(0) should be STOPPED");
  check(actimer_inquire(1) == ACTIMER_UNUSED, "inquire(1) should still be UNUSED");
  check(actimer_get_time(0) > 0, "get_time(0) should be positive");
  check(actimer_get_work(0) == 5, "get_work(0) should be 5");
  check(actimer_get_time(1) == 0, "get_time(1) should vanish");
  check(actimer_get_work(1) == 0, "get_work(1) should be 0");
  check(actimer_get_data(0, NULL, NULL) == 1, "timer mask should be 0x1");
  actimer_get_name(0, &name);
  check(name != NULL, "get_name(0) should exist");
  check(strcmp(name, "0") == 0, "get_name(0) should be \"0\"");
  actimer_get_name(1, &name);
  check(name == NULL, "get_name(1) should be NULL");

  actimer_erase();
  laze();
  check(actimer_get_time(0) == 0, "get_time(0) should be 0 after erasure");
  check(actimer_get_work(0) == 0, "get_work(0) should be 0 after erasure");
  check(actimer_get_data(0, NULL, NULL) == 0x1, "erasure should not change the timer mask");
  check(actimer_set_module_detail(1) == 0, "initial module detail should be 0");
  actimer_release();
  check(actimer_set_module_detail(-1) == 1, "release should not change module detail");
  check(actimer_inquire(0) == ACTIMER_UNUSED, "inquire(0) should be UNUSED after release");
  check(actimer_get_data(0, NULL, NULL) == 0x0, "timer mask should be clear after release");
  actimer_get_name(0, &name);
  check(name == NULL, "get_name(0) should be NULL after release");

  // Repeat the tests but with the global detail level the limiting factor
  check(actimer_limit_all_detail(0) == 1, "the global detail should still be 1");
  actimer_start(1, 0);
  actimer_start(0, 1);
  laze();
  actimer_stop(0, 1, 2);
  actimer_stop(1, 0, 3);
  check(actimer_get_time(0) == 0, "get_time(0) should vanish");
  check(actimer_get_work(0) == 0, "get_work(0) should be 0");
  check(actimer_get_time(1) > 0, "get_time(1) should be positive");
  check(actimer_get_work(1) == 3, "get_work(1) should be 3");

  // Test the use of shared modules, with both details levels at 1
  check(actimer_limit_all_detail(1) == 0, "global detail is wrong");
  init_shared();
  test_shared_init();

  // Test that inclusive and exclusive timings make sense
  actimer_start(0, 0); laze();
  check(actimer_get_time(0) > 0, "reading a running timer didn't work");
  actimer_erase(); laze();
  check(actimer_inquire(0) == ACTIMER_RUNNING, "erase changed timer state");
  check(actimer_get_time(0) > 0, "erase stopped a timer");
  actimer_switch(0, 0, 1); laze();
  actimer_start(1, 1); laze();
  actimer_stop(1, 1, 2); laze();
  actimer_switch(2, 0, 3); laze();
  make_shared_data();
  actimer_stop(2, 0, 4);
  {
    check(actimer_get_data(0, incl, NULL) == 0x7, "three timers should be used");
    check(actimer_get_data(1, excl, work) == 0x7, "three timers should be used");
    check(work[0] == 1 && work[1] == 2 && work[2] == 7, "work values are wrong");
    check(excl[0] < incl[0], "inclusive and exclusive should disagree for timer 0");
    check(incl[1] == excl[1], "inclusive and exclusive should agree for timer 1");
    check(excl[2] < incl[2], "inclusive and exclusive should disagree for timer 2");
    check(incl[0] == excl[0] + incl[1], "nesting of timers 0 and 1 should be apparent");
  }

  // PHASE 1: TEST LOCAL ACCUMULATION ACROSS THREADS

  tell_minion(sum_phase);
  
  // First try the local module
  imask = actimer_get_data(0, incl, NULL);
  emask = actimer_get_data(1, excl, work);
  actimer_accumulate();
  check(actimer_get_data_total(0, Incl, Work) == imask, "bad mask for inclusive totals");
  check(actimer_get_data_total(1, Excl, NULL) == emask, "bad mask for exclusive totals");
  for (int i = 0; i < 3; i++)
    check(incl[i] == Incl[i] && excl[i] == Excl[i] && work[i] == Work[i],
          "accumulated values don't match original values");
  check(actimer_get_data(0, incl, NULL) == imask, "accumulation changed inclusive mask");
  check(actimer_get_data(1, excl, work) == emask, "accumulation changed exclusive mask");
#if USE_PTHREAD
  for (int i = 0; i < 3; i++)
    check(incl[i] == 0 && excl[i] == 0 && work[i] == 0,
          "accumulation failed to erase the local values");
  actimer_release();
  actimer_get_name(0, &name);
  check(name != NULL, "couldn't retrieve timer name from totals");
#endif
  actimer_erase_total();
  check(actimer_get_data_total(0, Incl, Work) == imask, "erase_total changed incl mask");
  check(actimer_get_data_total(1, Excl, NULL) == emask, "erase_total changed excl mask");
  for (int i = 0; i < 3; i++)
    check(Incl[i] == 0 && Excl[i] == 0 && Work[i] == 0,
          "erase_total failed to erase the total values");
  check(actimer_measure_tick(0) > 0.0, "measure_tick stopped working");

  // Now try cross-thread accumulation
  accum_shared();
  wait_for_minion(sum_phase);
  test_shared_accum();
  actimer_release_total();
  check(actimer_get_data_total(0, NULL, NULL) == 0, "release_total should clear the mask");
  actimer_get_name(0, &name);
  check(name == NULL, "release_total should remove names");
  tick = actimer_measure_tick(0);
  check(tick > 0.0, "measure_tick stopped working");
  // printf("second estimate: %g ticks per second\n", 1.0 / tick);

  // Test actimer_summarize_general (to cover actimer_summarize)
  actimer_start(2, 0);
  laze();
  actimer_stop(2, 0, 1);
  actimer_summarize_general(&bitbucket, NULL);
  check(actimer_get_data_total(0, Incl, Work) == 0x4, "summarize changed the mask");
  for (int i = 0; i < 3; i++)
    check(Incl[i] == 0 && Work[i] == 0, "summarize failed to erase the total values");

  // PHASE 2: TEST MULTI-MODULE ACCUMULATION

  tell_minion(thread_phase);

  make_driver_data();
  make_shared_data();
  actimer_accumulate_all_modules();

  wait_for_minion(thread_phase);

  test_driver_data(true);
  test_shared_data(true);
  actimer_erase_all_totals();
  test_driver_data(false);
  test_shared_data(false);

  // PHASE 3: TEST MULTI-MODULE ERASURE

  tell_minion(reset_phase);

  make_driver_data();
  make_shared_data();
  actimer_erase_all_modules();
  actimer_accumulate_all_modules();

  wait_for_minion(reset_phase);

  test_driver_data(false);
  test_shared_data(false);

#if USE_PTHREAD
  tell_minion(final_phase);
  wait_for_minion(final_phase);
  void* retval;
  pthread_join(minion, &retval);
  check(retval == NULL, "minion died unhappily");
  pthread_cond_destroy(&cond);
  pthread_mutex_destroy(&lock);
#endif

  actimer_cleanup();
  return 0;
}
