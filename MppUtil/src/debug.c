#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// To query level call with level < 0 (e.g. -1). In this mode the call is non-collective
// To set, call with level >= 0.  In this mode the call is collective
int mpp_debug_ctl (int new_level)
{
  static int volatile debug_level = 0;

  int old_level = debug_level;

  if (new_level >= 0) {
    mpp_barrier(0);  // don't recurse on debug barriers...
    debug_level = new_level;
    if (0 == MY_PROC) {
      printf("debug level now set to %d : %s\n", debug_level,
             (debug_level > 0) ? "DEBUG ON" : "DEBUG OFF");
      fflush(stdout);
    }
    mpp_barrier(0);  // don't recurse on debug barriers...
  }

  return old_level;
}

MPP4_NORETURN
void mpp_debug_exit (const int debug_pe)
{
  // try to let "debug_pe" terminate things, possibly after generating a corefile
  if (debug_pe == MY_PROC) {
    if (MPP_DEBUG_COREFILE & mpp_debug_get())
      abort();  // generate core file
    mpp_exit2(1, 1.0e7);
  }
  // else other PEs exit in ~6 seconds
  mpp_exit2(1, 6.0e9);
}

#define MAX_CHECK 20  // more checks than we'll ever need

// confirm equality or report and die
static void check_or_exit (const char *fcn, long *Val, int count)
{
  static long Result[MAX_CHECK];  // a target for atomics (PE 0 only) and puts
  count = MIN(count, MAX_CHECK);
  if (count <= 0)
    return;

  // I'll do just a single debug barrier inside here, rest will be non-debug eligible
  mpp_barrier(1);
  memset(Result, 0, sizeof(Result));
  mpp_barrier(0);

  int error = 0;

#if   defined(MPP_USE_SHMEM)
  int  pe = 1+MY_PROC;
  long from_pe[count];
  
  if (pe < PROCS) {
    mpp_get(&from_pe[0], &Val[0], count, pe);
    for (int i = 0; i < count; i++) {
      if (from_pe[i] != Val[i])
        // inform PE 0 of mismatch
        mpp_long_fadd(&Result[i], 1, 0);
    }
  }
  mpp_barrier(0);
  if (0 == MY_PROC) {
    // check for errors and, if found, inform other PEs
    for (int i = 0; i < count; i++) {
      error += Result[i];
    }
    if (error > 0) {
      for (int i = 0; i < PROCS; i++) {
        if (i != MY_PROC)
          mpp_put(&Result[0], &Result[0], count, i);
      }
    }
  }
  mpp_barrier(0);

#elif defined(MPP_USE_MPI)
  mpp_comm_t comm = MPP_COMM_CURR;
  long max[count];
  // reduce by max
  MPI_Allreduce(&Val[0], &max[0], count, MPI_LONG, MPI_MAX, comm.internal->mpi_comm);
  // if we disagree, set Result
  for (int i = 0; i < count; i++)
    Result[i] = (Val[i] == max[i]) ? 0 : 1;
  // reduce by or
  MPI_Allreduce(MPI_IN_PLACE, &Result[0], count, MPI_LONG, MPI_BOR, comm.internal->mpi_comm);
  // Now all PEs have mismatch errors captured in Result array
#endif

  // all PEs count errors (directly, without calling accum_long)
  error = 0;
  for (int i = 0; i < count; i++) {
    error += Result[i];
  }

  if (0 == error)
    return;  // everything ok
      
  // PE0 reports the problem
  if (0 == MY_PROC) {
    printf("ERROR: debug found %d unequal values (of %d checked) in call to %s\n",
           error, count, fcn);
    printf("ERROR: bad items have check index (0-up): ");
    for (int i = 0; i < count; i++) {
      if (Result[i])
        printf(" %d", i);
    }
    printf("\n");
    fflush(stdout);
  }

  // die...
  mpp_debug_exit(0);
}

void mpp_debug_check(const char *fcn, const char *fmt, ...)
{
  static long Val[MAX_CHECK];

  //printf("calling debug check on %s\n", fcn);  fflush(stdout);

  // be careful: don't check pointers in non-SHMEM case, maybe only check that either
  //    all are NULL or none are

  // kind of stuff we want to check in the future:
  // - pointers are valid (and maybe first and last item in array by accessible fcn)
  // - remote PE in range
  // - valid workspace (probably not an issue for mpp4)
  // - identical integral arguments (lengths and such in collectives)
  // - possibly some higher-order things like count <= max
  // - for jobs would like to confirm mpp_job_schedule and mpp_job_checkpoint are identical
  //   (careful: only valid parts, not padding...)
  // 
  // for backtrace, check into <execinfo.h>, backtrace(), etc.

  int i = 0;

  va_list ap;
  va_start(ap, fmt);
  while (*fmt && i < MAX_CHECK) {
    char *pre;

    pre = "%lld";
    if (0 == strncmp(fmt, pre, strlen(pre))) {
      Val[i++] = (long) va_arg(ap, long long);
      fmt += strlen(pre);
      continue;
    }
    pre = "%llu";
    if (0 == strncmp(fmt, pre, strlen(pre))) {
      Val[i++] = (long) va_arg(ap, unsigned long long);
      fmt += strlen(pre);
      continue;
    }
    pre = "%ld";
    if (0 == strncmp(fmt, pre, strlen(pre))) {
      Val[i++] = (long) va_arg(ap, long);
      fmt += strlen(pre);
      continue;
    }
    pre = "%lu";
    if (0 == strncmp(fmt, pre, strlen(pre))) {
      Val[i++] = (long) va_arg(ap, unsigned long);
      fmt += strlen(pre);
      continue;
    }
    pre = "%zd";
    if (0 == strncmp(fmt, pre, strlen(pre))) {
      Val[i++] = (long) va_arg(ap, size_t);
      fmt += strlen(pre);
      continue;
    }
    pre = "%d";
    if (0 == strncmp(fmt, pre, strlen(pre))) {
      Val[i++] = (long) va_arg(ap, int);
      fmt += strlen(pre);
      continue;
    }
    pre = "%u";
    if (0 == strncmp(fmt, pre, strlen(pre))) {
      Val[i++] = (long) va_arg(ap, unsigned int);
      fmt += strlen(pre);
      continue;
    }

    // pointers are a bit different due to Shmem and symmetry:
    pre = "%p";
    if (0 == strncmp(fmt, pre, strlen(pre))) {
      Val[i] = (long) va_arg(ap, void*);
#if defined(MPP_USE_SHMEM)
      i++;
#if HAVE_SHMEM_ADDR_ACCESSIBLE
  // int shmem_addr_accessible(void *addr, int pe);
#endif
#endif
      fmt += strlen(pre);
      continue;
    }

    // nothing matched so keep going (TODO: should we warn on '%' ?)
    fmt++;
  }
  va_end(ap);

  check_or_exit(fcn, &Val[0], i);
}
