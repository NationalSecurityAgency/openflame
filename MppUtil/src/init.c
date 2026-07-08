#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#include <unistd.h>  // _Exit

#if HAVE_BACKTRACE
#include <execinfo.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#if HAVE_SCHED_H
#include <sched.h>
#endif

static volatile bool mpp_util_ready = false;

int mpp_runtime_check (int user_version, int user_mimd, const char *user_package_version)
{
  //
  // Note: never change the order of these arguments; insert new ones at end only
  //

  // For MIMD, only output the check warnings on PE 0.
  char *envvar = getenv("SLURM_PROCID");
  if (user_mimd && envvar && (atoi(envvar) > 0))
    return 0;

  // Compilation vs. link check for library version
  //   Note: MPP_UTIL_VERSION is an integer version number, concatenating
  //   MAJOR + MINOR + 0, allowing for variances in the PATCH version.
  if (MPP_UTIL_VERSION != user_version) {
    printf("MPP_UTIL major version mismatch: lib %d  user %d\n", MPP_UTIL_VERSION, user_version);
    mpp_exit(1);
  }

  // Compilation vs. link check for MIMD
  if (mpp_mimd() != user_mimd) {
    printf("MPP_UTIL MIMD mismatch:  lib %s  user %s\n",
            (mpp_mimd()) ? "on" : "off",
            (user_mimd)  ? "on" : "off");
    printf("MPP_UTIL MIMD mode for the library must agree with your compilation flags\n");
    mpp_exit(1);
  }

  // package version mismatches are likely bad, but expert users may do this
  // so warn and continue...
  if (strcmp(MPP_UTIL_VERSION_STRING, user_package_version)) {
    printf("WARNING: MPP_UTIL package version mismatch: lib %s  user %s\n",
            MPP_UTIL_VERSION_STRING, user_package_version);
    printf("WARNING: check your build process and re-build, else unexpected behavior may be seen!\n");
    fflush(stdout);
  }
  // printf("XXXXXX %s\n", MPP_UTIL_VERSION_STRING);

  return 0;
}

// set mprint verbosity level

static
void set_verbosity (int argc, char *argv[])
{
  int   level = -1;
  char *val;

  // check env. var first
  if ((val = getenv("MPP_VERBOSE")) != NULL)
    level = atoi(val);

  // then check cmd line arg
  for (int i = 1; i < argc; i++) {
    if      (1 == sscanf(argv[i], "verbose=%d", &level)) {
      ;  // backwards compatibility
    }
    else if (1 == sscanf(argv[i], "mpp_verbose=%d", &level)) {
      argv[i] = MPP_PARSED;
    }
    else if ((i+1) < argc) {
      if (((0 == strcmp(argv[i],  "-mpp_verbose")) ||
           (0 == strcmp(argv[i], "--mpp_verbose"))) &&
          (1 == sscanf(argv[i+1], "%d", &level))) {
        argv[i++] = MPP_PARSED;
        argv[i  ] = MPP_PARSED;
      }
    }
  }
  if (level >= 0) {
    mprint_set_level (level);
    mprint (0, 2, "mprint verbosity set to level %d\n", level);
  }
}

// enable debugging barriers

static
void set_debug (int argc, char *argv[])
{
  int   debug = 0;
  char *val;

  // check env. var first
  if ((val = getenv("MPP_DEBUG")) != NULL)
    debug = strtol(val, NULL, 0);  // allow user to specify decimal, octal or hex

  // then check cmd line arg
  for (int i = 1; i < argc; i++) {
    if      (1 == sscanf(argv[i], "mpp_debug=%d", &debug)) {
      argv[i] = MPP_PARSED;
    }
    else if ((i+1) < argc) {
      if (((0 == strcmp(argv[i],  "-mpp_debug")) ||
           (0 == strcmp(argv[i], "--mpp_debug"))) &&
          (1 == sscanf(argv[i+1], "%d", &debug))) {
        argv[i++] = MPP_PARSED;
        argv[i  ] = MPP_PARSED;
      }
    }
  }
  if (debug) {
    mpp_debug_ctl(debug);
  }
}

static int set_profiling(int argc, char *argv[], int actimer_detail) {
  mpp_profile_init(argv, argc);
  actimer_detail = MAX_DETAIL;
  return actimer_detail;
}

#if HAVE_BACKTRACE

#define MAX_STACK_FRAMES 256

static
void backtrace_handler(int signum) {
  if (signum != SIGUSR1 && signum != SIGUSR2)
    return;

  mpp_string *backtrace_path = mpp_string_new("backtrace");
  if (getenv("SLURM_JOB_ID") && getenv("SLURM_PROCID")) {
    mpp_string_append_printf(backtrace_path, ".%s.%s", getenv("SLURM_JOB_ID"),
                             getenv("SLURM_PROCID"));
  } else {
    mpp_string_append_printf(backtrace_path, ".%d", getpid());
  }

  int fd = open(backtrace_path->str, O_CREAT | O_WRONLY | O_APPEND,
                S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
  if (fd < 0) {
    void *stack_frames[MAX_STACK_FRAMES];
    int count = backtrace(stack_frames, MAX_STACK_FRAMES);
    backtrace_symbols_fd(stack_frames, count, fd);
    close(fd);
  } else {
    mprint(MY_PROC, 1,
           "WARNING: backtrace requested but could not open file '%s' for "
           "writing\n",
           backtrace_path->str);
  }
  mpp_string_free(backtrace_path, true);

  if (SIGUSR2 == signum) {
    sleep(1);
    abort();
  }
}

static
void set_backtrace_handler(int argc, char *argv[]) {
  const char *val;
  int install_handler = 0;
  if ((val = getenv("MPP_BACKTRACE")) != NULL)
    install_handler = atoi(val);

  for (int i = 1; i < argc; i++) {
    if (1 == sscanf(argv[i], "mpp_backtrace=%d", &install_handler)) {
      argv[i] = MPP_PARSED;
    } else if ((i + 1) < argc) {
      if (((0 == strcmp(argv[i], "-mpp_backtrace")) ||
           (0 == strcmp(argv[i], "--mpp_backtrace"))) &&
          (1 == sscanf(argv[i + 1], "%d", &install_handler))) {
        argv[i++] = MPP_PARSED;
        argv[i] = MPP_PARSED;
      }
    }
  }

  if (install_handler) {
    const struct sigaction action = {.sa_handler = backtrace_handler};
    sigaction(SIGUSR1, &action, NULL);
    sigaction(SIGUSR2, &action, NULL);
  }
}

#endif // HAVE_BACKTRACE

// move arguments that have been parsed to the end
// return length of argv not including parsed arguments

static
int cleanup_argv (int argc, char *argv[])
{
  int new_argc = 0;

  for (int i = 0; i < argc; i++)
    if (0 != strcmp(argv[i], MPP_PARSED)) {
      // copy argument
      argv[new_argc++] = argv[i];
    }

  for (int i = new_argc; i < argc; i++)
    argv[i] = "";  // pad with empty strings

  return new_argc;
}

// helper function to do mfprint to fp
static
int mprint_report (FILE *fp, const char *fmt, ...)
{
  va_list vargs;
  va_start(vargs, fmt);
  // Note: future changes to vmfprint_fcn API would affect this call:
  vmfprint_fcn(MPP_COMM_CURR, fp, MY_PROC, mprint_get_level(),
               false,  // no prefix...
               __func__,__FILE__,__LINE__,   // ...so these don't really matter
               fmt, vargs);
  va_end(vargs);
  return 0;
}

bool mpp_util_exists (void)
{
  return mpp_util_ready;
}

void mpp_exist_or_die_fcn(const char *func, const char *file, long line)
{
  if (mpp_util_exists())
    return;

  const char error[] = "ERROR: mpp routine called prior to initialization... aborting\n";
  const char info[]  = "ERROR: location in library was File %s, Func %s @ Line %ld\n";

  fprintf(stderr, error);
  fprintf(stderr, info, file, func, line);
  fprintf(stdout, error);
  fprintf(stdout, info, file, func, line);
  fflush(stdout);
  
  sleep(1);
  abort();
}

static
void stringify_cpu_set (mpp_string *str, const cpu_set_t *cpu_set)
{
  const int ncpus = sysconf(_SC_NPROCESSORS_CONF);
  char *to_hex_str[16] = {
    "0", "1", "2", "3", "4", "5", "6", "7",
    "8", "9", "a", "b", "c", "d", "e", "f" };

  for (int i = 0; i < ncpus; i+=4) {
    int nibble = 0;
    for (int j = 0; j < 4; ++j)
      nibble += CPU_ISSET(i+j, cpu_set) ? (1 << j) : 0;
    mpp_string_prepend(str, to_hex_str[nibble]);
  }
}

static void
detect_deadlock_handler (int signum)
{
  if (signum != SIGALRM) {
    printf("ERROR: unexpected signal %d in %s\n", signum, __func__);
    return;
  }

  int procid = 0;
  char *val = getenv("SLURM_PROCID");
  if (NULL != val)
    procid = strtol(val, NULL, 0);  // allow user testing with dec/oct/hex

  if (0 == procid) {
    const char msg[] =
      "ERROR: apparent deadlock/hang during init, calling _Exit(%d)\n";
    fprintf(stderr, msg, DD_ALARM_EXIT_VALUE);
    fprintf(stdout, msg, DD_ALARM_EXIT_VALUE);
    fflush(stdout);
  }

  _Exit(DD_ALARM_EXIT_VALUE);  // avoid atexit stuff (e.g. might call shmem_finalize)
}

// TODO: man page
// TODO: man page
// TODO: man page

static void
detect_deadlock_ctl(enum dd_e mode, unsigned int alarm_secs)
{
  static struct sigaction save_action = { .sa_handler = NULL };

  if (0 == alarm_secs)
    return;  // no alarm
  
  const struct sigaction new_action =
    {.sa_handler = detect_deadlock_handler};
  
  switch(mode) {
    case dd_enable:
      // install and save prior handler
      sigaction(SIGALRM, &new_action, &save_action);
      // set alarm
      alarm(alarm_secs);
      break;

    case dd_disable:
      // disable alarm
      alarm(0);
      // reinstall prior handler
      sigaction(SIGALRM, &save_action, NULL);
      break;

    default:
      printf("ERROR: bad mode %d in %s\n", mode, __func__);
  }
}

int mpp_util_init_fcn (int argc, char *argv[], mpp_threading_t *threading)
{
  int detail = ATOMIC_DETAIL;  // reasonable choices would be BASE_DETAIL or ATOMIC_DETAIL...

  {
    char *val = getenv("MPP_ACTIMER");
    if (val) {
      detail = atoi(val);
    }
    // initialize our timers
    actimer_limit_all_detail(detail);  // Note: for performance reasons, not thread-safe
    actimer_initialize(tm_n_timers, NULL);
    actimer_start(tm_main_thread_all, 0);
    actimer_start(tm_mpp_init,   0);
  }

  unsigned int dd_alarm_secs = DD_ALARM_SECS_DEFAULT;  // default
  {
    // used to insert a sleep for test this feature (0 -> disabled)
    unsigned int test_secs = 0;
    
    const char *val = NULL;
    if (NULL != (val = getenv("MPP_DD_ALARM_SECS"))) {
      if      (2 == sscanf(val, "%u,%u", &dd_alarm_secs, &test_secs))
        ;
      else if (1 == sscanf(val, "%u", &dd_alarm_secs))
        ;
      else
        printf("WARNING: trouble parsing MPP_DD_ALARM_SECS (%s)\n", val);
    }
    detect_deadlock_ctl(dd_enable, dd_alarm_secs);
    if (test_secs > 0) {
      printf("INFO: dd_alarm_secs is %u  test_secs is %u\n", dd_alarm_secs, test_secs);
      fflush(stdout);
      sleep(test_secs);
    }
  }

  // first deal with threading/locks
  if (NULL == threading) {
    // default to non-thread-safe
    threading = mpp_init_null(0);
  }

  // save level and pointers to the lock fcns
  // [Note: it's still possible thread-safety is off...]
  mpp_threading = *threading;

  if (true == mpp_threading.safe) {
    // TODO: should we check that all fcns are non-NULL?
    if (NULL == mpp_threading.create_lock) {
      printf("create_lock not available!\n");
      mpp_exit(2);
    }

    // create the locks we'll need
    for (int i = 0; i < MPP_LOCK_NUM; i++) {
      void *m;

      m = mpp_threading.create_lock();
      if (NULL == m) {
        printf("create_lock failed!\n");
        mpp_exit(2);
      }
      mpp_mutex_arr[i] = m;
    }
  }

  // in the SLURM case, in case comms init is slow, we print a line of output now
  {
    bool  quiet  = false;
    char *val    = NULL;
    int   ntasks = 1;
    int   procid = 0;

    val = getenv("MPP_INIT_QUIET");  // defeat if set and non-zero
    if (NULL != val)
      quiet = atoi(val) ? true : false;

    val = getenv("SLURM_NTASKS");
    if (NULL != val)
      ntasks = strtol(val, NULL, 0);  // allow user testing with dec/oct/hex

    val = getenv("SLURM_PROCID");
    if (NULL != val)
      procid = strtol(val, NULL, 0);  // allow user testing with dec/oct/hex

    if (!quiet && ntasks > 1 && 0 == procid) {  // only PE0 and only if #PES > 1
      time_t t;
      char date[25];
      memset(date, 0, sizeof(date));

      time(&t);
      strftime(date, sizeof(date), "%F %TZ", gmtime(&t));  // ISO 8601 format
      printf("pre- comms_init with %d PEs @ %s\n", ntasks, date);
      fflush(stdout);
    }
  }

#if HAVE_SCHED_H
  // Capture the process's affinity mask before comms initialization
  cpu_set_t mask_pre, mask_post;
  CPU_ZERO(&mask_pre);
  CPU_ZERO(&mask_post);
  sched_getaffinity(0, sizeof(mask_pre), &mask_pre);
#endif

  // now handle initialization of comms
  bool comms_init      = false;
  int  level_requested = mpp_threading.level;
  int  level_provided  = -1;

  // start working here on the multi-threaded (or otherwise) initialization

#if  MPP_USE_SHMEM
  // First do any necessary shmem initialization

#if SHMEM_VERSION >= SHMEM_SPEC(1,4)

  if (true == mpp_threading.safe) {
    switch (level_requested) {
      case MPP_THREAD_SINGLE:      level_requested = SHMEM_THREAD_SINGLE;      break;
      case MPP_THREAD_FUNNELED:    level_requested = SHMEM_THREAD_FUNNELED;    break;
      case MPP_THREAD_SERIALIZED:  level_requested = SHMEM_THREAD_SERIALIZED;  break;
      case MPP_THREAD_MULTIPLE:    level_requested = SHMEM_THREAD_MULTIPLE;    break;
      case MPP_THREAD_DEFAULT:     // we are defaulting to MULTIPLE for Shmem...
      default:                     level_requested = SHMEM_THREAD_MULTIPLE;    break;
    }
    if (! comms_init) {
      int err = shmem_init_thread(level_requested, &level_provided);
      if (err) {
        printf("mpp_util_init failed. Try rerunning with resource scheduler (srun, condor_submit, etc.).\n");
        mpp_exit(1);
        abort();
      }
      comms_init = true;
    }
  }

  if (! comms_init) {
    shmem_init();
    comms_init = true;
  }

#elif SHMEM_VERSION >= SHMEM_SPEC(1,2)

#if HAVE_SHMEM_INIT_THREAD_STD && HAVE_SHMEM_INIT_THREAD_CRAY
#error "Misconfigured! Found multiple prototypes for `shmem_init_thread`. Contact author."
#endif

#if defined(HAVE_SHMEM_THREAD_MULTIPLE) && HAVE_SHMEM_THREAD_MULTIPLE && \
  !(defined(HAVE_SHMEMX_THREAD_MULTIPLE) && HAVE_SHMEMX_THREAD_MULTIPLE)
#define SHMEMX_THREAD_SINGLE     SHMEM_THREAD_SINGLE
#define SHMEMX_THREAD_FUNNELED   SHMEM_THREAD_FUNNELED
#define SHMEMX_THREAD_SERIALIZED SHMEM_THREAD_SERIALIZED
#define SHMEMX_THREAD_MULTIPLE   SHMEM_THREAD_MULTIPLE
#endif

  if (true == mpp_threading.safe) {
#if   HAVE_SHMEM_INIT_THREAD || HAVE_SHMEMX_INIT_THREAD
    switch (level_requested) {
      case MPP_THREAD_SINGLE:      level_requested = SHMEMX_THREAD_SINGLE;      break;
      case MPP_THREAD_FUNNELED:    level_requested = SHMEMX_THREAD_FUNNELED;    break;
      case MPP_THREAD_SERIALIZED:  level_requested = SHMEMX_THREAD_SERIALIZED;  break;
      case MPP_THREAD_MULTIPLE:    level_requested = SHMEMX_THREAD_MULTIPLE;    break;
      case MPP_THREAD_DEFAULT:     // we are defaulting to MULTIPLE for Shmem...
      default:                     level_requested = SHMEMX_THREAD_MULTIPLE;    break;
    }
    if (! comms_init) {
#   if HAVE_SHMEMX_INIT_THREAD_SOS // Sandia OpenSHMEM
      shmemx_init_thread(level_requested, &level_provided);
#   elif HAVE_SHMEMX_INIT_THREAD_CRAY // Cray SHMEM, new-style extension
      level_provided = shmemx_init_thread(level_requested);
#   elif HAVE_SHMEM_INIT_THREAD_CRAY // Cray SHMEM, old-style extension
      level_provided = shmem_init_thread(level_requested);
#   endif
      comms_init = true;
    }
#  endif
  }

  if (! comms_init) {
    shmem_init();
    comms_init = true;
  }

#endif /* OpenSHMEM */

#elif defined(MPP_USE_MPI)
  // MPI initialization

  if (true == mpp_threading.safe) {
    switch (level_requested) {
      case MPP_THREAD_SINGLE:      level_requested = MPI_THREAD_SINGLE;      break;
      case MPP_THREAD_FUNNELED:    level_requested = MPI_THREAD_FUNNELED;    break;
      case MPP_THREAD_SERIALIZED:  level_requested = MPI_THREAD_SERIALIZED;  break;
      case MPP_THREAD_MULTIPLE:    level_requested = MPI_THREAD_MULTIPLE;    break;
      case MPP_THREAD_DEFAULT:     // we are defaulting to SERIALIZED for MPI
      default:                     level_requested = MPI_THREAD_SERIALIZED;  break;
    }
    if (! comms_init) {
      MPI_Init_thread(&argc, &argv, level_requested, &level_provided);
      comms_init = true;
    }
  }

  if (! comms_init) {
    MPI_Init(&argc, &argv);
    comms_init = true;
  }

#else  // single node
  // nothing to do...
  comms_init = true;  // a no-op

#endif  // End: intra-node models (SHMEM, MPI, none)

  if (! comms_init) {
    printf("fatal ERROR-- comms_init is false!\n");
    mpp_exit(1);
    abort();  // in case mpp_exit has a problem in this state...
  }

  // try to synch wall()
  // ideally this is the first call to wall() in the code and it must appear after a barrier
  // Note: mpp_init_world() not yet called, so we have to use raw barriers:
#if   defined(MPP_USE_SHMEM)
  shmem_barrier_all();
  shmem_barrier_all();
#elif defined(MPP_USE_MPI)
  (void)MPI_Barrier(MPI_COMM_WORLD);
  (void)MPI_Barrier(MPI_COMM_WORLD);
#endif
  wall();

  // remember level of thread safety so user apps can query it...
  if (level_provided < 0)
    level_provided = MPP_THREAD_SERIALIZED;
  mpp_thread_level_ctl(level_provided);

  mpp_init_world(argc, argv);     // called once by runtime

  // mark PE as ready, meaning mpp_util_exists() now returns true
  // [mprint uses this to avoid a common bad case...]
  mpp_util_ready = true;

  // initialize mprint
  mprint_set_fp(stdout);  // default fp

  set_verbosity(argc, argv);
  set_debug(argc, argv);
#if HAVE_BACKTRACE
  set_backtrace_handler(argc, argv);
#endif

  // report various stuff about the run env. to stdout
  // (e.g. versions, date, node list, symm. heap, etc.)
  if (0 == MY_PROC) {
    FILE *fp = stdout;
    mpp_report_env(mprint_report, fp, MY_PROC, MPP_UTIL_STRING);
    mprint_report(fp, "\n");
    fflush(fp);
  }

#if HAVE_SCHED_H
  // Capture the process's affinity mask after comms initialization;
  // we warn if changed later (after mprint is initialized)
  sched_getaffinity(0, sizeof(mask_post), &mask_post);
#endif

  // called once by runtime
  mpp_init_events();

  {
    // setup symmetric scratch space for the library
    ssize_t min_scratch_bytes = 0;

#if MPP_USE_SHMEM
    // we need some minimum for Shmem reductions (assume 16 byte items)
    min_scratch_bytes = MAX(min_scratch_bytes, 16*SHMEM_REDUCE_MIN_WRKDATA_SIZE);
#endif

    // we also need control structures in some cases (e.g. buffered) for at least one long per PE
    //    (PROCS + 512) is just to give us a bit extra...
    min_scratch_bytes  = MAX(min_scratch_bytes, (PROCS + 512) * sizeof(long));

    ssize_t s = mpp_scratch_init(min_scratch_bytes);
    if (s > 0)  mprint(0, 1, "allocated %zd bytes of (library private) scratch\n", s);
    else        mprint(0, 0, "WARNING: failed to allocate (library private) scratch\n");
  }

  {
    char *val = getenv("MPP_PRINT");

    // set a default mprint format
    if (NULL == val)
      val = "2";

    if      (0 == strlen(val)) {
      mprint_set_format("");    // no prefix
    }
    else if (1 == strlen(val)) {
      if      (strcmp(val, "0") == 0) {
        mprint_set_format("");  // no prefix
      }
      else if (strcmp(val, "1") == 0) {
        if (mpp_threading.safe)  mprint_set_format("%T%A %3D: ");      // usual default
        else                     mprint_set_format("%T%A: ");
      }
      else if (strcmp(val, "2") == 0) {
        if (mpp_threading.safe)  mprint_set_format("%T%A %3D: %s> ");  // my default
        else                     mprint_set_format("%T%A: %s> ");
      }
      else if (strcmp(val, "3") == 0) {
        if (mpp_threading.safe)  mprint_set_format("%T%A %3D: %F %s %L> ");  // add file, line
        else                     mprint_set_format("%T%A: %F %s %L> ");
      }
      else if (strcmp(val, "4") == 0) {
        if (mpp_threading.safe)  mprint_set_format("%T%H %A %3D: %F %s %L> ");  // add host, file, line
        else                     mprint_set_format("%T%H %A: %F %s %L> ");
      }
      else if (strcmp(val, "5") == 0) {
        if (mpp_threading.safe)  mprint_set_format("%T%A %R %C %P %3D: %s> ");  // add comm
        else                     mprint_set_format("%T%A %R %C %P: %s> ");
      }
      else if (strcmp(val, "6") == 0) {
        if (mpp_threading.safe)  mprint_set_format("%T%A %R %C %P %3D: %F %s %L> ");  // add comm, file, line
        else                     mprint_set_format("%T%A %R %C %P: %F %s %L> ");
      }
      else if (strcmp(val, "7") == 0) {
        if (mpp_threading.safe)  mprint_set_format("%T%H %A %R %C %P %3D: %F %s %L> ");  // add host, comm, file, line
        else                     mprint_set_format("%T%H %A %R %C %P: %F %s %L> ");
      }
      else {
        // just use directly
        mprint_set_format(val);
      }
    }
    else {
      // just use directly
      mprint_set_format(val);
    }
  }

  {
    char *val = getenv("MPP_FTIME");

    // if set we'll optionally add a timestamp to each print
    if (val) {
      if      (0 == strlen(val))
        mprint_set_ftime(NULL);         // no timestamp
      else if (NULL != strchr(val, '%'))
        mprint_set_ftime (val);           // use the format if it contains '%' chars
      else if (0 == strncmp(val, "0", 1))
        mprint_set_ftime(NULL);         // no timestamp
      else if (0 ==strncmp(val, "1", 1))
        mprint_set_ftime("%d-%b %T ");  // default format
    }
  }

  {
    char *val = getenv("MPP_PRINT_ALL");
    if (NULL == val)
      val = "%T%32E %U: %s> ";  // default

    // allow user to change format for mprint_all
    mprint_prefix_ctl(MPRINT_SET, PREFIX_ALL, val, 0, need_lock);
  }

  if (mpp_threading.safe) {
    level_provided = mpp_thread_get_level();
    mprint(0, (level_provided > 0 || level_requested > 0) ? 0 : 1,
           "threading details-- requested %d  provided %d%s\n", level_requested, level_provided,
           (level_provided < level_requested) ? " (WARNING)" : "");
  }

  // if possible call helper function for worker initialization of timers and comms
  if (mpp_threading.safe && NULL != mpp_threading.worker_ctl) {
    mprint(0, 1, "calling function for initialization of workers\n");
    int ret = mpp_threading.worker_ctl(mpp_threading.worker_init);
    if (ret) {
      mprint(MY_PROC, 0, "ERROR: init of workers failed with value %d\n", ret);
      mpp_exit(1);
    }
  }

#if HAVE_SCHED_H
  // Warn here if the process's affinity mask changed due to comms
  // initialization
  if (!CPU_EQUAL(&mask_pre, &mask_post)) {
    mpp_string *str_pre  = mpp_string_new("");
    mpp_string *str_post = mpp_string_new("");

    stringify_cpu_set(str_pre,  &mask_pre);
    stringify_cpu_set(str_post, &mask_post);

    mprint_all(0, "WARNING: Process affinity changed (was 0x%s, now 0x%s)\n",
               str_pre->str, str_post->str);
    mpp_string_free(str_pre,  true);
    mpp_string_free(str_post, true);
  }
#endif

  // perform warmup on interconnect (can help on some machines)
  mpp_do_warmup();
  mpp_barrier(1);

  // optionally enable profiling;  we will set max detail if profiling is on
  detail = set_profiling(argc, argv, detail);
  actimer_limit_all_detail(detail);  // Note: for performance reasons, not thread-safe

  { // confirm detail
    int ret = actimer_limit_all_detail(-1);  // Note: for performance reasons, not thread-safe

    if (ret != detail)
      mprint(MY_PROC, 0, "ERROR in actimer: requested detail %d, got %d\n",
              detail, ret);
  }
  { // optionally 'fuzz' our barriers (random delays over PEs)
    char *val = getenv("MPP_BARRIER_FUZZ");
    if (val) {
      // format is: [mode:][usecs[,wait_prob[,seed]]]
      int     mode      = 0;
      double  usec      = -1.0;
      double  prob      = -1.0;
      bool    have_seed = false;
      ulong   seed      = 0;

      int tmp = -1, n = -1;
      if (1 == sscanf(val, "%d:%n", &tmp, &n) && n > 0) {
        mode = tmp;
        val += n;
      }
      char *str = NULL;
      if      (3 == sscanf(val, "%lf,%lf,%ms", &usec, &prob, &str)) {
        seed = strtoul(str, NULL, 0);
        have_seed = true;
      }
      else if (2 == sscanf(val, "%lf,%lf",     &usec, &prob))
        ;
      else if (1 == sscanf(val, "%lf",         &usec))
        ;
      free(str);
      str = NULL;

      if (!have_seed) {
        if (NULL != (val = getenv("SLURM_JOB_ID")))
          seed = strtoul(val, NULL, 0);
        else
          seed = mpp_get_seed(); // Note: not the same on all PEs !!
        have_seed = true;
      }

      if (0 == mpp_barrier_fuzz_init(mode, usec, prob, seed))
        mpp_barrier_fuzz_start();
      else
        mprint(MY_PROC, 0, "ERROR: failed to initialize fuzzing barriers\n");
    }
  }

  // move arguments that have been parsed to the end
  // return length of argv not including parsed arguments
  argc = cleanup_argv(argc, argv);

  detect_deadlock_ctl(dd_disable, dd_alarm_secs);

  actimer_stop(tm_mpp_init, 0, 0);

  return argc;
}

// this is only to be called if you have finished all work
// or have encountered a eureka condition
// returns 0 or 99 (latter indicates a local eureka)
int mpp_util_fin (void)
{
  int ret = 0;  // normal exit

  // check locally for a eureka on last job:
  if (mpp_local_last_job_eureka_get())
    ret = 99;  // eureka exit

  // make sure we are using world
  mpp_comm_push(MPP_COMM_WORLD, true);

  // wait for all PEs
  mpp_barrier(1);

  // stop profiling (if enabled)
  mpp_profile_fin();

  // if possible call helper function for worker finalization of timers and comms
  if (mpp_threading.safe && NULL != mpp_threading.worker_ctl) {
    mprint(0, 1, "calling function for finalization of workers\n");
    mpp_threading.worker_ctl(mpp_threading.worker_fin);
  }

  actimer_stop(tm_main_thread_all, 0, 0);

  // print out timing info, including full summary (and reset)
  mpp_util_summarize(true);

  mprint_set_format(MPP_UTIL_STRING);
  int in_use = mpp_comm_num_in_use();
  if (0 == in_use) {
    mprint(0, 0,
           "WARNING: in-use communicators at fin/end is %d - did you destroy MPP_COMM_WORLD?\n",
           in_use);
  }
  else if (in_use > 1) {
    mprint(0, 0,
           "WARNING: in-use communicators at fin/end is %d - possible leak\n",
           in_use);
  }
  mprint(0, 0, "\n");
  {
    time_t t;
    char date[25];
    memset(date, 0, sizeof(date));

    time(&t);
    strftime(date, sizeof(date), "%F %TZ", gmtime(&t));  // ISO 8601 format
    mprint(0, 0, "finished @ %s\n", date);
  }

  // TODO:
  // be sure to write final checkpoint

  // get rid of scratch (if any)
  mpp_scratch_destroy();

  // no comms after this point
  mpp_barrier(1);

#if MPP_USE_SHMEM && (SHMEM_VERSION >= SHMEM_SPEC(1,2))
  shmem_finalize();

#elif MPP_USE_MPI
  MPI_Finalize();

#else // none
  // TODO: anything special here?

#endif  // End: intra-node models (SHMEM, MPI, none)

  // free mprint allocations (mpp_string)
  // Note: this must occur before destruction of locks
  mprint_release();

  // destroy our locks (if any)
  if (NULL != mpp_threading.destroy_lock) {
    for (int i = 0; i < MPP_LOCK_NUM; i++)
      mpp_threading.destroy_lock(mpp_mutex_arr[i]);
    //printf("locks destroyed\n");
  }

  actimer_release();  // clean up most actimer allocations

  mpp_util_ready = false;

  return ret;
}

// exits depending on return value from _fin (0 or 99==eureka)

void mpp_util_end (void)
{
  int ret = mpp_util_fin();
  actimer_cleanup();
  exit(ret);
}

void mpp_exit (int status)
{
  mpp_exit2(status, -1);
}

void mpp_exit2 (int status, long nsec)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)
  
  if (0 != status) {
    char *val = getenv("MPP_ABORT");
    if (NULL != val && 0 != atoi(val)) {
      //printf("calling abort (status was %d)\n", status);
      abort();
    }
  }

#if MPP_MIMD
  if (nsec < 0)
    nsec = 50.0e6;  // default sleep is 50 msec
  
  // nanosleep is only applied in parallel case
  mpp_nanosleep(nsec);

#if MPP_USE_MPI
  // TODO: could just terminate the active communicator, but implementation
  //       will probably kill all anyway
  mprint(MY_PROC, 2, "calling MPI_Abort(%d)\n", status);
  MPI_Abort(MPI_COMM_WORLD, status);
#endif

#if MPP_USE_SHMEM && (SHMEM_VERSION >= SHMEM_SPEC(1,2))
  mprint(MY_PROC, 2, "calling shmem_global_exit(%d)\n", status);
  shmem_global_exit(status);
#endif

#if HAVE_GLOBALEXIT
  mprint(MY_PROC, 2, "calling globalexit(%d)\n", status);
  globalexit(status);
#endif

  mprint(MY_PROC, 0, "WARNING: fallback option of raise(3) - contact developer\n");
  setrlimit(RLIMIT_CORE, &(struct rlimit){ .rlim_cur = 0, .rlim_max = 0});
  raise(3);

  mprint(MY_PROC, 0, "WARNING: fallback option of calling abort() to exit - contact developer\n");
  abort();

#endif  // End: MPP_MIMD

  mprint(MY_PROC, 2, "calling exit(%d)\n", status);
  exit(status);
}

void mpp_do_warmup (void)
{
#if MPP_MIMD
  mprint(0, 0, "starting warm-up...\n");

  mpp_barrier(1);
  mpp_barrier(1);
  double t = wall();  // this may sync clocks, so done after barriers
  mpp_barrier(1);

  mpp_node_t nd = mpp_node_query(MPP_NODE_CREATE_LIST);

#if   MPP_USE_SHMEM
  // let's have each node do ~32k node-local atomics and ~32k (likely remote) atomics
  {
    // indpendent random, per rank:
    xors_t rd = xors_init(PROCS, MY_PROC);
    long todo = MAX(1, (1L<<15)/nd.pe_count);

    // arrange for x[0] and y[0] to live in different cache lines:
    static long x[16];
    static long y[16];

    // node-local updates:
    for (long i = 0; i < todo; ++i) {
      int idx = xorspp(&rd) % nd.pe_count;
      mpp_long_fadd(&x[0], 1, nd.list[idx]);
    }
    
    // remote updates:
    for (long i = 0; i < todo; ++i) {
      int idx = xorspp(&rd) % PROCS;
      mpp_long_fadd(&y[0], 1, idx);
    }
  }

#elif MPP_USE_MPI
  for (int iter = 0; iter < 3; iter++) {
    // reductions
    mpp_accum_long(MY_PROC);
  }

#endif

  // look for drift in wall (clock_gettime) and gtod (gettimeofday)
  mpp_barrier(1);
  double now  = wall();
  double diff = mpp_max_double(now) - mpp_min_double(now);
  if      (diff < 0.)
    mprint(0, 0, "ERROR: diff (%f) is negative\n", diff);
  else if (diff > 5.0)
    mprint(0, 0, "WARNING: clock drift (wall) of %.4f secs detected\n", diff);
  else
    mprint(0, 2, "INFO: max clock drift (wall) is %.4f secs\n", diff);

  mpp_barrier(1);
  now  = gtod();
  diff = mpp_max_double(now) - mpp_min_double(now);
  if      (diff < 0.)
    mprint(0, 0, "ERROR: diff (%f) is negative\n", diff);
  else if (diff > 5.0)
    mprint(0, 0, "WARNING: clock drift (gtod) of %.4f secs detected... please notify admins\n", diff);
  else
    mprint(0, 2, "INFO: max clock drift (gtod) is %.4f secs\n", diff);

  mpp_barrier(1);
  t = wall() - t;
  mprint(0, 0, "warm-up complete... %9.6f secs\n", t);

  // cleanup
  free(nd.list);

#endif  // End: MPP_MIMD
}

