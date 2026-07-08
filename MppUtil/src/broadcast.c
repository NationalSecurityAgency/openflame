#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// Note: the broadcast here have these restrictions:
//       1. no threading support (one thread per PE only)
//       2. only one address is supplied (i.e. dst==src)

void mpp_broadcast64 (void *dst, size_t count, int root)
{
  mpp_comm_t comm = MPP_COMM_CURR;

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p %zd %d", dst, count, root);
  }

  mpp_barrier(1);
  actimer_start(tm_bcast, BASE_DETAIL);
  mpp_profile_t sample = mpp_profile_new();

  if (root < 0 || root >= comm.size) {
    mprint(MY_PROC, 0, "invalid root %d\n", root);
    mpp_exit(1);
  }

#if   MPP_USE_SHMEM
  shmem_broadcast64(dst,                         // destination
                    dst,                         // source
                    count,                       // nitems
                    root,                        // root (index into comm)
                    comm.start,                  // start (absolute)
                    comm.internal->lg_stride,    // lg2(stride) (absolute)
                    comm.size,                   // size
                    comm.internal->sync_bcast);  // broadcast sync array

#elif MPP_USE_MPI
  uint64_t *dst_iter = dst;
  long i, my_count;
  const long chunk = MPI_INT_CHUNK;

  for (i = 0; i < count; i+=chunk) {
    my_count = MIN(chunk, count-i);
    mpp_barrier(1);

    MPI_Bcast(&dst_iter[i], my_count, MPI_UINT64_T, root, comm.internal->mpi_comm);
  }

#else  // none
  if (PROCS > 1) {
    mprint(SELF, 0, "broadcast not possible in this mode\n");
    mpp_exit(1);
  }

#endif

  mpp_profile_stop(&sample, PROF_OP_BCAST, root, count * sizeof(uint64_t));
  actimer_stop(tm_bcast, BASE_DETAIL, count * sizeof(uint64_t));
}

void mpp_broadcast32 (void *dst, size_t count, int root)
{
  mpp_comm_t comm = MPP_COMM_CURR;

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p %zd %d", dst, count, root);
  }

  mpp_barrier(1);
  actimer_start(tm_bcast, BASE_DETAIL);
  mpp_profile_t sample = mpp_profile_new();

  if (root < 0 || root >= comm.size) {
    mprint(MY_PROC, 0, "invalid root %d\n", root);
    mpp_exit(1);
  }

#if   MPP_USE_SHMEM
  shmem_broadcast32(dst,                         // destination
                    dst,                         // source
                    count,                       // nitems
                    root,                        // root (index into comm)
                    comm.start,                  // start (absolute)
                    comm.internal->lg_stride,    // lg2(stride) (absolute)
                    comm.size,                   // size
                    comm.internal->sync_bcast);  // broadcast sync array

#elif MPP_USE_MPI
  uint32_t *dst_iter = dst;
  long i, my_count;
  const long chunk = MPI_INT_CHUNK;
  
  for (i = 0; i < count; i+=chunk) {
    my_count = MIN(chunk, count-i);
    mpp_barrier(1);
    
    MPI_Bcast(&dst_iter[i], my_count, MPI_UINT32_T, root, comm.internal->mpi_comm);
  }

#else  // none
  if (PROCS > 1) {
    mprint(SELF, 0, "broadcast not possible in this mode\n");
    mpp_exit(1);
  }

#endif

  mpp_profile_stop(&sample, PROF_OP_BCAST, root, count * sizeof(uint32_t));
  actimer_stop(tm_bcast, BASE_DETAIL, count * sizeof(uint32_t));
}

void mpp_broadcastmem (void *dst, size_t nbytes, int root)
{
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p %zd %d", dst, nbytes, root);
  }

#if MPP_USE_SHMEM
  long i, start, end;
  ulong addr = (ulong) dst;

  if (sizeof(addr) < sizeof(dst)) {
    mprint(MY_PROC, 0, "ERROR: cannot case pointer to ulong\n");
    mpp_exit(1);
  }

  uchar *ptr = dst;
  const long bpi = 4;   // bytes per item

  //mprint(0, 2, "ptr %16p  nbytes %8ld  root %6d\n", ptr, nbytes, root);
  
  // unaligned start
  start = bpi - (addr % bpi);
  start = start % bpi;

  if (start > 0) {
    static int32_t data;  // a symmetric 4 byte workspace

    // pack (really only matters on root)
    data = 0;
    for (i = 0; i < start; i++) {
      data <<= 8;
      if (i < nbytes)
        data |= ptr[i];
    }
    mpp_broadcast32(&data, 1, root);
    // unpack
    for (i = start-1; i >= 0; i--) {
      if (i < nbytes)
        ptr[i] = data & 0xff;
      data >>= 8;
    }
    
    ptr += start;
    nbytes -= MIN(start, nbytes);
  }

  //mprint(SELF, 0, "ptr %p  nbytes %ld  root %d\n", ptr, nbytes, root);

  if (nbytes >= bpi) {
    // handle aligned data
    mpp_broadcast32(ptr, nbytes/bpi, root);
    ptr    += bpi * (nbytes/bpi);
    nbytes -= bpi * (nbytes/bpi);
  }

  // unaligned end
  if (nbytes > 0) {
    static int32_t data;  // a symmetric 4 byte workspace

    end = nbytes % bpi;
    
    // pack (really only matters on root)
    data = 0;
    for (i = 0; i < end; i++) {
      data <<= 8;
      if (i < nbytes)
        data |= ptr[i];
    }
    mpp_broadcast32(&data, 1, root);
    // unpack
    for (i = end-1; i >= 0; i--) {
      if (i < nbytes)
        ptr[i] = data & 0xff;
      data >>= 8;
    }
    ptr += end;
    nbytes -= MIN(end, nbytes);
  }

  if (0 != nbytes)
    mprint(MY_PROC, 0, "WARNING: start %ld  end %ld  nbytes %ld\n", start, end, nbytes);

#elif MPP_USE_MPI
  mpp_comm_t comm = MPP_COMM_CURR;

  mpp_barrier(1);
  actimer_start(tm_bcast, BASE_DETAIL);
  mpp_profile_t sample = mpp_profile_new();

  if (root < 0 || root >= comm.size) {
    mprint(MY_PROC, 0, "invalid root %d\n", root);
    mpp_exit(1);
  }

  uint8_t *dst_iter = dst;
  long i, my_count;
  const long chunk = MPI_INT_CHUNK;
  
  for (i = 0; i < nbytes; i+=chunk) {
    my_count = MIN(chunk, nbytes-i);
    mpp_barrier(1);
    
    MPI_Bcast(&dst_iter[i], my_count, MPI_UINT8_T, root, comm.internal->mpi_comm);
  }

  mpp_profile_stop(&sample, PROF_OP_BCAST, root, nbytes);
  actimer_stop(tm_bcast, BASE_DETAIL, nbytes);

#else  // none
  if (PROCS > 1) {
    mprint(SELF, 0, "broadcast not possible in this mode\n");
    mpp_exit(1);
  }

#endif
}

// all PEs get 'value' from every other PE

#defcases (TYPE,MPI_TYPE) = (long,MPI_LONG), (int,MPI_INT), (double,MPI_DOUBLE), (float,MPI_FLOAT)

void mpp_allgather_##TYPE (TYPE *dst, size_t count, TYPE value)
{
  if (PROCS > count) {
    mprint(MY_PROC, 0, "ERROR: allgather requires a dst array with >= PROCS (%ld) elements\n",
            PROCS);
    mpp_exit(1);
  }

  mpp_barrier(1);  // make sure all are ready

#if   MPP_USE_SHMEM
  // we are going to do a radix 2^x tree, x <= lg_radix_max

  const int lg_radix_max = 7;    // 7 seems good (could try 6, 8 as well...)
  
  int lg_p   = mpp_ceil_log2(PROCS);
  int rounds = ceil(lg_p / (double)lg_radix_max);
  
  // radix is 2^k:
  int k = ceil(lg_p / (double)rounds);
  k = MAX(1, k);
  
  // all copy from their value
  dst[MY_PROC] = value;
  
  int n          = 0;  // track our progress (grows by k)
  int item_count = 1;  // items left on PE
  while (PROCS > (1L<<n)) {
    n += k;
    
    int leader = MY_PROC & ~_maskr(n);
    
    if (item_count > 0) {
      // put to leader
      if (leader != MY_PROC) {
        //mprint(MY_PROC, 0, "put %6d items to PE %6d\n", item_count, leader);
        mpp_put(&dst[MY_PROC], &dst[MY_PROC], item_count, leader);
        item_count = 0;
      }
      else {
        item_count = MIN(1L<<n, PROCS-leader);
      }
    }
    mpp_barrier(1);
  }
  // now broadcast from PE0
  mpp_broadcastmem(dst, PROCS*sizeof(*dst), 0);
  
#elif MPP_USE_MPI
  mpp_comm_t comm = MPP_COMM_CURR;

  // TODO TODO TODO: check MPI case
  MPI_Allgather(&value, 1, MPI_TYPE, dst, 1, MPI_TYPE, comm.internal->mpi_comm);

#else  // single node
  dst[0] = value;

#endif
}

#endcases
