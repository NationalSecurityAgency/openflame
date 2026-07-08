#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// we use long here because Cray does it that way
// also it lets us work with SHMEM implementations
// for which 8 bytes is the minimum granularity
static long event0 = 0;

#if MPP_USE_MPI
static uint mpp_event_mask = 0;  // only used for MPI
#endif

#undef  GET_EVENT
#define GET_EVENT(event)  (((event)==NULL) ? (&event0) : (event))  // use default event if NULL

int mpp_init_events (void)
{
#if   MPP_USE_MPI
  int *tag_ub, flag=0;
  
  MPI_Comm_get_attr(MPI_COMM_WORLD, MPI_TAG_UB, &tag_ub, &flag);
  if (! flag) {
    mprint(SELF, 0, "ERROR: MPI_TAG_UB(1)\n");
    mpp_exit(1);
  }

  mpp_lock(MPP_LOCK_EVENT);
  mpp_event_mask = 0x1;
  while (mpp_event_mask <= (uint)*tag_ub) {
    mpp_event_mask <<= 1;
    mpp_event_mask  |= 1;
  }
  mpp_event_mask >>= 1;
  mprint(0, 0, "mask %08x  tag_ub %08x\n", mpp_event_mask, *tag_ub);

  if (0 == mpp_event_mask) {
    mprint(SELF, 0, "ERROR: MPI_TAG_UB(2)\n");
    mpp_exit(1);
  }
  mpp_unlock(MPP_LOCK_EVENT);

#endif  // End: def MPP_USE_MPI

  // initialize the default event
  mpp_clear_event(NULL);
  mpp_barrier(1);

  return 0;
}

#if   MPP_USE_SHMEM  // for clarity we are separating out the SHMEM case
                     // here we depend on thread-safety of mpp_get and mpp_put

void mpp_clear_event (long *event)
{
  static long zero=0;

  actimer_start(tm_event, BASE_DETAIL);

  event = GET_EVENT(event);
  mpp_put(event, &zero, 1, MY_PROC);
  mpp_quiet();  // be 100% sure it is committed, at least from my perspective

  actimer_stop(tm_event, BASE_DETAIL, 1);
}

void mpp_set_event (long *event)
{
  static long one=1;

  actimer_start(tm_event, BASE_DETAIL);

  event = GET_EVENT(event);
  for (int i = 0; i < PROCS; i++)
    mpp_put(event, &one, 1, (MY_PROC + i) % PROCS);
  mpp_quiet();  // be 100% sure it is committed, at least from my perspective

  actimer_stop(tm_event, BASE_DETAIL, 1);
}

bool mpp_test_event (long *event)
{
  actimer_start(tm_event, BASE_DETAIL);

  event = GET_EVENT(event);

  long ret = 0;
  mpp_get(&ret, event, 1, MY_PROC);

  actimer_stop(tm_event, BASE_DETAIL, 1);

  return ((ret) ? true : false);
}

#else  // 0 == MPP_USE_SHMEM

#if   MPP_USE_MPI

// under MPI, we use empty messages with a tag derived from the event's
// address via this hash function ; NOTE: this assumes the events are
// SHMEM-style "symmetric data objects"
#define HASH_EVENT(event)  \
  ((uint)(mpp_event_mask & (((((ulong)(event)) ^ 0xe5603fe9480ede1auL) * 0x5c7224b9uL) >> 24)))

#endif  // End: def MPP_USE_MPI

void mpp_clear_event (long *event)
{
  actimer_start(tm_event, BASE_DETAIL);
  event = GET_EVENT(event);
  mpp_lock(MPP_LOCK_EVENT);

#if MPP_USE_MPI
  // if there are any pending sets for this event, discard them
  int flag=0;
  int tag = HASH_EVENT(event);
  MPI_Status status;
  mpp_comm_t comm=MPP_COMM_CURR;
  long cnt, min_spin=MAX(1000, 10*PROCS);

  cnt = 0;
  do {
    flag = 0;
    MPI_Iprobe(MPI_ANY_SOURCE, tag, comm.internal->mpi_comm, &flag, &status);
    if (flag) {
      MPI_Recv(NULL, 0, MPI_CHAR, MPI_ANY_SOURCE, tag, comm.internal->mpi_comm, MPI_STATUS_IGNORE);
      cnt = 0;
    }
  } while (flag || (cnt++ < min_spin));  // Note: there could be multiple outstanding messages

#endif  // End: MPP_USE_MPI

  *event = 0;  // set locally
  mpp_unlock(MPP_LOCK_EVENT);
  actimer_stop(tm_event, BASE_DETAIL, 1);
}

void mpp_set_event (long *event)
{
  actimer_start(tm_event, BASE_DETAIL);
  event = GET_EVENT(event);
  mpp_lock(MPP_LOCK_EVENT);

  *event = 1;  // first, set locally

#if MPP_USE_MPI
  int i, j, ret;
  int tag = HASH_EVENT(event);
  mpp_comm_t comm=MPP_COMM_CURR;

  // send event to all the other PEs
  for (i = 0; i < PROCS; i++) {
    // we offset the sends in case many PEs have an event to report
    j = (MY_PROC + i) % PROCS;
    if (j != MY_PROC) {
      ret = MPI_Send(NULL, 0, MPI_CHAR, j, tag, comm.internal->mpi_comm);
      if (ret)
        mprint(SELF, 0, "ERROR: send returns %d\n", ret);
    }
  }

#endif  // End: MPP_USE_MPI

  mpp_unlock(MPP_LOCK_EVENT);
  actimer_stop(tm_event, BASE_DETAIL, 1);
}

bool mpp_test_event (long *event)
{
  long ret;

  actimer_start(tm_event, BASE_DETAIL);
  event = GET_EVENT(event);
  mpp_lock(MPP_LOCK_EVENT);

#if MPP_USE_MPI
  if (0 == *event) {
    // check and see if one (or more) events have been sent
    int flag;
    int tag = HASH_EVENT(event);
    MPI_Status status;
    mpp_comm_t comm=MPP_COMM_CURR;
    long cnt, min_spin=MAX(1000, PROCS);
    
    cnt = 0;
    do {
      flag = 0;
      MPI_Iprobe(MPI_ANY_SOURCE, tag, comm.internal->mpi_comm, &flag, &status);
      if (flag) {
        MPI_Recv(NULL, 0, MPI_CHAR, MPI_ANY_SOURCE, tag, comm.internal->mpi_comm, MPI_STATUS_IGNORE);
        *event = 1;
        break;  // we'll let mpp_clear_event handle any remaining messages
      }
    } while (flag || (cnt++ < min_spin));
  }

#endif  // End: MPP_USE_MPI

  ret = *event;
  mpp_unlock(MPP_LOCK_EVENT);
  actimer_stop(tm_event, BASE_DETAIL, 1);

  return ((ret) ? true : false);
}

#endif // End: cases of MPP_USE_SHMEM 

