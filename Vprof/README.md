# VPROF

Library for collecting profile data for visualization with `vpvis` (see [Vis README.md](../Vis/README.md)).

## Example Code

`OpenMP` example using `vprof`

~~~ c
// Example using OpenMP
#include <omp.h>
#include <vprof.h>
#define MODULE_ID 0  // Application takes module 0 by convention

// Declare an enum with the names of each operation to profile
enum { prof_outer, prof_work };

int main(int argc, char *argv[])
{
    // Default detail level (-1) disables profiling
    int detail_level = -1;
    if (argc > 1) {
        detail_level = atoi(argv[1]);
    }
    if (argc > 2) {
        omp_set_num_threads(atoi(argv[2]));
    }

#pragma omp parallel
    {
        printf("Running on thread %d of %d\n", omp_get_thread_num(), omp_get_num_threads());
    }

    vprof_init(argc, (const char **)argv, detail_level, 0, omp_get_thread_num, NULL);
    vprof_t sample = vprof_new(0);

    // Do some work
    uint64_t total_work = 1ul << 28;
    uint64_t work_chunk = 1ul << 10;
    uint64_t sum = 0;

#pragma omp parallel for reduction(+ : sum)
    for (uint64_t i = 0; i < total_work; i += work_chunk) {
        // Using a higher detail level because higher volume of data
        vprof_t sample2 = vprof_new(1);
        uint64_t my_sum = 0;
        for (uint64_t j = 0; j < work_chunk; j++) {
            my_sum += i + j;
        }
        sum += my_sum;
        vprof_stop(&sample2, MODULE_ID, prof_work, work_chunk);
    }
    printf("sum: %ld\n", sum);

    // Stop the sample started before the outer loop
    vprof_stop(&sample, MODULE_ID, prof_outer, total_work);

    vprof_summarize(stdout);

    vprof_finalize();
}
~~~

## Example Programs

There are example applications to show how to use `vprof` with various parallel programming paradigms.

- `driver` - example with loom threads
- `driver_loom` - example using loom tangled warps
- `driver_openmp` - example using OpenMP threads
- `driver_mpputil` - example doing a broadcast with mpp_utilV4 communication
- `driver_shmem` - minimal multiprocess example using shmem

Every example takes an integer as the first command line argument and sets the detail level for `vprof`.
All examples except `driver` default to detail level -1 which disables profiling, `driver` defaults to level 0.
`driver_openmp` takes a second command line argument for the number of threads (as in the example above).
There are several environment variables that control `vprof` (see the `vprof` man page for details). There are
three `VPROF_DETAIL`, `VPROF_SUMMARY`, and `VPROF_DISABLE_DATA` that are particularly helpful.

- `VPROF_DETAIL` sets the detail level and overrides what is provided in the code to `vprof_init()`.
- If `VPROF_SUMMARY` is non-zero, timings are accumulated and summary data can be written using `vprof_summarize()` or `vprof_mp_summarize()`.
- If `VPROF_DISABLE_DATA` is non-zero, the profiling times are aggregated but not written to disk; this should only be set if also enabling `VPROF_SUMMARY` otherwise no data will be saved.

Below are a few command line that can be run in the Vprof/examples build directory to exercise a couple of the example programs.

~~~ sh
./driver # Defaults to level 0, but no summary information is saved or printed to stdout
VPROF_DETAIL=1 ./driver -1 # Sets initial detail to -1 (profiling disabled), but overrides with VPROF_DETAIL to level 1
./driver_openmp # Defaults to level -1 (profiling disabled)
./driver_openmp 0 8 # Set profiling to level 0 and runs with 8 threads
VPROF_DETAIL=0 VPROF_SUMMARY=1 ./driver_openmp # Detail level 0 and report summary data at then end of the program
VPROF_DETAIL=0 VPROF_SUMMARY=1 VPROF_DISABLE_DATA=1 ./driver_openmp # Detail level 0, report summary data, but don't save profiling data to disk
~~~

Because `VPROF_DETAIL`, `VPROF_SUMMARY`, and `VPROF_DISABLE_DATA` are so commonly used, `VPROF_DETAIL` can be used to set all three with a comma
separated triple. Here is the usage:

~~~ sh
VPROF_DETAIL=<LEVEL>[,<ENABLE_SUMMARY>[,<DISABLE_DATA>]]
~~~

Here are a few examples:

~~~ sh
VPROF_DETAIL=0     : will set detail level to 0 and summary and disable data with both be default values (i.e., no summary and data enabled)
VPROF_DETAIL=0,1   : will set detail level to 0 and enable the vprof summary
VPROF_DETAIL=2,1,1 : will set the detail level to 2, enable the vprof summary, and disable saving data
VPROF_DETAIL=1,0,1 : will set the detail level to 1, disable the summary, and disable data (NOTE: nothing is
                             saved in this case, so this is essentially the same as setting VPROF_DETAIL=-1)
~~~

## Benchmark

There is a benchmark application `bench` in the examples directory that times `vprof` in various situations. It includes timings for:

- a new sample with a start time without an associated stop (i.e., `vprof_new()`)
- a start of an existing sample without an associated stop (i.e., `vprof_start()`)
- starts and stops at a detail level that is enabled
- starts and stops at a detail level that is enabled with summary data enabled
- starts and stops that are disabled by detail level
- starts and stops that are disabled by module id (i.e., `vprof_disable_module()`); this is more expensive than timers disabled by detail level because module is only check in the stop function and the start time is still set
- starts and stops in a contended parallel context (uses default number of loom threads)
- starts and stops in a contended parallel context with summary data enabled

## Building `vprof`

The library can be built with or without examples using the CMake `VPROF_BUILD_EXAMPLES` option. By default
the examples are built and the examples depend on other libraries in `Openflame`. However, the `vprof` library
can be built without any dependence on other `Openflame` packages. In the `vprof` source directory (Vprof),
do the following:

~~~ sh
mkdir build
cd build
cmake -DVPROF_BUILD_EXAMPLES=OFF ..
make
~~~

## Libraries with `vprof`

There are 256 possible module IDs and `vprof` and `mpp_utilV4` claim the values 255 and 254 respectively.
By convention, an application uses the module ID 0. At runtime, each library that uses `vprof` that an application
depends on needs to have a unique module ID. Furthermore, each process in a multiprocess application needs to
agree on what the module IDs are for each library, otherwise data will be incorrectly attributed to events.

One way to handle this is for a library to provide an initialization function that the user calls to set the module ID.
If all libraries provide this function, the user will be able to set unique module IDs for each dependency
(see Vprof/examples/broadcast.c for an example).

`vprof` detail levels should be used carefully to avoid a large amount of data being saved at level 0. Most applications
will only need 2 or maybe 3 detail levels. In some cases, it may make sense for a library to only use detail levels strictly
greater than 0. One possibility is for a library to provide a user defined base detail level (see Vprof/examples/broadcast.c
for an example of this).

The user does have the ability to disable profiling by module ID at runtime, which can help mitigate issues where a library
provides unwanted profiling data. NOTE: Disabling by module ID is not as efficient as disabling by detail level because
the module ID is not known until vprof_stop() is called and a start time has to be recorded.

Finally, as with `mpp_utilV4`, a library developer may choose to provide two versions of the library, one with `vprof`
compiled in and one with `vprof` compiled out.
