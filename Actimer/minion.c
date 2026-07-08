// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Part of the test harness for actimer.

#include "tester.h"


#undef ACTIMER_MAIN
#define ACTIMER_MODULE_NAME minion
#include "actimer.h"

static void make_minion_data(void)
{
  actimer_initialize(128, NULL);
  actimer_start(127, 0); laze();
  actimer_start(126, 0); laze();
  actimer_stop(126, 0, 3); laze();
  actimer_stop(127, 0, 5);
}

// Test the data after it has been accumulated and possibly erased
static void test_minion_data(bool nonzero)
{
  int64_t time[128], work[128];
  int n;

#if USE_PTHREAD
  for (n = 0; n < 128; n++)
    time[n] = work[n] = -1;
  check(actimer_get_data(0, time, work) == 0x0, "minion local mask is nonzero");
  for (n = 0; n < 128; n++) {
    check(time[n] == (n < 126 ? -1 : 0), "get_data returned wrong minion time");
    check(work[n] == (n < 126 ? -1 : 0), "get_data returned wrong minion work");
  }
#endif

  for (n = 0; n < 128; n++)
    time[n] = work[n] = -1;
  check(actimer_get_data_total(1, time, work) == 0x0, "minion total mask is nonzero");
  for (n = 0; n < 126; n++) {
    check(time[n] == -1, "get_data_total altered an unused minion time");
    check(work[n] == -1, "get_data_total altered an unused minion work");
  }
  for (n = 126; n < 128; n++) {
    check((time[n] > 0) == nonzero, "get_data_total returned wrong minion time");
    check((work[n] > 0) == nonzero, "get_data_total returned wrong minion work");
  }
}


#undef ACTIMER_MODULE_NAME
#define ACTIMER_MODULE_NAME shared
#define ACTIMER_MODULE_DETAIL
#define ACTIMER_SHARED
#include "actimer.h"

void init_shared(void)
{
  actimer_set_module_detail(3);
  check(actimer_limit_all_detail(-1) == 1, "global detail should be global");
  actimer_start_named(0, 1, "X");
  laze();
  actimer_stop(0, 1, 4);
}

static void make_shared_data(void)
{
  actimer_start(0, 0); laze();
  actimer_start(1, 0); laze();
  actimer_stop(1, 0, 4); laze();
  actimer_stop(0, 0, 8);
}

void execute(int phase)
{
  switch (phase) {
  case sum_phase:
    actimer_accumulate();
    break;

  case thread_phase:
    make_minion_data();
    make_shared_data();
    actimer_accumulate_all_modules();
    test_minion_data(true);
    break;

  case reset_phase:
    make_minion_data();
    make_shared_data();
    actimer_erase_all_modules();
    actimer_accumulate_all_modules();
    test_minion_data(false);
    break;

  case final_phase:
    actimer_release_all_modules();
    break;

  default:
    fprintf(stderr, "unknown phase: %d\n", phase);
    exit(EXIT_FAILURE);
  }
}

void* iterate(void* arg)
{
  for (int phase = 1; phase <= final_phase; phase++) {
    wait_for_driver(phase);
    execute(phase);
    tell_driver(phase);
  }
  return NULL;
}
