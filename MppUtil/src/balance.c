#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

long mpp_balance (void *data, size_t elt_size, ulong max_count, ulong my_count)
{
  long error = 0;

  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  if (PROCS <= 1)
    // nothing to do
    return my_count;
#if MPP_NO_MIMD
  mprint(MY_PROC, 0, "ERROR: balance called with no comms and PROCS > 1\n");
  return -1;
#endif

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p %zd %lu", data, elt_size, max_count);
  }

  // I decided to add some soundness checking...
  if (my_count > max_count) {
    mprint(MY_PROC, 0, "ERROR: balance called with my_count %lu > max_count %lu\n",
           my_count, max_count);
    error++;
  }
  error = mpp_accum_long(error);
  if (error > 0) {
    mprint(0, 0, "ERROR: bad params to balance\n");
    return -1;
  }

  // PEs 0..r-1 get q+1 items
  // rest get q items
  ulong total_items = mpp_accum_long(my_count);
  ulong q = total_items / PROCS;
  ulong r = total_items - q * PROCS;

  ulong *counts = (ulong *)mpp_scratch_lock();
  {
    long max = mpp_scratch_nbytes() / sizeof(*counts);
    if (max < PROCS) {
      mprint(0, 0, "insufficient scratch space for balance (%ld < %ld)\n", max, PROCS);
      return -2;
    }
  }
  // get counts to all PEs
  mpp_allgather_long((long *)counts, PROCS, my_count);

  int64_t i = 0;  // i is finding donor PEs
  int64_t j = 0;  // j is finding recipient PEs
  while (i < PROCS && j < PROCS) {
    ulong i_balance = (i < r) ? (q+1) : q;
    ulong j_balance = (j < r) ? (q+1) : q;

    // look for a donor
    if (counts[i] <= i_balance) {
      i++;
      continue;
    }

    // look for a recipient
    if (counts[j] >= j_balance) {
      j++;
      continue;
    }

    // we have a donor/recipient pair!
    ulong xfer_count = MIN(counts[i] - i_balance, j_balance - counts[j]);    

    // we do gets to minimize many-to-one behavior for pathological cases
#if MPP_USE_SHMEM    
    uint8_t *p = data;
    if (j == MY_PROC) {
      mpp_getmem_nb(&p[elt_size *  counts[j]],                // get to end of PE j
                    &p[elt_size * (counts[i] - xfer_count)],  // from end of PE i
                    elt_size * xfer_count,                    // transfer size in bytes
                    i);                                       // src PE
    }
#elif MPP_USE_MPI
    uint8_t *p = data;
    mpp_comm_t comm = MPP_COMM_CURR;
    const int tag = 0xa7;  // arbitrary
    if (j == MY_PROC) {
      MPI_Recv(&p[elt_size *  counts[j]],                     // to end of my data
               elt_size * xfer_count,                         // number of bytes
               MPI_CHAR,                                      // granularity
               i,                                             // from donor
               tag,
               comm.internal->mpi_comm,
               MPI_STATUS_IGNORE);
    }
    if (i == MY_PROC) {
      MPI_Send(&p[elt_size * (counts[i] - xfer_count)],       // from end of my data
               elt_size * xfer_count,                         // number of bytes
               MPI_CHAR,                                      // granularity
               j,                                             // to recipient
               tag,
               comm.internal->mpi_comm);
    }
#endif
    // book-keeping
    counts[i] -= xfer_count;
    counts[j] += xfer_count;
  }
  mpp_barrier(1);

  my_count = counts[MY_PROC];  // return new (balanced) count
  
  mpp_scratch_unlock();  // mark scratch as available
  counts = NULL;
  
  return my_count;
}
