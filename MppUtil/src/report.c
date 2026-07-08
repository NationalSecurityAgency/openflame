#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#if HAVE_REGEX_H
#include <sys/types.h>
#include <regex.h>
#endif

#define DEBUG 5

// Verbosity levels (TODO: maybe move to some header file and rename)
enum {
  verb_minimal     = 0, verb_averages_only = 1, verb_astonishing   = 2,
  verb_interesting = 3, verb_distracting   = 4, verb_distributions = 5
};

void mpp_util_summarize (bool full_summary_and_reset)
{
  int    i;
  long   n_err = 0;

  // let's try to compute utilization
  
  double   secs_per_tick = 0.;
  int64_t  main_thread_ticks  = 0;     // all ticks from mpp_util_init to mpp_util_fin (main thread)
  int64_t  worker_ticks  = 0;     // all ticks (worker threads)
  int64_t  mpp4_ticks    = 0;     // ticks spent in mpp_utilV4 library (all threads)
  uint64_t valid_mask    = 0x0;
  bool     threaded      = false;

  int64_t  ticks[tm_n_timers];
  
  for (i = 0; i < tm_n_timers; i++)
    ticks[i] = 0;

  // save mprint format now
  char save_format[128];
  mprint_get_format(save_format, sizeof(save_format));

  mprint(0, 5, "starting calls to actimer functions\n");
  
  // NOTE: must call _before_ accumulation or we lose the data needed for our measurement
  secs_per_tick = actimer_measure_tick(0);
  
  if (secs_per_tick <= 0.) {
    mprint(MY_PROC, 0, "ERROR: secs_per_tick %f <= 0.\n", secs_per_tick);
    n_err++;
  }
  n_err = mpp_accum_long(n_err);
  if (n_err) {
    mprint(MY_PROC, 0, "skipping reporting due to prior error\n");
    goto SKIP_REPORTING;
  }

  if (full_summary_and_reset) {  // accumulate over all modules

    // if possible accumulate on workers; else user must handle this
    if (mpp_threading.safe && (NULL != mpp_threading.worker_ctl)) {
      mprint(0, 1, "accumulating worker timing data (all modules)\n");
      mpp_threading.worker_ctl(mpp_threading.worker_accum_all_modules);
    }
    
    // now accumulate on main thread (all modules)
    mpp_actimer_accumulate_all_modules();
  }
  else {  // only accumulate within mpp module

    // if possible accumulate on workers; else user must handle this
    if (mpp_threading.safe && (NULL != mpp_threading.worker_ctl)) {
      mprint(0, 1, "accumulating worker timing data (mpp4 module only)\n");
      mpp_threading.worker_ctl(mpp_threading.worker_accum);
    }
    
    // now accumulate on main thread (mpp4 module only)
    mpp_actimer_accumulate();
  }

  // total ticks in main thread (inclusive)
  main_thread_ticks = actimer_get_time_total(tm_main_thread_all);

  // total ticks in worker threads (inclusive)
  worker_ticks = actimer_get_time_total(tm_worker_all);
  
  // get exclusive timings
  valid_mask = actimer_get_data_total(true, ticks, NULL);
  
  if (valid_mask & (0x1uL << tm_main_thread_all)) {
    // tm_main_thread_all should have been running
    // ticks already gather into main_thread_ticks
    valid_mask ^= 0x1uL << tm_main_thread_all;
  }
  else {
    mprint(MY_PROC, 0, "WARNING: unexpected valid_mask %016lx  (%016lx)\n",
            valid_mask, (0x1uL << tm_main_thread_all));
  }

  if (valid_mask & (0x1uL << tm_worker_all)) {
    // evidence of threads
    threaded = true;
    // ticks already gather into worker_ticks
    valid_mask ^= 0x1uL << tm_worker_all;
  }
    
  // compute (exclusive) ticks inside mpp4 library
  for (i = 0; i < tm_n_timers; i++)
    mpp4_ticks += (valid_mask & (0x1uL << i)) ? ticks[i] : 0;
  
  mprint(MY_PROC, 5,
          "secs_per_tick %e  main_thread %ld  workers %ld  mpp4 %ld  valid_mask %016lx\n",
          secs_per_tick, main_thread_ticks, worker_ticks, mpp4_ticks, valid_mask);
  
  mprint(MY_PROC, 3, "my est. app utilization: %6.2f%%\n",
          (main_thread_ticks + worker_ticks - mpp4_ticks) * 100.0 /
          MAX(main_thread_ticks + worker_ticks, 1));

  // in theory the clocks on the PEs could vary, so we must
  // convert to secs before accumulating
  {
    double main_thread     = secs_per_tick * main_thread_ticks;
    double worker     = secs_per_tick * worker_ticks;
    double mpp4       = secs_per_tick * mpp4_ticks;
    double max_main_thread = mpp_max_double(main_thread);
    double sum_main_thread = mpp_accum_double(main_thread );
    double sum_worker = mpp_accum_double(worker );
    double sum_mpp4   = mpp_accum_double(mpp4);
    
    double elapsed_scaled = 0.;
    double sum_all_scaled = 0.;

    const char *units = NULL;
    
    // we divide by these, so make sure they are positive:
    main_thread     = MAX(main_thread,     1.0e-9);
    sum_main_thread = MAX(sum_main_thread, 1.0e-9);
    
    mprint_set_format(MPP_UTIL_STRING);
  
    mprint(0, 0, "\n");

    int s = actimer_limit_all_detail(-1);
    mprint(0, 0, "Note: timing and utilization estimates based on actimer detail level %d.\n", s);
    if (s < MAX(GET_DETAIL, PUT_DETAIL)) {
      mprint(0, 0,
              "Set env. var. MPP_ACTIMER to a larger value for more mpp4 coverage.\n"
              "Note that larger values may incur additional overhead.\n"
              "  for atomics: %d  gets: %d  puts: %d\n", 
              ATOMIC_DETAIL, GET_DETAIL, PUT_DETAIL);
    }
    mprint(0, 0, "\n");

    // elapsed time (max over all PEs)
    elapsed_scaled = scale_time(max_main_thread, &units);
    mprint(0, 0, "elapsed time:               %7.3f%s\n", elapsed_scaled, units);
    
    // total CPU time
    sum_all_scaled = scale_time(sum_main_thread + sum_worker, &units);
    mprint(0, 0, "aggregate CPU time:         %7.3f%s\n", sum_all_scaled, units);

    if (threaded) {
      // average performance scaling due to threading
      mprint(0, 0, "worker to main thread ratio      %7.3fX (average over PEs)\n",
              sum_worker / sum_main_thread);
    }
    else {
      mprint(0, 0, "no worker threads detected\n");
    }

    // only attempt this if at least the basic calls are covered
    if (s >= BASE_DETAIL) {
      // average total utilization
      mprint(0, 0, "estimated app utilization:  %7.3f%% (average over PEs)\n",
              100. * (sum_main_thread + sum_worker - sum_mpp4) / (sum_main_thread + sum_worker));
      
      // mpp4 overhead (max over all PEs)
      double max_overhead = mpp_max_double(mpp4 / (main_thread + worker));
      mprint(0, 0, "estimated mpp_utilV4 time:  %7.3f%% (max over PEs)\n",
              100. * max_overhead);
    }    
  }

  // try to organize mprints by PE:
  mpp_barrier(1);
  // sleep ~50 msec
  mpp_nanosleep(50 * 1.0e6);

  // we report the actimer summary, which also clears the global state (in every module)
  if (full_summary_and_reset) {
    int verbosity = verb_astonishing;

    // TODO: We now have the ability in actimer to independently report and reset.
    // TODO: So mpp4 could be modified as well to make use of this feature.

    char *val = getenv("MPP_SUMMARY");
    if (NULL != val) {
      verbosity = atoi(val);
    }
    // new actimer v1.3
    mpp_actimer_summarize(verbosity, true);
  }

SKIP_REPORTING:
  // try to organize mprints by PE:
  mpp_barrier(1);
  // sleep ~50 msec
  mpp_nanosleep(50 * 1.0e6);

  // restore mprint format
  mprint_set_format(save_format);
}

/*** Compute summary statistics for actimer counts ***/

typedef struct stat_pair {
  double value;
  long who;
} stat_pair_t;

#define MS_SORTTYPE stat_pair_t
#define MS_COMPARE(A,B) ((A).value < (B).value)
#include <multisort.h>

static void build_sketch (actimer_sketch_t* sketch, long n, int64_t counts[n][3],
                          int index, bool ratio, stat_pair_t pairs[n])
{
  size_t n_valid = 0;
  for (long i = 0; i < n; i++) {
    if (counts[i][0] < 0 || (ratio && counts[i][2] <= 0))
      continue;
    if (ratio)
      pairs[n_valid].value = counts[i][index] * 1.0 / counts[i][2];
    else
      pairs[n_valid].value = counts[i][index];
    pairs[n_valid].who = i;
    n_valid++;
  }
  sketch->n_valid = n_valid;
  if (0 == n_valid)
    return;

  ms_sort_stat_pair_t(pairs, n_valid, 0);

  for (int j = 0; j < 4; j++) {
    long i = (j < 2) ? j : n_valid + (j - 4);
    if (i >= 0 && i < n_valid) {
      sketch->extremes[j] = pairs[i].value;
      sketch->who[j] = pairs[i].who;
    }
  }
  mprint(0, DEBUG, "n_valid = %zu: (%g,%ld) - (%g,%ld)\n",
          n_valid, sketch->extremes[0], sketch->who[0], sketch->extremes[3], sketch->who[3]);

  const size_t q = 10;
  for (int j = 1; j < q; j++) {
    size_t index = (j * (n_valid - 1)) / q;
    size_t offset = j * (n_valid - 1) - q * index;
    double quantile = pairs[index].value;
    if (offset) {
      double weight = offset * (1.0 / q);
      quantile = (1.0 - weight) * quantile + weight * pairs[index + 1].value;
    }
    sketch->deciles[j - 1] = quantile;
  }
}

// Returns true on success, false on failure.  If complete stats are not wanted,
// then stats_bud should be NULL.
static bool collate_module (actimer_context_t* context, const char* name, void* scratch,
                            actimer_context_t** averages_bud, actimer_stats_t** stats_bud)
{
  actimer_context_t* average = NULL;
  actimer_stats_t* stats = NULL;

  long n_timers = 0;
  if (context) {
    n_timers = context->n_timers;
    while (n_timers > 0 && context->timers[n_timers - 1].total_time <= 0)
      n_timers--;
  }
  n_timers = mpp_max_long(n_timers);
  mprint(0, DEBUG, "n_timers = %ld\n", n_timers);
  if (0 == n_timers)
    return false;

  // Create the new structures on PE 0
  if (0 == MY_PROC) {
    average = calloc(1, ACTIMER_SIZEOF(n_timers));
    *averages_bud = average;
    average->name = name;
    average->n_timers = n_timers;

    int n_digits = 1;
    for (long n_procs = 10; n_procs < PROCS; n_procs *= 10)
      n_digits++;

    if (stats_bud) {
      stats = calloc(1, sizeof(actimer_stats_t));
      *stats_bud = stats;
      stats->n_digits = n_digits;
      stats->n_timers = n_timers;
      for (int x = 0; x < 2; x++) {
        stats->time[x] = calloc(n_timers, sizeof(actimer_sketch_t));
        stats->work[x] = calloc(n_timers, sizeof(actimer_sketch_t));
        stats->price[x] = calloc(n_timers, sizeof(actimer_sketch_t));
      }
    }
  }

  for (long i_timer = 0; i_timer < n_timers; i_timer++) {
    actimer_t* timer = NULL;
    if (context && i_timer < context->n_timers)
      timer = &context->timers[i_timer];

    // Agree on a name for this timer
    char* timer_name = NULL;
    long first = mpp_min_long((timer && timer->name) ? MY_PROC : PROCS);
    if (0 == first)
      timer_name = (0 == MY_PROC) ? strdup(timer->name) : NULL;
    else if (first < PROCS) {
      char dest[128];
      const char* source = (MY_PROC == first) ? timer->name : "";
      ssize_t length = mpp_buffered_collect(dest, 127, (void*)source, strlen(source), 0);
      dest[length] = 0;
      timer_name = (0 == MY_PROC) ? strdup(dest) : NULL;
    }

    // Transmit all the timing data to PE 0
    int64_t data[3] = { -1 };
    if (timer) {
      data[0] = timer->total_time;
      data[1] = timer->exclu_time;
      data[2] = timer->total_work;
    }
    int64_t (*counts)[3] = scratch;
    mpp_buffered_collect(counts, PROCS * sizeof(data), data, sizeof(data), 0);

    // Combine the timing data
    if (0 == MY_PROC) {
      size_t n_valid = 0;
      double sums[3] = { 0.0, 0.0, 0.0 };
      for (long n = 0; n < PROCS; n++)
        if (counts[n][0] > 0) {
          n_valid++;
          for (int i = 0; i < 3; i++)
            sums[i] += counts[n][i];
        }

      timer = &average->timers[i_timer];
      if (n_valid > 0) {
        timer->total_time = (sums[0] / n_valid) + 0.5;
        timer->exclu_time = (sums[1] / n_valid) + 0.5;
        timer->total_work = (sums[2] / n_valid) + 0.5;
      }
      timer->name = timer_name;

      if (stats && n_valid > 0) {
        void* workspace = counts + PROCS;
        for (int x = 0; x < 2; x++) {
          mprint(0, DEBUG, "collating timer %s\n", timer_name);
          build_sketch(stats->time[x] + i_timer, PROCS, counts, x, false, workspace);
          build_sketch(stats->work[x] + i_timer, PROCS, counts, 2, false, workspace);
          build_sketch(stats->price[x] + i_timer, PROCS, counts, x, true, workspace);
        }
      }
    }
  }

  return true;
}

static MPP4_NOWARN
void collate_totals (actimer_thread_t* totals, actimer_context_t** averages_bud,
                     actimer_stats_t** stats_bud)
{
  void* scratch = malloc(PROCS * (3 * sizeof(int64_t) + sizeof(stat_pair_t)));

  // PE 0 must also allocate a local buffer for strings (module names).
  // This buffer is also used to distribute instructions (of type char):
  //   0 = don't participate in this round
  //   1 = participate in this round
  //   2 = stop, all done

  char* names = NULL;
  actimer_context_t* context = (totals ? totals->base : NULL);
  long max_length = 0;
  for (; context != NULL; context = context->next) {
    long length = context->name ? strlen(context->name) : 0;
    if (length > max_length)
      max_length = length;
  }
  max_length = mpp_max_long(max_length);
  size_t names_bytes = PROCS * (max_length + 1);
  if (0 == MY_PROC)
    names = malloc(names_bytes);

  context = totals->base;
  for (int index = 0; ; index++) {
    const char* name;
    char participate = 1;

    if (0 == index)
      name = (0 == MY_PROC) ? strdup("") : NULL;
    else {
      name = context ? context->name : "";
      size_t bytes = strlen(name) + 1;
      ssize_t concat = mpp_buffered_collect(names, names_bytes, (void*)name, bytes, 0);

      if (0 == MY_PROC) {
        // If all names are empty, we are done
        if (concat <= PROCS)
          for (long n = 0; n < PROCS; n++)
            names[n] = 2;
        else {
          // Find the lexicographically earliest nonempty name
          char* p = names;
          name = NULL;
          for (long n = 0; n < PROCS; n++) {
            if (p[0] && (!name || strcmp(p, name) < 0))
              name = p;
            p += strlen(p) + 1;
          }
          name = strdup(name);
          // Determine which processes have a matching context
          p = names;
          for (long n = 0; n < PROCS; n++) {
            char match = (strcmp(p, name) == 0);
            p += strlen(p) + 1;
            names[n] = match;
          }
        }
      }

      mpp_buffered_distribute(&participate, 1, names, PROCS, 0);
      if (participate == 2)
        break;
    }

    bool ok = collate_module((participate ? context : NULL), name,
                              scratch, averages_bud, stats_bud);
    if (0 == MY_PROC) {
      if (ok) {
        averages_bud = &(*averages_bud)->next;
        if (stats_bud)
          stats_bud = &(*stats_bud)->next;
      }
      else
        free((void*)name);
    }

    if (participate)
      context = context->next;
  }

  free(names);
  free(scratch);
}

static void suppress_sketch (actimer_sketch_t* sketches, int n)
{
  if (sketches)
    sketches[n].n_valid = 0;
}

static double sketch_range (actimer_sketch_t* sketches, int n)
{
  return sketches ? sketches[n].extremes[3] - sketches[n].extremes[0] : 0.0;
}

static MPP4_NOWARN
void suppress_boring_stats (actimer_context_t* averages, actimer_stats_t* stats,
                            int verbosity)
{
  // Compute the number of thread-ticks per PE covered by this summary
  int64_t globaltix = averages ? averages->timers[0].total_time : 0;
  if (0 == globaltix)
    return;

  // Choose thresholds for reporting
  double t_noise, t_time, t_sigmage, t_work, t_price;
  if      (verbosity == verb_astonishing)
    t_noise = 0.00100, t_time = 1.00, t_sigmage = 20.0, t_work = 0.50, t_price = 1.00;
  else if (verbosity == verb_interesting)
    t_noise = 0.00010, t_time = 0.20, t_sigmage = 10.0, t_work = 0.10, t_price = 0.20;
  else if (verbosity == verb_distracting)
    t_noise = 0.00001, t_time = 0.04, t_sigmage = 6.00, t_work = 0.02, t_price = 0.04;
  else
    return;

  double noise = t_noise * globaltix;
    
  while (averages && stats) {
    for (int x = 0; x < 2; x++)
      for (int n = 0; n < stats->n_timers; n++) {
        // Check whether the activity is substantial
        actimer_t* timer = &averages->timers[n];
        int64_t mean = x ? timer->exclu_time : timer->total_time;
        if (mean < noise) {
          suppress_sketch(stats->time[x], n);
          suppress_sketch(stats->work[x], n);
          suppress_sketch(stats->price[x], n);
          continue;
        }

        // Check whether the distributions are interesting
        if (sketch_range(stats->time[x], n) < fmax(t_time * mean, noise))
          suppress_sketch(stats->time[x], n);
        int64_t work = timer->total_work;
        if (!work || (sketch_range(stats->work[x], n) <
                      fmax(t_sigmage * sqrt(work), t_work * work)))
          suppress_sketch(stats->work[x], n);
        if (!work || sketch_range(stats->price[x], n) < mean * t_price / work)
          suppress_sketch(stats->price[x], n);
      }

    averages = averages->next;
    stats = stats->next;
  }
}

// Collective operation that behaves like actimer_summarize(), but instead
// of reporting data from one PE, it reports time and work values averaged
// across all PEs.  It also optionally prints distribution information,
// depending on the verbosity, and optionally resets the timing data.

void mpp_actimer_summarize (int verbosity, bool reset)
{
  double times[3];
  actimer_thread_t* totals = actimer_acquire_totals(times);
  // To avoid deadlock (due to locks in actimer, and actimered mpp4 calls,
  // temporarily suppress use of actimer
  int detail = actimer_limit_all_detail(0);

#if MPP_MIMD   // Shmem / MPI case
  for (int i = 0; i < 3; i++)
    times[i] = mpp_accum_double(times[i]) / PROCS;

  actimer_context_t* averages = NULL;
  actimer_stats_t* stats = NULL;
  bool want_stats = (verbosity > verb_averages_only);
  collate_totals(totals, &averages, want_stats ? &stats : NULL);

  if (0 == MY_PROC) {
    if (want_stats && verbosity < verb_distributions)
      suppress_boring_stats(averages, stats, verbosity);

    if (verbosity > verb_minimal) {
      // UNSAFE CAST: assumes that casting between void* and FILE* is a no-op
      actimer_printer_f* printer = (actimer_printer_f*) mprint_get_filter();
      actimer_print_summary(printer, mprint_get_fp(), "times>", averages, stats, 3, times);
    }
  }
  
  while (NULL != averages) {
    actimer_context_t* next_averages = averages->next;
    for (int n = 0; n < averages->n_timers; n++)
      free((void*) averages->timers[n].name);
    free((void*) averages->name);
    free(averages);
    averages = next_averages;
  }

  while (NULL != stats) {
    actimer_stats_t* next_stats = stats->next;
    for (int x = 0; x < 2; x++) {
      free(stats->time[x]);
      free(stats->work[x]);
      free(stats->price[x]);
    }
    free(stats);
    stats = next_stats;
  }

#else  // uniprocessor case
  if (verbosity > verb_minimal) {
    actimer_printer_f* printer = (actimer_printer_f*) mprint_get_filter();
    actimer_print_summary(printer, mprint_get_fp(), "times>", totals->base, NULL, 3, times);
  }

#endif

  actimer_limit_all_detail(detail);
  actimer_release_totals(totals, reset);
}

void mpp_report_env (int (*report)(FILE *, const char *format, ...),
                     FILE *fp, int who, const char *prefix)
{
  if (MY_PROC != who)
    return;
  if (NULL == prefix)
    prefix = "";
  
  // data & time
  {
    time_t t;
    char date[32];
    memset(date, 0, sizeof(date));
    
    time(&t);
    strftime(date, sizeof(date), "%F %TZ", gmtime(&t));  // ISO 8601 format
    report(fp, "%sstarted @ %s\n", prefix, date);
  }
#if defined(MPP_UTIL_GIT_BRANCH) && defined(MPP_UTIL_GIT_COMMIT)
  report(fp, "%slibrary %s built on %s (%s @ %s)\n", prefix,
         MPP_UTIL_VERSION_STRING, __DATE__,
         MPP_UTIL_GIT_BRANCH, MPP_UTIL_GIT_COMMIT);
#else
  report(fp, "%slibrary %s built on %s\n", prefix, MPP_UTIL_VERSION_STRING, __DATE__);
#endif

  // PE0 / PE count info:
  report(fp, "%sPE count %ld", prefix, PROCS);
  if (0 == who)
    report(fp, "    PE 0 is %-20s", mpp_hostname());
  report(fp, "\n");

  // several on same line:
  report(fp, "%smimd %d  debug 0x%x", prefix, mpp_mimd(), mpp_debug_get());
  const char *name = NULL;
  int major = 0;
  int minor = 0;
#if MPP_USE_SHMEM  // shmem version:
  name = "SHMEM";
#ifdef SHMEM_MAJOR_VERSION
  major = SHMEM_MAJOR_VERSION;
#endif
#ifdef SHMEM_MINOR_VERSION
  minor = SHMEM_MINOR_VERSION;
#endif
#endif
#if MPP_USE_MPI  // MPI version:
  name = "MPI";
#ifdef MPI_VERSION
  major = MPI_VERSION;
#endif
#ifdef MPI_SUBVERSION
  minor = MPI_SUBVERSION;
#endif
#endif
  if (name)
    report(fp, "  %s%d.%d", name, major, minor);
  // threading info:
  if (mpp_threading.safe)
    report(fp, "  THREADSAFE");
  // terminate several on same line
  report(fp, "\n");

  {
    char *var_list[] = {"SLURM_JOB_NODELIST", "SLURM_JOB_ID"};
    const int count = sizeof(var_list)/sizeof(char *);

    for (int i = 0; i < count; ++i) {
      char *val = getenv(var_list[i]);
      if (NULL != val)
        report(fp, "%s%s is %s\n", prefix, var_list[i], val);
    }
  }

  // misc:
  if (mprint_get_level() >= 2) {
    report(fp, "%scommunicator size is %ld bytes\n", prefix, sizeof(MPP_COMM_CURR));
  }

  int print_sheap = 1;

#if HAVE_REGEX_H
  if (getenv("MPP_ENV") && 0 < atoi(getenv("MPP_ENV"))) {
    regex_t re;
    if (regcomp(&re, "^(SHMEM|SMA|OMPI|PMIX|XT|UCX|HCOLL)_", REG_EXTENDED)) {
      report(fp, "%sWARNING: Unable to dump environment variables\n", prefix);
    }
    else {
      extern char **environ;
      mpp_string *str = mpp_string_new("");
      for (size_t i = 0; environ[i] != NULL; i++) {
        if (0 == regexec(&re, environ[i], 0, NULL, 0)) {
          mpp_string_assign(str, environ[i]);
          char *name = str->str;
          char *val = strchr(name, '=');
          if (NULL == val)
            continue;
          *val = '\0';
          val++;
          report(fp, "%s%s = %s\n", prefix, name, val);
        }
      }
      mpp_string_free(str, true);
      regfree(&re);
      print_sheap = 0;
    }
  }
#endif

  if (print_sheap) {
    // symmetric heap:
    static const char *sym[] = {
      "SHMEM_SYMMETRIC_HEAP_SIZE", "SMA_SYMMETRIC_SIZE", "XT_SYMMETRIC_HEAP_SIZE", "SHMEM_SYMMETRIC_SIZE",
      ""  // terminates the list of items to check for
    };
    const char **var=&sym[0];
  
    while (strlen(*var) > 0) {
      char *val = getenv(*var);
      if (val)
        report(fp, "%s%s = %s\n", prefix, *var, val);
      var++;
    }
  }

  fflush(fp);
}

