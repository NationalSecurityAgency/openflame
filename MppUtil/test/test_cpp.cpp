#ifndef __STDC_CONSTANT_MACROS
#define __STDC_CONSTANT_MACROS  // needed by loom for UINT64_C()
#endif

#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>

#if 0
#include <mpp_utilV4_loom.h>  // shows problem with LOOM_TASK()
#else
#include <mpp_utilV4_pthread.h>
#endif
#include <mpp_utilV4.h>

int
main (int argc, char *argv[]) {

    // Must be static so it can be mirrored by PEs.
    static mpp_job_t job;
    static long global;		// Number of steps done by all PEs.

    ulong start = 0;
    ulong increment = 2;
    ulong stop = 20;
    mpp_job_schedule sch = MPP_JOB_DEFAULT();
    mpp_job_checkpoint check  = MPP_JOB_CP_DISABLE();
    //mpp_job_checkpoint check2 = MPP_JOB_CP_ENABLE("intermediate.cp", 5.0);
    bool thread_safe = false;
    long local = 0;		// Number of steps done by this PE.
    ulong next;

    mpp_util_init(argc, argv, NULL);

    mpp_job_init(&job, start, increment, stop, sch, check);

#if 1
    // note that g++ says:  extended initializer lists only available with -std=c++11 or -std=gnu++11
    // icpc gives an error: error: expected an expression
    mpp_job_init(&job, start, increment, stop, MPP_JOB_BLOCKED(), MPP_JOB_CP_DISABLE());
#endif

#ifdef __cplusplus
    mprint(0, 0, "__cplusplus has value %ld\n", (long)__cplusplus);
#endif

    while (MPP_JOB_NONE != (next = mpp_job_next (&job, thread_safe))) {
        printf("MY_PROC = %3lu: next = %lu\n", MY_PROC, next);
        local += increment;
    }

    global = mpp_accum_long(local);
    if (0 == MY_PROC) {
        printf ("Total steps done is %ld\n", global);
    }

    mpp_util_fin ();

    return EXIT_SUCCESS;

}
