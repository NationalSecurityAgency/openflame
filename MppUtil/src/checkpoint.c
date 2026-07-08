#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define MSG_DONE         "Application completed"
#define MSG_EUREKA       "Eureka"
#define MSG_CHECKPOINT   "Restart on value"

#define FIRST_CP_MINS    0.5
#define MIN_CP_MINS      0.5
#define DEFAULT_CP_MINS  12.0

#define DEBUG 5    // debug verbosity, 0=max

int mpp_checkpoint_init (mpp_job_t *job, mpp_job_checkpoint check)
{
  int   ret = 0;
  ulong cp_start;

  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  mpp_lock(MPP_LOCK_CHECKPOINT);
  mpp_barrier(1);

  if (strlen(check.path) == 0)
    goto DONE;  // nothing to do

  if (strlen(check.path) >= sizeof(job->cp_path)) {
    mprint(0, 0, "WARNING: out-of-space in checkpoint path!\n");
    ret = -1;
    goto DONE;
  }

  // copy path
  strncpy(job->cp_path, check.path, sizeof(job->cp_path));

  // all PEs look for existing checkpoint
  if (mpp_checkpoint_read_all(job->cp_path, &cp_start)) {
    // make sure no work can be done (if user ignore return value from mpp_job_init)
    job->global_next = job->global_stop = MPP_JOB_NONE;
    ret = -2;
    goto DONE;
  }
  if (MPP_JOB_NONE != cp_start) {
    if (cp_start < job->global_next) {
      mprint(0, -1, "ignoring out-of-range restart value (%lu < %lu)\n", cp_start, job->global_next);
    }
    else {
      job->global_next = cp_start;
      mprint(0, -1, "restarting on value %lu\n", job->global_next);
    }
  }

  // initialize checkpointing
  // cp interval (in minutes):
  job->cp_mins = check.mins;
  if (job->cp_mins <= 0.)
    job->cp_mins = DEFAULT_CP_MINS;
  job->cp_mins = MAX(job->cp_mins, MIN_CP_MINS);
  // establish timebase for this PE
  job->my_cp_timebase = wall();
  // first checkpoint is special
  job->global_cp_wait = job->my_cp_wait = 60. * FIRST_CP_MINS;

  // we will subsequently access job->global_cp_when by atomic swaps, so only used on main_pe 

  mprint(0, 1, "checkpointing enabled (first in %.1f seconds)...\n", job->global_cp_wait);

 DONE:
  mpp_barrier(1);
  mpp_unlock(MPP_LOCK_CHECKPOINT);

  return ret;
}

int mpp_try_checkpoint (mpp_job_t *job, bool job_finalize)
{
  int    ret     = 0;
  double elapsed = 0.;
  double cp_wait = 0.;

  bool have_lock = false;

  if (0 == strlen(job->cp_path)) {
    goto DONE;   // nothing to do
  }

  if (job_finalize && MY_PROC > 0) {
    goto DONE;  // we allow only one PE to finalize!
  }

  mpp_lock(MPP_LOCK_CHECKPOINT);
  have_lock = true;

  // my elapsed time (does _not_ require clocks in sync across nodes)
  elapsed = wall() - job->my_cp_timebase;

  if (elapsed < job->my_cp_wait && !job_finalize) {
    goto DONE;  // not time yet  (local check)
  }
    
  // read global checkpoint time and lock (with -1)
  cp_wait = mpp_double_swap(&(job->global_cp_wait), -1, job->main_pe);
  if (cp_wait < 0.) {
    // someone else has the lock (i.e. is trying to checkpoint), so bail out
    goto DONE;
  }

  // Note: now we have the lock and current global_cp_wait value

  if (elapsed < cp_wait && !job_finalize) {
    // not yet time to checkpoint:
    //   1. update our local cp wait based on knowledge of the global value
    job->my_cp_wait = cp_wait;
    //   2. release global lock / put back the global checkpoint wait time
    cp_wait = mpp_double_swap(&(job->global_cp_wait), cp_wait, job->main_pe);
    if (cp_wait >= 0)
      mprint(MY_PROC, 0, "ERROR: internal error(1) - cp_wait %.1f >= 0\n", cp_wait);
    goto DONE;
  }

  {
    int    verbosity = MIN(1, DEBUG);
    ulong  cp_value;
    double t_get_cp_value;
    double t_write_one;

    t_get_cp_value = wall();
    cp_value = mpp_job_get_cp_value(job);
    t_get_cp_value = wall() - t_get_cp_value;

    t_write_one = wall();
    ret = mpp_checkpoint_write_one(job->cp_path, cp_value, job_finalize,
                                    mpp_test_event(&(job->eureka)));
    t_write_one = wall() - t_write_one;

    mprint(MY_PROC, verbosity,
            "checkpoint complete with value %lu  global_wait %.1f   elapsed %.1f\n",
            cp_value, cp_wait, elapsed);
    mprint(MY_PROC, verbosity,
            "checkpoint info:  t_get_cp_value %.3f  t_write_one %.3f  abs_main %ld  finalize %d\n",
            t_get_cp_value, t_write_one, mpp_rel_to_abs_proc(MPP_COMM_CURR, job->main_pe), job_finalize);
  }

  // after checkpoint:
  //   1. update elapsed (though we expect it to be very close to old value)
  elapsed = wall() - job->my_cp_timebase;
  //   2. update local checkpoint wait
  job->my_cp_wait = elapsed + 60. * job->cp_mins;
  //   3. release lock / update global checkpoint wait time
  cp_wait = mpp_double_swap(&(job->global_cp_wait), job->my_cp_wait, job->main_pe);
    if (cp_wait >= 0)
      mprint(MY_PROC, 0, "ERROR: internal error(2) - cp_wait %.1f >= 0\n", cp_wait);

 DONE:
  if (have_lock) {
    mpp_unlock(MPP_LOCK_CHECKPOINT);
    have_lock = false;
  }

  return ret;
}

// PE0 will do the I/O and report to others

int mpp_checkpoint_read_all (char *path, ulong *cp_start)
{
  FILE *in    = NULL;
  int   ret   = 0;
  ulong start = 0;

  if (MY_PROC > 0)
    goto WAIT_FOR_PE0;

  in = fopen(path, "r");
  if (NULL == in) {
    start = MPP_JOB_NONE;
    ret   = 0;
    goto WAIT_FOR_PE0;
  }
  mprint(MY_PROC, DEBUG, "opened file %s\n", path);

  char buf[64] = {0};
  while (0 == feof(in) && fgets(buf, sizeof(buf), in)) {
    char *p;
    ulong val;

    if      (strstr(buf, MSG_DONE)) {
      mprint(MY_PROC, -1, "checkpoint file %s indicates job done\n", path);
      start = MPP_JOB_NONE;
      ret   = -1;
      break;
    }
    else if (strstr(buf, MSG_EUREKA)) {
      mprint(MY_PROC, -1, "checkpoint file %s indicates prior eureka\n", path);
      start = MPP_JOB_NONE;
      ret   = -2;
      break;
    }
    else if ((p = strstr(buf, MSG_CHECKPOINT)) &&
             (1 == sscanf(&p[strlen(MSG_CHECKPOINT)], "%lu", &val))) {
      //mprint(MY_PROC, 0, "XXXX   %lu\n", val);
      start = val;
      // keep looking, DONE or EUREKA may come later
    }
  }
  
 WAIT_FOR_PE0:
  if (NULL != in) {
    fclose(in);
    in = NULL;
  }
  
  ret = mpp_accum_long(ret);
  if (ret) {
    return ret;
  }

  // send to all PEs (PEs >= 1 contribute 0 to the sum)
  start = mpp_accum_long(start);
  *cp_start = start;
  
  return 0;
}

int mpp_checkpoint_write_one (char *path, ulong cp_value, bool job_finalize, bool eureka)
{
  int   ret        = 0;
  int   save_errno = 0;
  char *tmp_path   = NULL;
  FILE *out        = NULL;

  if (MPP_JOB_NONE == cp_value) {
    mprint(MY_PROC, 0, "WARNING: called with cp_value == MPP_JOB_NONE for file %s\n", path);
    ret = -1;
    goto DONE;
  }

  {
    mpp_string *mpp_tmp_path = mpp_string_new("");
    mpp_string_append_printf(mpp_tmp_path, "%s.%ld.%ld.tmp",
                             path, (long)getpid(), mpp_my_abs_proc(MPP_COMM_CURR));
    tmp_path = mpp_tmp_path->str;
    mprint(MY_PROC, DEBUG, "opening tmp_path %s\n", tmp_path);
    // cleanup mpp_string but not resulting char*
    mpp_string_free(mpp_tmp_path, false);
  }
  out = fopen(tmp_path, "w");
  if (NULL == out) {
    mprint(MY_PROC, -1, "ERROR: fopen(%s) failed (%s)\n", tmp_path, strerror(errno));
    ret = -2;
    goto DONE;
  }
  
  {
    time_t now;
    char date[25];
    memset(date, 0, sizeof(date));
    
    time(&now);
    strftime(date, sizeof(date), "%F %TZ", gmtime(&now));  // ISO 8601 format
    if (mpp_tid() >= 0) {
      if (fprintf(out, "PE %ld, Thread %ld wrote this file @ %s\n", MY_PROC, mpp_tid(), date) < 0)
        save_errno = errno;
    }
    else {
      if (fprintf(out, "PE %ld wrote this file @ %s\n", MY_PROC, date) < 0)
        save_errno = errno;
    }
  }

  if (fprintf(out, "%s %lu\n", MSG_CHECKPOINT, cp_value) < 0)
    save_errno = errno;

  if (eureka) {
    if (fprintf(out, "%s\n", MSG_EUREKA) < 0)
      save_errno = errno;
  }
  else if (job_finalize) {
    if (fprintf(out, "%s\n", MSG_DONE) < 0)
      save_errno = errno;
  }

  if (save_errno) {
    mprint(MY_PROC, -1, "ERROR: I/O problem with fprintf (%s)\n", strerror(save_errno));
    ret = -3;
    goto DONE;
  }

  if (0 == fclose(out)) {
    out = NULL;
  }
  else {
    mprint(MY_PROC, -1, "ERROR: fclose() failed (%s)\n", strerror(errno));
    ret = -5;
    goto DONE;
  }

  // rename to final checkpoint file
  if (rename(tmp_path, path) < 0) {
    mprint(MY_PROC, -1, "ERROR: rename %s -> %s failed (%s)\n",
            tmp_path, path, strerror(errno));
    ret = -6;
    goto DONE;
  }

 DONE:
  if (NULL != out) {
    fclose(out);
    out = NULL;
  }
  free(tmp_path);
  
  return ret;
}

