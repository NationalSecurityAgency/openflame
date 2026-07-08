#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG 5    // debug verbosity, 0=max

// performs a broadcast on a non-symmetric location using an internal symmetric workspace
// this only matters in the Shmem case, other cases can just use plain broadcast
// like all other shmem collectives this routine is (by design) NOT THREAD SAFE
//
// modified to allow a subset of non-root PEs to pass in NULL for dst
//
// [Note: users are expecting a positive return value on success]

int mpp_buffered_broadcastmem (void *dst, size_t nbytes, int root)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)
  
  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    // TODO: dst must be non-NULL, but no symmetry requirement
    // mpp_debug_check(__func__, "%p %zd %d", dst, nbytes, root);
    mpp_debug_check(__func__, "%zd %d", nbytes, root);
  }

#if MPP_USE_SHMEM
  // use (internal library) symmetric scratch space
  long  bcast_nbytes = mpp_scratch_nbytes();
  long *bcast_buf    = mpp_scratch_lock();

  int      iter_count = 0;
  size_t   i;
  size_t   iter;
  uint8_t *dst8       = dst;  // pointer to bytes

  mpp_barrier(1);

  iter_count = 0;
  for (i = 0; i < nbytes; i+=bcast_nbytes) {
    iter = MIN(bcast_nbytes, nbytes-i);

    // root copies to symm buf
    if (MY_PROC == root)
      memcpy(bcast_buf, &dst8[i], iter);

    mpp_barrier(1);
    mpp_broadcastmem(bcast_buf, iter, root);

    // non-root copy back
    if (MY_PROC != root && NULL != dst8)
      memcpy(&dst8[i], bcast_buf, iter);

    mpp_barrier(1);
    iter_count++;
  }
  mpp_scratch_unlock();  // mark scratch as available

  return iter_count;  // return number of iterations it took

#else
  // just use plain broadcast
  // to accommodate special feature of dst==NULL some PEs may need scratch space
  {
    size_t   i;
    size_t   chunk      = MIN(nbytes, 1L<<21);
    int      iter_count = 0;
    long     null_count = 0;
    void    *scratch    = NULL;
    uint8_t *dst8       = dst;  // pointer to bytes

    null_count = mpp_accum_long((NULL == dst8) ? 1 : 0);
    if (0 == null_count) {
      // all PEs have dst buffer so ok to broadcast all at once
      chunk = nbytes;
    }

    if (NULL == dst8) {
      // PEs without destination buffer
      scratch = malloc(chunk);
    }
    for (i = 0; i < nbytes; i+=chunk) {
      // Note: non-Shmem case does _not_ require symmetry
      mpp_broadcastmem((NULL == dst8) ? scratch : &dst8[i], MIN(chunk, nbytes-i), root);
      iter_count++;
    }
    if (scratch) {
      free(scratch);
      scratch = NULL;
    }
    
    return iter_count;
  }
#endif
}

// returns size of the resulting string

size_t mpp_buffered_broadcast_string (char *str, int root)
{
  size_t string_length;

  // all get string length from root
  string_length = mpp_accum_long((root == MY_PROC) ? strlen(str) : 0);
  
  // make sure we broadcast string, including terminating '\0'
  mpp_buffered_broadcastmem(str, 1+string_length, root);
  return string_length;
}

typedef struct {
  long row_iters;
  long final_iters;
  long row_nbytes;
} collect_strat;

static MPP4_NOWARN collect_strat
make_collect_strat (long dst_nbytes, long max_work, const long count[], int row_len)
{
  const int my_leader = row_len * (MY_PROC / row_len);

  collect_strat s = {
    .row_iters = 0, .final_iters = 0, .row_nbytes = 0
  };

  // must compute our row size and max of all rows:
  long max_row_nbytes = 0;
  for (int leader = 0; leader < PROCS; leader += row_len) {
    long nbytes = 0;
    for (int pe = leader; pe < MIN(leader + row_len, PROCS); ++pe) {
      nbytes += count[pe];
    }
    if (my_leader == leader)
      s.row_nbytes = nbytes;
    max_row_nbytes = MAX(max_row_nbytes, nbytes);
  }
  s.row_iters   = ceil(max_row_nbytes / (double)max_work);
  s.final_iters = ceil(dst_nbytes     / (double)max_work);

  s.row_iters   = MAX(s.row_iters,   1);
  s.final_iters = MAX(s.final_iters, 1);

  //mprint(0, 0, "row_iters %5ld  final_iters %5ld\n", s.row_iters, s.final_iters);

  return s;
}

// collects (in-order) each src from each PE
// src_nbytes _not_ assumed to be equal on each PE
// results go into dst on root
// the dst_nbytes value on root will be broadcast to each PE as part of the setup
// so the value on other PEs doesn't matter
// truncation may occur
// returns number of bytes gathered or -1 if error

ssize_t mpp_buffered_collect (void *dst_in, size_t dst_nbytes,
                              const void *src_in, size_t src_nbytes, const int root)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  mpp_barrier(1);
  actimer_start(tm_collect, BASE_DETAIL);

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%d", root);
  }

  if (root < 0 || root >= PROCS) {
    mprint(MY_PROC, 0, "invalid root %d\n", root);
    mpp_exit(1);
  }
  const bool is_root = (root == MY_PROC);

  // Step 1. Broadcast dst_nbytes from root
  dst_nbytes = mpp_accum_long(is_root ? dst_nbytes : 0);
  mprint(0, DEBUG, "dst_nbytes is  %zd\n", dst_nbytes);

  uint8_t *dst = is_root ? dst_in : NULL;
  const uint8_t *src = src_in;
  long nerr = 0;

  // Step 2a. Allocate local arrays for counts and offsets
  long *count  = calloc(  PROCS, sizeof(*count) );
  long *offset = calloc(1+PROCS, sizeof(*offset));

  nerr = 0;
  if (NULL == count)   nerr++;
  if (NULL == offset)  nerr++;
  nerr = mpp_accum_long(nerr);
  if (nerr > 0) {
    mprint(0, 0, "ERROR(1): failed allocation (nerr %ld)\n", nerr);
    goto END_OF_ROUTINE;
  }

  // Step 2b. Distribute per-PE src_nbytes to all PEs and compute counts
  {
    // Note: use of (library internal) symmetric scratch space
    long *Work     = mpp_scratch_lock();
    long  max_work = mpp_scratch_nbytes() / sizeof(*Work);
    
    if (PROCS > max_work) {
      mprint(0, 0, "insufficient control space (%ld > %ld)\n", PROCS, max_work);
      ++nerr;
      goto END_OF_ROUTINE;
    }
    
    mpp_allgather_long(Work, PROCS, src_nbytes);
    // save counts
    for (long i = 0; i < PROCS; i++)
      count[i] = Work[i];
    
    mpp_scratch_unlock();  // mark scratch as available
    Work     = NULL;
    max_work = 0;
  }
  // now all PEs have counts

  // Step 2c. Compute offsets, truncating as necessary
  offset[0] = 0;
  for (long i = 0; i < PROCS; i++) {
    offset[i+1] = MIN(offset[i] + count[i], dst_nbytes);
  }
  dst_nbytes = offset[PROCS];
  mprint(0, DEBUG, "dst_nbytes now %zd\n", dst_nbytes);

  // recompute counts (accounts for truncation)
  for (long i = 0; i < PROCS; i++) {
    count[i] = offset[i+1] - offset[i];
  }
  src_nbytes = count[MY_PROC];  // remember #bytes we actually will contribute

#if MPP_USE_SHMEM
  {
    // we use our (library internal) symmetric scratch space to buffer received data
    uint8_t *Work     = NULL;
    long     max_work = 0;

    const int max_active_pes = 1024;

    if (PROCS > (5*max_active_pes)) {  // more scalable algorithm for larger cases, but requires scratch space
      const int  row_len   = 1 + sqrt(PROCS);
      const bool is_leader = 0 == (MY_PROC % row_len);
      const int  my_leader = row_len * (MY_PROC / row_len);

      uint8_t *row_dst      = NULL;
      uint8_t *row_dst_save = NULL;

      // we need a strategy to determine allocations and iterations below
      const collect_strat strat =
        make_collect_strat(dst_nbytes, mpp_scratch_nbytes(), count, row_len);

      if (0 && (is_leader || MY_PROC >= (PROCS-row_len)))
        mprint(MY_PROC, 0, "row_len %6d  is_leader %d  my_leader %6d\n", row_len, is_leader, my_leader);
      
      // Step 3a. row leaders allocate space for our row destination
      if (is_leader) {
        row_dst = calloc(strat.row_nbytes, 1);
        if (NULL == row_dst)  ++nerr;
        row_dst_save = row_dst;
      }
      nerr = mpp_accum_long(nerr);
      if (nerr > 0) {
        // cleanup
        free(row_dst_save);
        row_dst = row_dst_save = NULL;
        goto SHMEM_SIMPLE;  // fallback
      }

      // acquire the symmetric scratch we need
      Work     = mpp_scratch_lock();
      max_work = mpp_scratch_nbytes();
      
      // Step 3b. all rows push to leader
      {
        int which_pe = my_leader;
        
        long iters = strat.row_iters;
        while (iters-- > 0) {
          long work_idx = 0;  // index into Work[]
        
          for (; which_pe < MIN(my_leader + row_len, PROCS); ++which_pe) {
            long nbytes = MIN(count[which_pe], max_work - work_idx);
          
            if (0 == nbytes)
              continue;  // nothing to do
          
            if (MY_PROC == which_pe) {
              mprint(MY_PROC, DEBUG, "mpp_put of %6ld bytes to %5d\n", nbytes, my_leader);
              mpp_put(&Work[work_idx], src, nbytes, my_leader);
              // local, per-PE book-keeping
              src += nbytes;
            }
            work_idx         += nbytes;  // per-row book-keeping
            offset[which_pe] += nbytes;
            count [which_pe] -= nbytes;
            if (work_idx >= max_work) {
              break;  // stop this iteration of puts (and don't increment which_pe)
            }
          }
          mpp_barrier(1);

          // row leader gathers from work into output array (row_dst)
          if (is_leader && work_idx > 0) {
            memcpy(row_dst, &Work[0], work_idx);
            row_dst += work_idx;
          }

          mpp_barrier(1);
        }
      }
      
      // modify offset, counts to reflect current status:
      //
      // fix my row first:
      for (int pe = -1 + MIN(my_leader + row_len, PROCS); pe > my_leader; --pe) {
        long c = offset[pe] - offset[pe-1];
        offset[pe]         = offset[pe-1];
        count [pe]         = 0;
        count [my_leader] += c;
      }
      // my leader only:
      long o = (my_leader > 0) ? (offset[my_leader - 1] + count[my_leader - 1]) : 0;
      long c = offset[my_leader] - o;
      offset[my_leader]  = o;
      count [my_leader] += c;
      //
      // all other rows just accumulate counts to their leader:
      for (int leader = 0; leader < PROCS; leader += row_len) {
        if (my_leader == leader)
          continue;
        
        for (int pe = 1 + leader; pe < MIN(leader + row_len, PROCS); ++pe) {
          count [leader] += count[pe];
          count [pe]      = 0;
          offset[pe]      = offset[leader];
        }
      }
      // restore row_dst
      row_dst = row_dst_save;
      // src now irrelevant
      src = NULL;

      // Step 3c. all row leaders push to root (Note: root _could_ be a row leader)
      {
        int which_leader = 0;

        long iters = strat.final_iters;
        while (iters-- > 0) {
          long work_idx = 0;  // index into Work[]
            
          for (; which_leader < PROCS; which_leader += row_len) {
            long nbytes = MIN(count[which_leader], max_work - work_idx);
          
            if (0 == nbytes)
              continue;  // nothing to do
            
            if (MY_PROC == which_leader) {
              mprint(MY_PROC, DEBUG, "mpp_put of %6ld bytes to %5d\n", nbytes, root);
              mpp_put(&Work[work_idx], row_dst, nbytes, root);
              // local, per-leader book-keeping
              row_dst += nbytes;
            }
            work_idx             += nbytes;  // global book-keeping
            offset[which_leader] += nbytes;
            count [which_leader] -= nbytes;
            if (work_idx >= max_work) {
              break;  // stop this iteration of puts (and don't increment which_leader)
            }
          }
          mpp_barrier(1);

          // root gathers from work into output array
          if (is_root && work_idx > 0) {
            memcpy(dst, &Work[0], work_idx);
            dst += work_idx;
          }

          mpp_barrier(1);
        }
      }
      
      // cleanup
      free(row_dst_save);
      row_dst = row_dst_save = NULL;

      goto SHMEM_DONE;  // success
    }
    
  SHMEM_SIMPLE:  // for small cases or else a fall-back
    
    // acquire the symmetric scratch we need
    Work     = mpp_scratch_lock();
    max_work = mpp_scratch_nbytes();
    max_work = MIN(max_work, 1L<<24);  // we don't want too much stuff in-flight (right?)
    
    int which_pe = 0;
    while (1) {
      int  active_pes     = 0;  // we keep going while any PE has data remaining
      long work_idx       = 0;  // index into Work[]

      // Note: We must keep count[]/offset[] should be kept consistent over all PEs
      //       so that the global book-keeping works.
      
      // PEs push to root
      for (; which_pe < PROCS; which_pe++) {
        long nbytes = MIN(count[which_pe], max_work - work_idx);
        
        if (0 == nbytes)
          continue;  // nothing to do
        active_pes++;  // global control
        
        if (MY_PROC == which_pe) {
          //mprint(MY_PROC, DEBUG, "mpp_put of %6ld bytes\n", nbytes);
          mpp_put(&Work[work_idx], src, nbytes, root);
          // local, per-PE book-keeping
          src += nbytes;
        }
        work_idx         += nbytes;  // global book-keeping
        offset[which_pe] += nbytes;
        count [which_pe] -= nbytes;
        if (active_pes >= max_active_pes || work_idx >= max_work)
          break;  // stop this iteration of puts (and don't increment which_pe)
      }
      mpp_barrier(1);

      if (0 == active_pes) {
        mprint(0, DEBUG, "complete (which_pe %d)\n", which_pe);
        break;  // all done
      }
      
      mprint(root, DEBUG, "root continuing to memcpy stage (which_pe now %d)\n", which_pe);
      
      // root gathers from work into output array
      if (is_root) {
        memcpy(dst, &Work[0], work_idx);
        dst += work_idx;
      }

      mpp_barrier(1);
    }

  SHMEM_DONE:

    if (Work) {
      // release scratch
      mpp_scratch_unlock();
      Work     = NULL;
      max_work = 0;
    }
  }

#elif MPP_USE_MPI
  {
    MPI_Comm mpi_comm = MPP_COMM_CURR.internal->mpi_comm;

    int *int_count  = calloc(PROCS, sizeof(int));
    int *int_offset = calloc(PROCS, sizeof(int));

    // We'll use Gatherv
    // but we have to check for offset out of range... (MPI only allows for int*)
    if (offset[PROCS] > (long)INT_MAX) {
      mprint(0, 0, "ERROR(3): exceeded INT_MAX with MPI_Gatherv\n");
      nerr = 1;
      goto AFTER_GATHERV;
    }

    nerr = 0;
    if (NULL == int_count )  nerr++;
    if (NULL == int_offset)  nerr++;
    nerr = mpp_accum_long(nerr);
    if (nerr > 0) {
      mprint(0, 0, "ERROR(2): failed allocation (nerr %ld)\n", nerr);
      goto AFTER_GATHERV;
    }

    for (long i = 0; i < PROCS; i++)  int_count [i] = count [i];
    for (long i = 0; i < PROCS; i++)  int_offset[i] = offset[i];
    
    MPI_Gatherv(src,                 // my source buffer
                int_count[MY_PROC],  // my send count
                MPI_CHAR,            // send datatype
                dst,                 // dst (only on root)
                int_count,           // arr of receive counts (only on root)
                int_offset,          // arr of receive locations (only on root)
                MPI_CHAR,            // recv datatype
                root,                // root PE
                mpi_comm);           // communicator

  AFTER_GATHERV:
    free(int_count);    int_count  = NULL;
    free(int_offset);   int_offset = NULL;
  }
  
#else  // uniprocessor/NULL
  if (PROCS > 1) {
    mprint(SELF, 0, "collect not possible in this mode\n");
    mpp_exit(1);
  }
  if (is_root) {
    memcpy(&dst[offset[MY_PROC]], src, count[root]);
  }

#endif
  
 END_OF_ROUTINE:
  
  free(count);    count  = NULL;
  free(offset);   offset = NULL;

  actimer_stop(tm_collect, BASE_DETAIL, 
                src_nbytes + (is_root ? dst_nbytes : 0));

  if (nerr > 0)
    return -1;
  else
    return dst_nbytes;
}

// distributes data in src from root to dst on each PE
// data is distributed in-order
// each PE takes <= dst_nbytes (can vary across PEs)
// truncation occurs if sum(dst_nbytes) < src_nbytes
// return value is the number of the bytes distributed to the calling PE

ssize_t mpp_buffered_distribute (void *dst_in, size_t dst_nbytes,
                                 void *src_in, size_t src_nbytes, int root)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  mpp_barrier(1);
  actimer_start(tm_distribute, BASE_DETAIL);

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%d", root);
  }

  if (root < 0 || root >= PROCS) {
    mprint(MY_PROC, 0, "invalid root %d\n", root);
    mpp_exit(1);
  }

  // broadcast src_nbytes from root
  if (MY_PROC != root)
    src_nbytes = 0;
  src_nbytes = mpp_accum_long(src_nbytes);
  mprint(0, DEBUG, "src_nbytes is  %zd\n", src_nbytes);

  uint8_t *dst = dst_in;
  uint8_t *src = src_in;
  long i, nerr=0;

  // allocate local arrays for counts and offsets
  long *count  = calloc(  PROCS, sizeof(*count) );
  long *offset = calloc(1+PROCS, sizeof(*offset));  // Note: must be signed

  nerr = 0;
  if (NULL == count)  nerr++;
  if (NULL == offset)  nerr++;
  nerr = mpp_accum_long(nerr);
  if (nerr > 0) {
    mprint(0, 0, "ERROR(1): failed allocation (nerr %ld)\n", nerr);
    goto END_OF_ROUTINE;
  }

  // distribute per-PE dst_nbytes to all PEs
  {
    // Note: use of (library internal) symmetric scratch space
    long *work = mpp_scratch_lock();
    long chunk = mpp_scratch_nbytes() / sizeof(*work);
    
    if (PROCS > chunk) {
      mprint(0, 0, "insufficient control space (%ld > %ld)\n", PROCS, chunk);
      sleep(1);
      mpp_exit(1);
    }

    mpp_allgather_long(work, PROCS, dst_nbytes);
    // save counts
    for (i = 0; i < PROCS; i++)
      count[i] = work[i];

    mpp_scratch_unlock();  // mark scratch as available
  }
  // now all PEs have counts
  
  // compute offsets, truncating as necessary
  offset[0] = 0;
  for (i = 0; i < PROCS; i++) {
    offset[i+1] = MIN(offset[i] + count[i], src_nbytes);
  }
  src_nbytes = offset[PROCS];
  mprint(0, DEBUG, "src_nbytes now %zd\n", src_nbytes);

  // recompute counts (accounts for truncation)
  for (i = 0; i < PROCS; i++) {
    count[i] = offset[i+1] - offset[i];
  }
  // remember #bytes we will actually get
  dst_nbytes = count[MY_PROC];
  if (count[MY_PROC] < 0) {
    mprint(MY_PROC, 1, "WARNING: count %ld < 0\n", count[MY_PROC]);
    dst_nbytes = 0;
  }
  
#if   MPP_USE_SHMEM
  {
    // we use our (library internal) symmetric scratch space to buffer the puts by root
    uint8_t *work     = mpp_scratch_lock();
    long     max_work = mpp_scratch_nbytes();

    max_work = MIN(max_work, 1L<<22);  // we don't want too much stuff in-flight (right?)

    int  which_pe   = 0;
    long src_offset = 0;
    while (src_offset < src_nbytes) {
      // root copies to work space
      long this_work = MIN(max_work, src_nbytes - src_offset);
      if (MY_PROC == root)
        memcpy(&work[0], &src[src_offset], this_work);
      mpp_barrier(1);

      //mprint_np(0, 0, "this_work %8ld  src_offset %8ld  which_pe %4d  src_nbytes %8ld\n", this_work, src_offset, which_pe, src_nbytes);

      // active PEs get from root
      for (; which_pe < PROCS; which_pe++) {
        long nbytes = count[which_pe];
        if (nbytes <= 0)
          continue;  // nothing to do

        nbytes = MIN(nbytes, this_work - (offset[which_pe] - src_offset));
        if (nbytes < 0) {
          mprint_np(which_pe, 0, "WARNING: unexpected case  nb %ld  tw %ld  of %ld  so %ld\n",
                     nbytes, this_work, offset[which_pe], src_offset);
          break;  // stop this iteration of gets (and don't increment which_pe)
        }

        //mprint_np(0, 0, "  pe %4d  offset %8ld  nbytes %8ld\n", which_pe, offset[which_pe], nbytes);

        if (MY_PROC == which_pe) {
          mpp_get(&dst[0], &work[offset[which_pe] - src_offset], nbytes, root);
          dst += nbytes;
        }
        offset[which_pe] += nbytes;
        count [which_pe] -= nbytes;
        if (count[which_pe] > 0)
          break;  // stop this iteration of gets (and don't increment which_pe)
      }
      src_offset += this_work;
      mpp_barrier(1);
    }

    // mark scratch as available
    mpp_scratch_unlock();
  }

#elif MPP_USE_MPI
  {
    MPI_Comm mpi_comm = MPP_COMM_CURR.internal->mpi_comm;
  
    int *int_count  = calloc(PROCS, sizeof(int));
    int *int_offset = calloc(PROCS, sizeof(int));

    // We'll use Scatterv
    // but we have to check for offset out of range... (MPI only allows for int*)
    if (offset[PROCS] > (long)INT_MAX) {
      mprint(0, 0, "ERROR(3): exceeded INT_MAX with MPI_Scatterv\n");
      nerr = 1;
      goto AFTER_SCATTERV;
    }

    nerr = 0;
    if (NULL == int_count)  nerr++;
    if (NULL == int_offset)  nerr++;
    nerr = mpp_accum_long(nerr);
    if (nerr > 0) {
      mprint(0, 0, "ERROR(2): failed allocation (nerr %ld)\n", nerr);
      goto AFTER_SCATTERV;
    }

    for (i = 0; i < PROCS; i++)  int_count [i] = count [i];
    for (i = 0; i < PROCS; i++)  int_offset[i] = offset[i];
    
    MPI_Scatterv(src,                 // root source buffer
                  int_count,           // arry of send counts (only on root)
                  int_offset,          // array of send locations (only on root)
                  MPI_CHAR,            // send datatype
                  dst,                 // my destination buffer
                  int_count[MY_PROC],  // my receive count
                  MPI_CHAR,            // recv datatype
                  root,                // root PE
                  mpi_comm);          // communicator

  AFTER_SCATTERV:
    if (NULL != int_count) {
      free(int_count);
      int_count = NULL;
    }
    if (NULL != int_offset) {
      free(int_offset);
      int_offset = NULL;
    }
  }
    
#else  // uniprocessor/NULL
  if (PROCS > 1) {
    mprint(SELF, 0, "distribute not possible in this mode\n");
    mpp_exit(1);
  }
  if (MY_PROC == root) {
    memcpy(dst, &src[offset[MY_PROC]], count[root]);
  }

#endif

 END_OF_ROUTINE:

  if (NULL != count) {
    free(count);
    count = NULL;
  }
  if (NULL != offset) {
    free(offset);
    offset = NULL;
  }

  actimer_stop(tm_distribute, BASE_DETAIL,
                dst_nbytes + ((MY_PROC == root) ? src_nbytes : 0));

  if (nerr > 0)
    return -1;
  else
    return dst_nbytes;
}

// Buffered send and recv
// Send/recv nbytes
// From src to dst on remote_pe
// supported PE states:
//   do nothing - dst==src==NULL or remote_pe invalid
//   sender     - src non-NULL, dst==NULL, nbytes >= 0
//   receiver   - dst non-NULL, src==NULL, nbytes >= 0
//   both       - src, dst non-NULL, nbytes >= 0, remote_pe==MY_PROC

ssize_t mpp_buffered_send_recv (void *dst_in, void *src_in, ssize_t nbytes, int remote_pe)
{
  uint8_t  *dst         = dst_in;  // allows for pointer arithmetic below
  uint8_t  *src         = src_in;  // allows for pointer arithmetic below
  long      error_count = 0;
  bool      is_sender   = false;
  bool      is_receiver = false;
  ssize_t   send_count  = 0;  // will set (on senders) to bytes left to send
  ssize_t   recv_count  = 0;  // total bytes received (<= nbytes)

  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  mpp_barrier(1);

  // assign roles to PEs
  if (remote_pe >= 0 && remote_pe < PROCS && nbytes >= 0) {
    // self send/recv
    if (remote_pe == MY_PROC) {
      if (NULL != dst && NULL != src) {
        is_sender = is_receiver = true;
      }
      else {
        mprint(MY_PROC, 0, "ERROR: bogus self send/recv - dst %p src %p\n", dst, src);
        error_count++;
      }
    }
    // non-self send/recv
    else {
      if      (NULL != dst && NULL != src) {
        mprint(MY_PROC, 0, "ERROR: dst %p and src %p cannot both be set for remote_pe %d\n",
                dst, src, remote_pe);
        error_count++;
      }
      else if (NULL == dst && NULL == src) {
        mprint(MY_PROC, 0, "ERROR: one of dst %p and src %p must be set for remote_pe %d\n",
                dst, src, remote_pe);
        error_count++;
      }
      else if (NULL != dst) {
        is_receiver = true;
      }
      else if (NULL != src) {
        is_sender   = true;
      }
      else {
        // shouldn't happen...
        mprint(MY_PROC, 0, "ERROR: fatal error for dst %p  src %p  remote_pe %d\n",
                dst, src, remote_pe);
        error_count++;
      }
    }
  }

  error_count = mpp_accum_long(error_count);
  if (error_count > 0) {
    mprint(0, 0, "ERROR: %ld setup errors in %s\n", error_count, __func__);
    return -2;
  }

  if (is_sender)
    send_count = nbytes;  // bytes left to send

#if   MPP_USE_SHMEM
  // compute max over bytes to send:
  long max_send_count = mpp_max_long(send_count);

  // we need symmetric scratch space
  char   *tot_buf        = mpp_scratch_lock();
  ssize_t tot_buf_nbytes = mpp_scratch_nbytes();

  // every transfer will have a header of || byte count || source PE ||
  ssize_t send_header[2];
  ssize_t recv_header[2];

  char   *data_buf        = &tot_buf[ sizeof(send_header) ];
  ssize_t data_buf_nbytes =  tot_buf_nbytes - sizeof(send_header);

  // compute total iterations
  long iter_count = ceil(max_send_count / (double)data_buf_nbytes);

  long i;

  for (i = 0; i < iter_count; i++) {
    // all PEs reset their buffer
    recv_header[0] =  0;  // no data bytes
    recv_header[1] = -1;  // bogus PE
    memcpy(tot_buf, recv_header, sizeof(recv_header));
    mpp_barrier(1);  // all must synch

    // senders push header then data
    if (is_sender) {
      long to_send = MIN(send_count, data_buf_nbytes);

      if (to_send > 0) {
        // header
        send_header[0] = to_send;
        send_header[1] = MY_PROC;
        mpp_putmem(tot_buf, send_header, sizeof(send_header), remote_pe);
        
        // data
        mpp_putmem(data_buf, src, to_send, remote_pe);
        // decrement send count
        send_count -= to_send;
        src += to_send;
      }
    }
    mpp_barrier(1);  // all must synch

    if (is_receiver) {
      // grab header
      memcpy(recv_header, tot_buf, sizeof(recv_header));
      // limit to space remaining
      long to_recv = MIN(recv_header[0], nbytes - recv_count);

      // check for PE match
      if (to_recv > 0 && remote_pe != recv_header[1]) {
        mprint(MY_PROC, 0, "ERROR: expected to recv from PE %d != %zd\n",
                remote_pe, recv_header[1]);
        error_count++;
        to_recv = 0;  // don't receive
      }

      if (to_recv > 0) {
        // data
        memcpy(dst, data_buf, to_recv);
        // increment receive count
        recv_count += to_recv;
        dst += to_recv;
      }
    }
    mpp_barrier(1);  // all must synch
  }
  mpp_scratch_unlock();  // mark scratch as available

#elif MPP_USE_MPI
#if 0  // to test MPI looping:
#undef  MPP_INT_CHUNK
#define MPP_INT_CHUNK (1L<<20)
  mprint(0, 0, "WARNING: testing small MPP_INT_CHUNK %ld\n", MPP_INT_CHUNK);
#endif

  MPI_Comm   mpi_comm = MPP_COMM_CURR.internal->mpi_comm;
  MPI_Status status;
  const int  meta_tag = 0x3c;
  const int  data_tag = 0x5a;
  int        ret      = 0;

  // MPI doesn't have native support for ssize_t, so we use 'long long'
  long long my_byte_count = 0;

  // three cases follow:
  // 
  // 1. self send/recv
  //
  if      (is_sender && is_receiver) {
    if (send_count > 0 && dst != src)
      memcpy(dst, src, send_count);
    recv_count = send_count;  // set correct return value
  }
  //
  // 2. receiver
  //
  else if (is_receiver) {
    // a. receive byte count from sender
    ret = MPI_Recv(&my_byte_count, 1, MPI_LONG_LONG, remote_pe, meta_tag, mpi_comm, &status);
    if (ret) {
      mprint(MY_PROC, 0, "ERROR: fatal error in MPI_Recv, setup for send/recv - %d\n", ret);
      mpp_exit(1);
    }
    
    // b. loop on receiving
    while (my_byte_count > 0) {
      long chunk     = MIN(my_byte_count, MPI_INT_CHUNK);
      int  mpi_count = 0;

      ret = MPI_Recv(dst, chunk, MPI_UNSIGNED_CHAR, remote_pe, data_tag, mpi_comm, &status);
      if (ret) {
        mprint(MY_PROC, 0, "ERROR: fatal error in MPI_Recv for %ld bytes - %d\n", chunk, ret);
        mpp_exit(1);
      }
      ret = MPI_Get_count(&status, MPI_UNSIGNED_CHAR, &mpi_count);
      if (ret) {
        mprint(MY_PROC, 0, "ERROR: fatal error in MPI_Get_count - %d\n", ret);
        mpp_exit(1);
      }
      if (chunk != mpi_count) {
        mprint(MY_PROC, 0, "ERROR: expected %ld bytes, received %d\n", chunk, mpi_count);
        mpp_exit(1);
      }
      recv_count    += chunk;  // increment receive count
      dst           += chunk;  // increment dst buffer
      my_byte_count -= chunk;  // decrement loop control
    }
  }
  //
  // 3. sender
  //
  else if (is_sender) {
    // b. send byte count to receiver
    my_byte_count = send_count;
    ret = MPI_Send(&my_byte_count, 1, MPI_LONG_LONG, remote_pe, meta_tag, mpi_comm);
    if (ret) {
      mprint(MY_PROC, 0, "ERROR: fatal error in MPI_Send, setup for send/recv - %d\n", ret);
      mpp_exit(1);
    }

    // b. loop on sending
    while (my_byte_count > 0) {
      long chunk = MIN(my_byte_count, MPI_INT_CHUNK);

      ret = MPI_Send(src, chunk, MPI_UNSIGNED_CHAR, remote_pe, data_tag, mpi_comm);
      if (ret) {
        mprint(MY_PROC, 0, "ERROR: fatal error in MPI_Send for %ld bytes - %d\n", chunk, ret);
        mpp_exit(1);
      }
      send_count    -= chunk;  // decrement send_count
      src           += chunk;  // increment src buffer
      my_byte_count -= chunk;  // decrement loop control
    }
  }

#else  // uniprocessor/NULL
  if (is_sender && send_count > 0) {
    if (remote_pe == MY_PROC) {
      if (dst != src) {
        //printf("memcpy of %ld items from %p to %p\n", send_count, src, dst);
        memcpy(dst, src, send_count);
      }
      recv_count = send_count;  // set correct return value
    }
    else {
      mprint(MY_PROC, 0, "ERROR: cannot send/recv to a remote pe (%d) in uniprocessor case\n",
              remote_pe);
      error_count++;
    }
  }

#endif  // END: Shmem, MPI, uniprocessor

  // see if we encountered errors during the exchanges (also, implicit barrier)
  error_count = mpp_accum_long(error_count);
  if (error_count > 0) {
    mprint(0, 0, "ERROR: %ld data transfer errors in %s\n", error_count, __func__);
    return -1;
  }

  return recv_count;
}
