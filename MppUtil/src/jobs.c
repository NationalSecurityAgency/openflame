#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define MIN_LB_CPUSEC          50.0e-3  // 50ms -> minimum load-balancing quantum
#define MAX_GROW               64.      // max growth factor for new chunk over prior one
#define GROW_HISTORY_THRESH    3        // I want at least three buckets of info before allowing for chunk growth
#define MAX_SHRINK             256.     // max reduction factor for new chunk over prior one
#define ENQUEUE_X_SEC_THRESH   1.0      // enqueue * seconds before we finalize a bin

// regular debugging:
#define DEBUG   5   // debug verbosity, 0=max

// expensive debugging, which we normally want to fully suppress:
#define DEBUG2 -1   // if >=0, do mprint at verbosity==DEBUG


// private functions
static void  update_job_history (mpp_job_t *job, double now);
static ulong compute_chunk_size (mpp_job_t *job, ulong min_chunk_request,
                                 ulong max_chunk_request, const double now);
static int   get_global_work    (mpp_job_t *job, ulong new_chunk_size);
static double default_lb_cpusec (int lb_procs);
static int   block_loop         (ulong *my_start, ulong *my_stop, ulong start,
                                 ulong increment, ulong stop, ulong my_idx, ulong tot);

// mpp_job_init MUST be called by one thread using a shared mpp_job_t
//   then any thread can call mpp_job_next()
//   if dynamic then the job_t must be symmetric

int mpp_job_init (mpp_job_t *job, ulong start, ulong increment, ulong stop,
                  mpp_job_schedule sch, mpp_job_checkpoint check)
{
  int ret=0;
  
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  mpp_barrier(1);  // protect in-progress/prior job

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p %lu %lu %lu", job, start, increment, stop);
  }
  
  mpp_lock(MPP_LOCK_JOB);
  
  if (NULL == job) {
    mprint(0, 0, "ERROR: NULL job\n");
    ret = -1;
    goto DONE;
  }
  
  if (increment < 1) {
    mprint(0, 0, "ERROR: bad increment (%lu)\n", increment);
    ret = -2;
    goto DONE;
  }
  
  if (start >= stop) {
    mprint(0, 0, "ERROR: bad interval [%lu, %lu)\n", start, stop);
    ret = -3;
    goto DONE;
  }

  if (MPP_JOB_MARATHON_MODE == sch.mode) {
    ulong new_start=0, new_stop=0, m_count=0, m_id=0;
    int warn=0;

    char *str_m_count = getenv("MARATHON_UNIT_COUNT");
    char *str_m_id    = getenv("MARATHON_UNIT_ID"   );

    if (NULL == str_m_count || NULL == str_m_id) {
      warn = 1;
      goto SKIP_MARATHON;
    }

    // allow dec/oct/hex
    m_count = strtoul(str_m_count, NULL, 0);
    m_id    = strtoul(str_m_id,    NULL, 0);

    if (block_loop(&new_start, &new_stop, start, increment, stop, m_id, m_count)) {
      warn = 2;
      goto SKIP_MARATHON;
    }

    mprint(0, DEBUG, "new_start %lu  new_stop %lu\n", new_start, new_stop);
    // revise start and stop
    start = new_start;
    stop  = new_stop;
    // switch to default mode
    sch   = MPP_JOB_DEFAULT();

  SKIP_MARATHON:
    if (warn) {
      mprint(0, -1, "WARNING: bad marathon setup(%d)\n", warn);
      // instead use default mode
      sch = MPP_JOB_DEFAULT();
    }
  }

  if (MPP_JOB_DEFAULT_MODE == sch.mode) {
    if      (mpp_mimd())
      sch = MPP_JOB_BALANCE_CPUSEC(0.);  // default for parallel
    else if (1 == PROCS)
      sch = MPP_JOB_BALANCE_CPUSEC(0.);  // also used for uniprocessor (allows for checkpointing)
    else
      sch = MPP_JOB_BLOCKED();           // default for non-parallel with PROCS>1 (static assignment)

    // hack for MPI case
#if MPP_USE_MPI
    if (PROCS >= 2)
      // dynamic distribution not available, fall back to blocked
      sch = MPP_JOB_BLOCKED();
#endif
  }
  
#if MPP_USE_SHMEM
  if (MPP_JOB_BALANCE_MODE == sch.mode) {
    // confirm that job is symmetric (required for OpenShmem)
    long nerr=0, p = (long)job;
    
    if (p != mpp_max_long(p))
      nerr = 1;
    nerr = mpp_accum_long(nerr);
    if (nerr > 0) {
      mprint(0, 0, "ERROR: mpp_job_t must be symmetric (static or shmalloc/mpp_alloc)\n");
      ret = -4;
      goto DONE;
    }
  }
#endif

  // zeroize
  memset(job, 0, sizeof(*job));
  
  // store overall values for this job
  job->global_next = start;
  job->global_stop = stop;
  job->increment   = increment;
  // init local work to none
  // Note: checkpoint depends on using MPP_JOB_NONE (i.e. no work yet)
  job->chunk_start = MPP_JOB_NONE;
  job->chunk_next  = MPP_JOB_NONE;
  job->chunk_stop  = MPP_JOB_NONE;

  // zeroize job history
  for (int i = 0; i < MPP_JOB_HISTORY_SIZE; i++) {
    job->work_arr[i] = 0;
    job->wall_arr[i] = 0.;
  }
  job->history_idx = 0;
  // The effect of setting last_chunk_size here is that it will become the
  // size of the initial chunks.  Here we imagine that a an initial chunk
  // of size 2^-10 times the expected work per PE is reasonable.
  job->last_chunk_size = MAX(1, (((stop - start) / increment) / (PROCS * 1024)));
  // but on principle we limit ourselves to initial chunks that aren't staggeringly large
  job->last_chunk_size = MIN(job->last_chunk_size, 131072);

  job->is_finished = false;

  if (NULL == check.path)  check.path = getenv("MPP_CHECKPOINT");  // allow for env. var.
  if (NULL == check.path)  check.path = "";  // make sure it's at least an empty string

  mpp_barrier(1);

  // open first job history bin
  job->wall_arr[0] = wall();

  switch (sch.mode) {
    case MPP_JOB_CYCLIC_MODE:
    
      job->main_pe = MY_PROC;  // everthing is local
    
      job->chunk_start = start + MY_PROC * increment;
      job->chunk_next  = job->chunk_start;
      job->chunk_stop  = stop;
      // modify increment
      job->increment   = PROCS * increment;

      // all work is now assigned, no global work remains
      job->global_next = job->global_stop;

      if (strlen(check.path) > 0)
        // static so can't checkpoint
        mprint(0, 0, "WARNING: checkpointing not available\n");
    
      break;  // End: MPP_JOB_CYCLIC_MODE
    
    case MPP_JOB_BLOCKED_MODE:
    
      job->main_pe = MY_PROC;  // everthing is local

      // split loop specified by i=start; i<stop, i+=increment
      // split into PROCS pieces, this piece indexed by MY_PROC
      block_loop(&job->chunk_start, &job->chunk_stop, start, increment, stop, MY_PROC, PROCS);

      // start at the beginning of this chunk
      job->chunk_next = job->chunk_start;
    
      // all work is now assigned, no global work remains
      job->global_next = job->global_stop;
    
      if (strlen(check.path) > 0)
        // static so can't checkpoint
        mprint(0, 0, "WARNING: checkpointing not available\n");
    
      break;  // End: MPP_JOB_BLOCKED_MODE
    
    case MPP_JOB_BALANCE_MODE:
    
      if      (1 == PROCS) {
        job->main_pe = MY_PROC;  // just work locally (allows for checkpointing, for instance)
      }
      else if (0 == mpp_mimd()) {
        mprint(0, 0, "ERROR: balance mode not available with 0==mpp_mimd()\n");
        ret = -5;
        goto DONE;
      }
      else {
        job->main_pe = PROCS/2;  // use guy in the middle  
      }

      job->lb_cpusec       = sch.cpusec;
      job->lb_min_chunk    = sch.min_chunk;
      job->lb_max_chunk    = sch.max_chunk;
      job->last_chunk_size = (sch.chunk0 > 0) ? sch.chunk0 : job->last_chunk_size;

      if (job->lb_cpusec <= 0) {
        job->lb_cpusec = default_lb_cpusec(PROCS);
        mprint(0, 2, "using default load-balancing quantum of %.2f cpusec\n", job->lb_cpusec);
      }

      if (0 < job->lb_min_chunk) {
        mprint(0, 2, "bounding chunks below by %lu\n", job->lb_min_chunk);
      }
      if (0 < job->lb_max_chunk && job->lb_min_chunk <= job->lb_max_chunk) {
        mprint(0, 2, "bounding chunks above by %lu\n", job->lb_max_chunk);
      }
  
      if (job->lb_cpusec > 0 && job->lb_cpusec < MIN_LB_CPUSEC) {
        job->lb_cpusec = MIN_LB_CPUSEC;
        mprint(0, 2, "enforcing minimum load-balancing quantum of %.2f cpusec\n", job->lb_cpusec);
      }

      // look for existing checkpoint file... modify global_next if found
      // also setup for checkpointing during the job
      int check_ret = mpp_checkpoint_init(job, check);
      if (check_ret) {
        mprint(0, 0, "ERROR: mpp_checkpoint_init failed (%d) - no jobs will be run\n", check_ret);
        ret = -6;
        goto DONE;
      }
    
      break;  // End: MPP_JOB_BALANCE_MODE
    
    default:
      mprint(0, 0, "ERROR: invalid mode (%d)\n", sch.mode);
      ret = -7;
      goto DONE;
  }
  
  // initialize eureka for this set of jobs
  mpp_clear_event(&(job->eureka));
  
  // set eureka for upcoming job to false (used by mpp_util_end)
  mpp_local_last_job_eureka_set(false);
  
  // TODO: maybe add some profiling/timing info
  //

  {
    int who = 0;
    if (! mpp_mimd())  who = MY_PROC;
    mprint(who, DEBUG, "g_next  %8lu  g_stop %8lu  main %4ld\n", 
            job->global_next, job->global_stop, mpp_rel_to_abs_proc(MPP_COMM_CURR, job->main_pe));
    mprint(who, DEBUG, "c_start %8lu  c_stop %8lu  incr %lu\n",
            job->chunk_start, job->chunk_stop, job->increment);
  }
  
 DONE:
  mpp_unlock(MPP_LOCK_JOB);
  mpp_barrier(1);
  
  return ret;
}

// an optional call which primarily deals with the checkpointing case
// it is a collective routine
int mpp_job_fin (mpp_job_t *job)
{
  // must wait for all PEs to enter this routine
  mpp_barrier(1);
  
  mpp_try_checkpoint(job, true);  // true -> finalize the job

  // PEs cannot proceed until checkpoint is complete!
  mpp_barrier(1);

  return 0;
}

// we require the user to specify thread-saftey

ulong mpp_job_next_fcn (mpp_job_t *job, bool thread_safe, bool assign_entire_chunk,
                        ulong min_chunk_request, ulong max_chunk_request)
{
  ulong next=MPP_JOB_NONE;
  ulong new_chunk_size;   // our new chunk size 
  bool  have_lock   = false;
  bool  save_sample = false;

  actimer_start(tm_job, BASE_DETAIL);
  mpp_profile_t sample = mpp_profile_new();

  if (thread_safe) {
    mpp_lock(MPP_LOCK_JOB);
    have_lock = true;
  }

  if (job->chunk_next < job->chunk_stop)
    goto NEXT_LOCAL_JOB;

  // only save samples in this expensive case
  save_sample = true;

  // update timing / job performance info
  double now = wall();
  update_job_history(job, now);

  // update checkpoint file if it's time
  mpp_try_checkpoint(job, false);  // false -> not finalizing job

  // check for eureka
  if (mpp_test_event(&(job->eureka))) {
    next = MPP_JOB_NONE;
    goto DONE;
  }

  // compute chunk size for next set of jobs
  new_chunk_size = compute_chunk_size(job, min_chunk_request, max_chunk_request, now);
  // save our last chunk size
  job->last_chunk_size = new_chunk_size;

  // try to get work from global queue (via atomic add to main_pe)
  get_global_work(job, new_chunk_size);

 NEXT_LOCAL_JOB:
  // !!! NOTE: make sure this stays in-sync with inline versions !!!
  if (job->chunk_next < job->chunk_stop) {
    if (assign_entire_chunk) {
      // update enqueue history
      job->work_arr[job->history_idx] +=
        (job->chunk_stop - job->chunk_next + job->increment-1) / job->increment;
      // mpp_job_next_chunk case:
      next = job->chunk_next;
      // whole chunk is assigned:
      job->chunk_next = job->chunk_stop;
    }
    else {
      // update enqueue history
      job->work_arr[job->history_idx] += 1;
      // mpp_job_next case:
      next = job->chunk_next;
      // just one job:
      job->chunk_next += job->increment;
    }
  }

 DONE:
  if (have_lock) {
    mpp_unlock(MPP_LOCK_JOB);
    have_lock = false;
  }

  if (save_sample) {
    // TODO: do we need different samples for assign_entire_chunk case ??
    mpp_profile_stop(&sample, PROF_OP_JOB_NEXT, -1, next);
  }
  actimer_stop(tm_job, BASE_DETAIL, 1);

  return next;
}

void mpp_job_history_set(mpp_job_t *job, ulong work_count, double work_secs)
{
  if (work_count > 0 && work_secs > 0.) {
    double rate = work_count / work_secs;

    mpp_lock(MPP_LOCK_JOB);
  
    // zeroize job history
    for (int i = 0; i < MPP_JOB_HISTORY_SIZE; i++) {
      job->work_arr[i] = 0;
      job->wall_arr[i] = 0.;
    }
    job->history_idx = 0;

    // set last_chunk_size to be our desired chunk size
    job->last_chunk_size = MAX(rate * job->lb_cpusec, 1);

    // open first job history bin
    job->wall_arr[0] = wall();

    mprint(0, DEBUG,
            "reset job history table\n"
            "set chunk size %lu based on rate %e\n",
            job->last_chunk_size, rate);
    
    mpp_unlock(MPP_LOCK_JOB);
  }
}

// here we just check if it's time to open a new bin, possibly overwriting an old one

static
void update_job_history (mpp_job_t *job, double now)
{
  int idx = job->history_idx;

  if (idx < 0 || idx >= MPP_JOB_HISTORY_SIZE)
    idx = 0;  // for safety

  double elapsed = now - job->wall_arr[idx];

  // we require a certain amount of information to accumulate before closing a bin
  // here it is one enqueue second
  if ((job->work_arr[idx] * elapsed) < ENQUEUE_X_SEC_THRESH)
    return;

  if (DEBUG2 >= 0)
    mprint(0, DEBUG2, "closing bin %2d work %11lu time %9.3e\n", idx, job->work_arr[idx], elapsed);
  
  // make a new bin
  idx = (idx + 1) % MPP_JOB_HISTORY_SIZE;
  job->history_idx = idx;
  // initialize it
  job->work_arr[idx] = 0;
  job->wall_arr[idx] = now;
}

static
ulong compute_chunk_size (mpp_job_t *job, ulong min_chunk_request,
                          ulong max_chunk_request, const double now)
{
  ulong new_chunk_size = MAX(job->last_chunk_size, 1);  // default

  // enforce fixed chunk size at init time
  if (0 < job->lb_min_chunk && job->lb_min_chunk == job->lb_max_chunk) {
    new_chunk_size = job->lb_min_chunk;
    if (DEBUG2 >= 0)
      mprint(0, DEBUG2, "fix(1) %lu\n", new_chunk_size);
    goto DONE;
  }

  // enforce fixed chunk size by user request
  if (0 < min_chunk_request && min_chunk_request == max_chunk_request) {
    new_chunk_size = min_chunk_request;
    if (DEBUG2 >= 0)
      mprint(0, DEBUG2, "fix(2) %lu\n", new_chunk_size);
    goto DONE;
  }

  double max_grow   = MAX_GROW;
  double max_shrink = MAX_SHRINK;
  {
    long   i;
    long   n = 0;
    ulong  enqueue_count = 0;
    double oldest_bin    = 1.0e99;  // way in future...
    double rate          = 0.;

    for (i = 0; i < MPP_JOB_HISTORY_SIZE; i++)
      if (i != job->history_idx && job->work_arr[i] > 0) {
        enqueue_count += job->work_arr[i];
        oldest_bin = MIN(oldest_bin, job->wall_arr[i]);
        n++;
      }

    if (now > oldest_bin && enqueue_count > 0) {
      rate = enqueue_count / (now - oldest_bin);
      new_chunk_size = rate * job->lb_cpusec;
    }

    if (DEBUG2 >= 0)
      mprint(0, DEBUG2, "n %2ld  last_chunk %lu  rate %e  raw new_chunk %lu  cpusec %f\n",
              n, job->last_chunk_size, rate, new_chunk_size, job->lb_cpusec);

    // require multiple history bins of info before growth is allowed
    // this helps to address potential issues (over-optimism) during startup
    if (n < GROW_HISTORY_THRESH)
      max_grow = 1.0;
  }

  // enforce max growth bound
  new_chunk_size = MIN(new_chunk_size, job->last_chunk_size * max_grow);
  
  // enforce min shrink bound
  new_chunk_size = MAX(new_chunk_size, job->last_chunk_size / max_shrink);
  
  if (DEBUG2 >= 0)
    mprint(0, DEBUG2, "new_chunk %8lu  last_chunk %8lu\n", new_chunk_size, job->last_chunk_size);

  // if set, obey bounds set at init time
  if (0 < job->lb_min_chunk)
    new_chunk_size = MAX(new_chunk_size, job->lb_min_chunk);
  if (0 < job->lb_max_chunk && job->lb_min_chunk <= job->lb_max_chunk)
    new_chunk_size = MIN(new_chunk_size, job->lb_max_chunk);
    
  // if set, obey user requests:
  if (0 < min_chunk_request)
    new_chunk_size = MAX(new_chunk_size, min_chunk_request);
  if (0 < max_chunk_request && min_chunk_request <= max_chunk_request)
    new_chunk_size = MIN(new_chunk_size, max_chunk_request);
    
 DONE:
  new_chunk_size = MAX(new_chunk_size, 1);  // must be >= 1

  return new_chunk_size;
}

#if MPP_USE_MPI

static int mpp_job_tag=0;

static
int mpi_job_setup (mpp_job_t *job)
{
  // this strategy only works with >= 2 PEs
  if (PROCS < 2)
    return 0;
    
  // first agree on a tag
  int *tag_ub, flag=0;
  
  MPI_Comm_get_attr(MPI_COMM_WORLD, MPI_TAG_UB, &tag_ub, &flag);
  if (! flag) {
    mprint(MY_PROC, 0, "ERROR: MPI_TAG_UB(1)\n");
    mpp_exit(1);
  }

  mpp_job_tag = 0x5a9ef715;
  while (mpp_job_tag > *tag_ub) {
    mpp_job_tag >>= 1;
  }
  mprint(0, 1, "using mpp_job_tag = %08x\n", mpp_job_tag);

  return 0;
}

#endif

static
long mpp_job_fadd (long *dst, long value, int pe)
{
#if MPP_USE_MPI
  // this strategy only works with >= 2 PEs
  if (PROCS >= 2) {
    // TODO (?)
    mprint(MY_PROC, 0, "ERROR: sorry, balancing by atomics not yet implemented for MPI...\n");
    mpp_exit(1);
  }
#endif  // End: def MPP_USE_MPI

  return mpp_long_fadd(dst, value, pe);
}

static
void mpp_job_set (long *dst, long value, int pe)
{
#if MPP_USE_MPI
  // this strategy only works with >= 2 PEs
  if (PROCS >= 2) {
    abort();  // TODO
  }
#endif  // End: def MPP_USE_MPI
  mpp_long_set(dst, value, pe);
}

static
int get_global_work (mpp_job_t *job, ulong new_chunk_size)
{
  ulong prev_start;  // start of our last chunk of work
  ulong new_start;   // start of our new chunk returned from atomic add
  ulong new_stop;    // our new stop value
  bool  at_end=false;

  if (job->is_finished)
    return 0;  // nothing to do

#if MPP_USE_MPI
  // this strategy only works with >= 2 PEs
  if (PROCS >= 2) {
    if (0 == mpp_job_tag)
      mpi_job_setup(job);
    
    // this PE will service remote commands, it only returns if:
    //   a. all PEs have run out of work
    //   b. all PEs have received a eureka
    //
    // TODO: also consider cleaning up pending msgs in init(), in case our protocol is not perfect
    //       e.g. could have two tags and alternate between them
    if (MY_PROC == job->main_pe) {
      ;;;; // TODO
      return 0;
    }
    abort();  // TODO
  }

#endif

  prev_start = job->chunk_start;
  if (prev_start == MPP_JOB_NONE)
    // MPP_NO_JOB means we were not intialized
    prev_start = 0;

  // get current value (no modification)
  // used only to decide on "end behavior"
  // ulong current = mpp_job_fadd((long *)&(job->global_next), 0, job->main_pe);
  // update: deferred in favor of smaller chunks with efficient atomic fetch-and-add

  // increment global counter by new_chunk_size * increment
  new_start = mpp_job_fadd((long *)&(job->global_next),
                            new_chunk_size * job->increment, job->main_pe);
  if (new_start >= job->global_stop ||  // past the end
      new_start <  prev_start)          // overflow (must be monotone)
    {
      // no work left
      at_end = true;
      job->is_finished = true;  // useful to notify other threads on this PE
    }
  else {
    // work remains, update local chunk
    job->chunk_start = new_start;
    new_stop = new_start + new_chunk_size * job->increment;
    if (new_stop >= job->global_stop ||  // hit the end
        new_stop <  new_start)           // overflow (must be monotone)
      {
        new_stop = job->global_stop;
        at_end = true;
      }
    job->chunk_stop = new_stop;
    job->chunk_next = job->chunk_start;
  }

  if (at_end)
    // make sure unmodified stop value is set
    mpp_job_set((long *)&(job->global_next), job->global_stop, job->main_pe);

  // produces a _ton_ of output
  if (0 && (MY_PROC < 4 || MY_PROC >= (PROCS-4)))
    mprint(MY_PROC, 0, "prev_start was %lu  new_start %lu\n", prev_start, job->chunk_start);

  // subtle issues in MPI case related to how long primary thread polls for MPI events...

  return 0;
}

// this code assumes we are single-threaded or already have an exclusive lock
// this is a safe assumption since mpp_job_next_fcn() should have been called
//
// there was a request for this to be user-accessible.  it seems fine since
// the locking is to prevent concurrent checkpoints, and users won't be doing that.

ulong mpp_job_get_cp_value (mpp_job_t *job)
{
#if MPP_USE_MPI
  // this strategy only works with >= 2 PEs
  if (PROCS >= 2) {
    abort();  // TODO
  }
#endif  // End: def MPP_USE_MPI

  const int max_iter = MIN(128, PROCS);
  ulong tmp[max_iter];
  memset(tmp, 0, sizeof(tmp));
  
  ulong cp_value = MPP_JOB_NONE;  // aka ULONG_MAX
  for (int i = 0; i < PROCS; i+=max_iter) {
    const int iter = MIN(max_iter, PROCS-i);

    // we use non-blocking gets to get more concurrency
    for (int j = 0; j < iter; ++j) {
      const int pe = i+j;
      // single-threaded case:
      //mpp_get_nb((long *)&tmp[j], (long *)&(job->chunk_next), 1, pe);
      // multithreaded case:
      mpp_get_nb((long *)&tmp[j], (long *)&(job->chunk_start), 1, pe);
    }
    mpp_quiet();  // all non-blocking ops must complete

    for (int j = 0; j < iter; ++j) {
      cp_value = MIN(cp_value, tmp[j]);
    }
  }

  mprint(MY_PROC, DEBUG, "cp_value is %lu\n", cp_value);

  return cp_value;
}

void mpp_job_post_eureka (mpp_job_t *job, bool exit_now)
{
  mpp_profile_t sample = mpp_profile_new();

  // 1. - print EUREKA to stderr (Note: may have prefix)
  mfprint(stderr, MY_PROC, 0, "EUREKA!\n");

  // 2. - optionally exit with 99
  if (exit_now)
    mpp_exit(99);

  // 3. remember we had a eureka (used by mpp_util_end)
  mpp_local_last_job_eureka_set(true);

  // 4. if possible, notify other PEs
  //      it's a feature that we support (NULL == job),
  //      e.g. jobs that don't call job_init, but
  //      which still want to propagate eurekas to marathon/eli 
  if (NULL != job)
    mpp_set_event(&(job->eureka));

  mpp_profile_stop(&sample, PROF_OP_JOB_EUREKA, -1, exit_now);
}

bool mpp_job_test_eureka (mpp_job_t *Job)
{
  return mpp_test_event(&Job->eureka);
}

static
bool mpp_local_last_job_eureka_ctl (bool set_me, bool new_value)
{
  static bool last_job_eureka = false;  // we hold the state here
  bool ret;

  mpp_lock(  MPP_LOCK_EUREKA);
  ret = last_job_eureka;
  if (set_me) {
    last_job_eureka = new_value;
  }
  mpp_unlock(MPP_LOCK_EUREKA);

  return ret;
}

void mpp_local_last_job_eureka_set (bool value)
{
  // set value
  mpp_local_last_job_eureka_ctl(true, value);
}

bool mpp_local_last_job_eureka_get (void)
{
  // don't set, just return current value
  return mpp_local_last_job_eureka_ctl(false, false);
}

// we scale our load-balancing quantum based on number of PEs in the communicator
// scaling goes like N^0.5
//
// this is one approach to insure we don't hit the max contended atomic rate of
// the hardware

static
double default_lb_cpusec (int lb_procs)
{
  const double base_pes      = 32.0;
  const double min_lb_cpusec =  0.1;
  const double max_lb_cpusec = 60.0;
  const double lb_exponent   =  0.5;

  if (0) {
    // NOTE: internal testing only
    static int init = 0;

    if (!init) {
      init = 1;
      for (double p = 16; ; p*=sqrt(2.0)) {
        double q = default_lb_cpusec(p);
        mprint_np(0, 0, "%8ld PEs -> lb_cpusec %5.2f  implied contended atomic rate %6.3fM\n",
                  (long)p, q, p/q/1.0e6);
        if (p > (1L<<24))
          break;
      }
    }
  }

  double lb_cpusec =
    min_lb_cpusec * pow(MAX(lb_procs, base_pes)/base_pes, lb_exponent);

  lb_cpusec = MAX(lb_cpusec, min_lb_cpusec);
  lb_cpusec = MIN(lb_cpusec, max_lb_cpusec);

  return lb_cpusec;
}

// split loop specified by i=start; i<stop, i+=increment
// split into tot pieces, this piece indexed by my_idx

static
int block_loop (ulong *my_start, ulong *my_stop, ulong start,
                ulong increment, ulong stop, ulong my_idx, ulong tot)
{
  *my_start = *my_stop = 0;

  if (increment <= 0) {
    mprint(MY_PROC, 0, "ERROR: bad increment %lu\n", increment);
    return -1;
  }
  if (start >= stop) {
    mprint(MY_PROC, 0, "ERROR: no work - %lu >= %lu\n", start, stop);
    return -2;
  }
  if (tot <= 0) {
    mprint(MY_PROC, 0, "ERROR: tot (%lu) <= 0\n", tot);
    return -3;
  }
  if (my_idx >= tot) {
    mprint(MY_PROC, 0, "ERROR: my_idx (%lu) >= tot (%lu)\n", my_idx, tot);
    return -4;
  }

  ulong cnt   = 1 + (stop-1 - start) / increment;
  ulong each  = cnt / tot;
  ulong extra = cnt - each * tot;

  // first 'extra' guys do '1+each' iterations, rest do 'each'

  *my_start  = start;
  *my_start += increment * (my_idx * each + ((my_idx < extra) ? my_idx : extra));
  *my_stop   = *my_start;
  *my_stop  += increment * (each + ((my_idx < extra) ? 1 : 0));

  return 0;
}
