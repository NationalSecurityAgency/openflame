#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#include <loom.h>  // note: this module requires loom to be initialized by the user

#define DEBUG 5

#define NPROC_BITS(X) (64 - _leadz((X)-1))  // Number of high bits to sort on

#ifndef DEFAULT_USORT_SCRATCH_PER_TD
// have to experiment but half of L3 (when muliplied by TDs) can be good...
#define DEFAULT_USORT_SCRATCH_PER_TD  (1L<<19)
#endif

#ifndef MAX_ITEM_SIZE
#define MAX_ITEM_SIZE  512  // in bytes
#endif

// this is just a rule-of-thumb for performance reasons
// (esp. if we have a fair number of loom threads for usort
#define MIN_USORT_MASK_BITS 6

#define DEFAULT_OOP_BUF_SZ  (1L<<20)   // bytes
#define DEFAULT_OOP_PER_PE  (1L<<12)   // bytes
#define MIN_OOP_BUF_SZ      1024L      // bytes

#define SMALL_HOLE          (1L<<15)   // items - at this size we don't bother computing stats
#define LARGE_HOLE          (1L<<20)   // items - we'll try a large hole if stat fcn not available

#define FEW_PROCS  64L

enum atomic_op_e {
  op_fetch, op_set, op_fadd
};

static long atomic_op (sortnp_t *sorter, enum atomic_op_e op, long val, int pe)
{
#if 1
  // we use a single symmetric location because OpenShmem 1.x does not support
  // symmetric heap allocations on PE subsets
  static long Symm_location = 0;
  long *Ptr = &Symm_location;

#else
  // might be used as a symmetric target in future (depends on shmalloc on subsets)
  long *Ptr = &(sorter->recv_items);
  
#endif
  
  switch (op) {
    case op_fetch:
      // Note: val unused in this case
      return mpp_long_fetch(Ptr, pe);
      break;

    case op_set:
      mpp_long_set(Ptr, val, pe);
      return 0;
      break;

    case op_fadd:
      return mpp_long_fadd(Ptr, val, pe);
      break;
  }

  mpp_exit(1);
}

static void make_perm (long n, int *perm, xors_t *rd)
{
  // exchange algorithm
  long i, j, k;

  perm[0] = 0;
  for (i = 1; i < n; i++) {
    j = xorspp2(rd) % (i+1);
    if (j < i) {
      k = perm[j];
      perm[j] = i;
      perm[i] = k;
    }
    else {
      perm[i] = i;
    }
  }
}

int64_t
mpp_sortnp_create_expert (sortnp_opt_t opt, sortnp_t **sorter_out)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  int64_t ret          = 0;
  int64_t error_count  = 0;

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%ld %zd %ld %zd %zd %zd %ld %d %d %d %d",
                    opt.max_items, opt.item_sz, opt.start_bit, opt.usort_scratch_sz,
                    opt.oop_buf_sz, opt.max_msg_sz, opt.max_hole_items,
                    opt.pe_count, opt.td_count, opt.comms_td_count, opt.use_put_nb);
  }
  
  *sorter_out = NULL;
  
  sortnp_t *sorter = calloc(1, sizeof(sortnp_t));
  mpp_assert(NULL != sorter);

  if (opt.pe_count <= 0)
    opt.pe_count = PROCS;

  if (opt.pe_count <= 1)
    goto DONE;  // nothing to do, really...

  if (!loom_exists())
    error_count++;
  error_count = mpp_accum_long(error_count);
  if (error_count) {
    mprint_all(0, "ERROR: loom and mpp util must be properly initialized first\n");
    ret = USORT_NOLOOM;
    goto DONE;
  }
  if (opt.td_count <= 0)
    opt.td_count = loom_warp_size();

  // if necessary, set default scratch size(s):
  if (opt.usort_scratch_sz <= 0)
    opt.usort_scratch_sz = opt.td_count * DEFAULT_USORT_SCRATCH_PER_TD;
  if (opt.oop_buf_sz <= 0) {
    opt.oop_buf_sz = MIN(DEFAULT_OOP_BUF_SZ, opt.max_items * opt.item_sz * 0.25);  // not too large
    opt.oop_buf_sz = MAX(opt.oop_buf_sz, opt.pe_count * DEFAULT_OOP_PER_PE);       // enough per PE
    
    // if max_msg_sz set, make sure opt.oop_buf_sz roughly supports it
    if (opt.max_msg_sz > 0 && (opt.max_msg_sz * opt.pe_count) > opt.oop_buf_sz)
      opt.oop_buf_sz = opt.max_msg_sz * opt.pe_count;
  }
  opt.oop_buf_sz = MAX(opt.oop_buf_sz, MIN_OOP_BUF_SZ);  // enforce a reasonable min

  // setup and create usort:
  uint64_t mask[MAX_ITEM_SIZE/sizeof(uint64_t)] = { 0 };
  mpp_assert(opt.item_sz <= MAX_ITEM_SIZE);
  int nproc_bits = NPROC_BITS(opt.pe_count);
  {  // TODO: test extensively...
    int word = opt.start_bit >> 6;
    // for simplicity, our implementation (for now) must stay within a word
    int max_bits = 64 - (opt.start_bit & 0x3f);
    mpp_assert(nproc_bits <= max_bits);
    int mask_bits;
    mask_bits = MAX(nproc_bits, MIN_USORT_MASK_BITS);  // expand if needed for performance
    mask_bits = MIN(mask_bits, max_bits);              // but keep within word boundary
    mask[word] = _maskl(mask_bits) >> (opt.start_bit & 0x3f);

    mprint_np(0, DEBUG, "mask: ");
    for (int k = 0; k < (opt.item_sz/sizeof(uint64_t)); k++)
      mprint_np(0, DEBUG, " %016lx", mask[k]);
    mprint_np(0, DEBUG, "  nproc_bits %d\n", nproc_bits);
  }

  ret = usort_create(opt.max_items, opt.item_sz, mask, opt.usort_scratch_sz,
                     USORT_STRICT | USORT_UNSTABLE | USORT_UNIFORM | USORT_DISJOINT |
                     USORT_THREADS(opt.td_count) | USORT_THUMBBITS(nproc_bits),
                     &(sorter->usorter));
  if (ret < 0) {
    error_count++;
  }
  else {
    // record actual scratch amount
    opt.usort_scratch_sz = ret;
  }
  error_count = mpp_accum_long(error_count);
  if (error_count) {
    mprint_all(0, "ERROR: usort_create returned %ld - %s\n", ret, usort_error_string(ret));
    // get a consistent, negative return code:
    ret = mpp_min_long(ret);
    goto DONE;
  }

  // setup for thumb bits (corr. to PEs)
  sorter->thumb_arr = calloc(1 + (1L << nproc_bits), sizeof(uint64_t));
  mpp_assert(NULL != sorter->thumb_arr);

  // if not set by user, compute a sane size of the in-place sorting 'hole'
  if (opt.max_hole_items <= 0) {
    opt.max_hole_items = mpp_sortnp_compute_hole(opt.max_items, opt.pe_count, 1.0e-6);
  }

  // allocate space for the per-PE perm
  sorter->perm = (int *)calloc(opt.pe_count, sizeof(int));
  mpp_assert(NULL != sorter->perm);
  // Note: will be initialized during first sort

  if (opt.comms_td_count < 1) {           // if user didn't specify comms tds then...
    if (MPP_THREAD_MULTIPLE == mpp_thread_get_level())
      opt.comms_td_count = opt.td_count;  // ..use all when possible
    else
      opt.comms_td_count = 1;             // ..else, single-threaded
  }
  opt.comms_td_count = MAX(1, opt.comms_td_count);
  opt.comms_td_count = MIN(opt.td_count, opt.comms_td_count);

DONE:
  // save params as needed
  sorter->max_items        = opt.max_items;
  sorter->item_sz          = opt.item_sz;
  sorter->max_put_items    = -1;
  sorter->usort_scratch_sz = opt.usort_scratch_sz;
  sorter->oop_buf_sz       = opt.oop_buf_sz;
  sorter->max_hole_items   = opt.max_hole_items;
  //sorter->recv_items       = 0;  // removed pending future OpenShmem spec
  sorter->pe_count         = opt.pe_count;
  sorter->td_count         = opt.td_count;
  sorter->comms_td_count   = opt.comms_td_count;
  sorter->use_put_nb       = opt.use_put_nb;
  sorter->perm_is_init     = false;  // deferred to first sort

  if (opt.max_msg_sz > 0)
    sorter->max_put_items = MAX(1, opt.max_msg_sz / sorter->item_sz);

  *sorter_out = sorter;
  return ret;
}

int64_t
mpp_sortnp_create (int64_t max_items, size_t item_sz, int64_t start_bit,
                   int pe_count, int td_count, sortnp_t **sorter_out)
{
  return mpp_sortnp_create_expert( (sortnp_opt_t)
                                   {   .max_items = max_items,
                                       .item_sz   = item_sz,
                                       .start_bit = start_bit,
                                       .pe_count  = pe_count,
                                       .td_count  = td_count   },
                                   sorter_out);
}

void
mpp_sortnp_info (FILE *fp, sortnp_t *sorter, ssize_t *uss_sz, ssize_t *oop_sz)
{
  if (NULL == sorter) {
    fprintf(fp, "WARNING: sorter is NULL\n");
    return;
  }

  if (NULL != uss_sz)
    *uss_sz = sorter->usort_scratch_sz;
  if (NULL != oop_sz)
    *oop_sz = sorter->oop_buf_sz;
  
  if (NULL != fp) {
    fprintf(fp, "sortnp info:\n");
    fprintf(fp, "  max items %ld  item sz %ld  uss %ld  oop buf sz %ld  max hole items %ld\n",
            sorter->max_items, sorter->item_sz, sorter->usort_scratch_sz,
            sorter->oop_buf_sz, sorter->max_hole_items);
    fprintf(fp, "  max put items %ld  pe count %d  td count %d\n",
            sorter->max_put_items, sorter->pe_count, sorter->td_count);
    fprintf(fp, "  comms tds %d  use_put_nb %d  exp msg sz %ld\n",
            sorter->comms_td_count, sorter->use_put_nb,
            (sorter->pe_count > 0) ? sorter->oop_buf_sz/sorter->pe_count : -1);
    fflush(fp);
  }
}

void
mpp_sortnp_destroy (sortnp_t *sorter)
{
  if (NULL == sorter)
    return;

  if (NULL != sorter->usorter)
    usort_destroy(sorter->usorter);
  free(sorter->perm);
  free(sorter->thumb_arr);

  // hygene (or paranoia?)
  memset(sorter, 0, sizeof(*sorter));
  
  free(sorter);
}

// return the size of hole desired to make probability of dropping an item ~= prob

#if 1

int64_t
mpp_sortnp_compute_hole (int64_t max_items, int pe_count, double drop_prob)
{
  // apply some soundness checks to prob:
  drop_prob = MAX(drop_prob, 1.0e-300);
  drop_prob = MIN(drop_prob, 0.5);

  double p = 1.0/pe_count;
  p = MIN(p, 0.5);  // bound p away from 1.0

  // per-PE drop_probability of a drop:
  //   safely compute  q = 1. - pow(1. - drop_prob, p)
  double q = -expm1(log1p(-drop_prob) * p);

  // normal approximation to binomial
  double sigmas = rtlnorminv(q);
  double var    = pe_count * max_items * p * (1. - p);

  return sigmas * sqrt(var);
}

#else    // no rtlnorminv (or equivalent)

int64_t
mpp_sortnp_compute_hole (int64_t max_items, int pe_count, double drop_prob)
{
  return LARGE_HOLE;
}
#endif

// create a parallel sorter for up to <max_items> items of size <item_sz> bytes
// the field of bits to determine destination PE will be extracted from the HO
// part of the data after skipping <start_bit> bits
//
// Note: this is a collective routine and all PEs better call with identical arguments!!

static int64_t
open_the_hole (void *Data, int64_t data_count, sortnp_t *sorter)
{
  int64_t hole_count = mpp_min_long(sorter->max_items - data_count);
  mpp_assert(hole_count >= 0);

  hole_count = MIN(hole_count, sorter->max_hole_items);
  mpp_assert(hole_count >= 0);

  hole_count = MIN(hole_count, data_count);

  if (hole_count > 0) {
    // move items from top to bottom...
    uint8_t *P = (uint8_t *)Data;
    memcpy(&P[data_count * sorter->item_sz],  // move to the end of the data
           &P[0],                             // move from the top
           hole_count * sorter->item_sz);     // amt is at most size of data
  }

  return hole_count;
}

typedef struct {
  uint8_t *dst;  // remote destination for items
  uint8_t *src;  // local source for items
  int64_t  item_count;
} transfer_t;

// if set, we do remote atomic subtracts to account for dropped items
// local drop correction is arguably more efficient, but it's a good check
// to see that both give the same results...
#define REMOTE_DROP_CORRECTION 0

// no barriers allowed in this code:
static void
Transfer_Data (uint8_t *Data_mem, int64_t limit_idx, uint8_t *oop_mem, sortnp_t *sorter,
               int64_t *total_dropped)
{
  int64_t drop_count   = 0;
  int64_t my_bytes_put = 0;
  int64_t start_pe   = ( loom_thread_id()      * PROCS) / loom_warp_size();
  int64_t stop_pe    = ((loom_thread_id() + 1) * PROCS) / loom_warp_size();

  transfer_t *xfer = calloc(PROCS, sizeof(transfer_t));
  mpp_assert(NULL != xfer);
  
  // I considered 3 ways to limit message size and implemented #2:
  // 1. limit size here, do more atomics, etc.
  // 2. limit size, malloc scratch space to keep track of progress, etc.
  // 3. just limit oop size to get the desired max msg size

  bool more_data;
  do {
    more_data = false;
    
    // Note: we're going to modify values in the thumb_arr
    //       this means threads (for now) can only work on different PEs
    for (int i = start_pe; i < stop_pe; i++) {
      int  remote_pe  = sorter->perm[i];
      bool do_atomic  = false;
      
      // we do all the book-keeping/atomics, only once for each PE
      if (NULL == xfer[i].src) {
        xfer[i].src = &oop_mem[sorter->thumb_arr[remote_pe] * sorter->item_sz];
        xfer[i].item_count = sorter->thumb_arr[1 + remote_pe] - sorter->thumb_arr[remote_pe];
        if (xfer[i].item_count > 0)
          do_atomic = true;
      }
      
      int64_t to_put = xfer[i].item_count;
      
      if (do_atomic) {
        // use atomics to safely send data
        int64_t remote_idx = atomic_op(sorter, op_fadd, to_put, remote_pe);
        if ((remote_idx + to_put) > limit_idx) {
          int64_t to_drop;
          
          // drop beyond limit index, but not more than we have:
          to_drop     = MIN(remote_idx + to_put - limit_idx, to_put);
          to_put     -= to_drop;
          drop_count += to_drop;
#if REMOTE_DROP_CORRECTION
          // we adjust to reflect actual received items, else
          atomic_op(sorter, op_fadd, -to_drop, remote_pe);
          //mprint(MY_PROC, 0, "fixing dropped items %8ld on PE %5d (ret was %ld)\n", -to_drop,
          //remote_pe, ret);
#endif
        }
        // remember dst and items to send
        xfer[i].dst = &Data_mem[remote_idx * sorter->item_sz];
        xfer[i].item_count = to_put;
      }
      
      if (to_put > 0) {
        // if requested, limit our put size
        if (sorter->max_put_items > 0 && to_put > sorter->max_put_items) {
          if (to_put >= (2*sorter->max_put_items))
            to_put = sorter->max_put_items;  // if lots of data left, then send max
          else
            to_put = MIN(to_put, 1 + to_put / 2);  // else send half of what's left
          more_data = true;  // must loop over PEs again
        }

        if (0) {  // intense DEBUG only
          mprint(MY_PROC, DEBUG, "putting %8ld items to %6d from %p to %p\n",
                 to_put, remote_pe,  xfer[i].src, xfer[i].dst);
        }

        if (sorter->use_put_nb)
          mpp_putmem_nb(xfer[i].dst, xfer[i].src, to_put * sorter->item_sz, remote_pe);
        else
          mpp_putmem(   xfer[i].dst, xfer[i].src, to_put * sorter->item_sz, remote_pe);
        
        // update progress
        xfer[i].dst        += to_put * sorter->item_sz;
        xfer[i].src        += to_put * sorter->item_sz;
        my_bytes_put       += to_put * sorter->item_sz;
        xfer[i].item_count -= to_put;
      }
    } // End: loop on PE iterations
    
    // TODO: consider trying a quiet each time through
    
  } while (more_data);

  // cleanup
  free(xfer);
  xfer = NULL;

  // compute number dropped across all threads
  drop_count = Loom_Reduce_Integer(drop_count, LOOM_OP_ADD);
  // just one guy shares the result
  if (0 == loom_thread_id())
    *total_dropped = drop_count;
}
LOOMIFY_PARALLEL(static, Transfer_Data, uint8_t *, Data_mem, int64_t, limit_idx,
                 uint8_t *, oop_mem, sortnp_t *, sorter, int64_t *, total_dropped)

static void
init_perm (sortnp_t *sorter)
{
  mprint(0, DEBUG, "doing perm init for %d\n", sorter->pe_count);
  
  mpp_assert(PROCS == sorter->pe_count);
  mpp_assert(NULL != sorter->perm);
  
  if (PROCS <= FEW_PROCS) {
    // gen the same perm
    xors_t rd = xors_init(PROCS, 0);
    make_perm(PROCS, sorter->perm, &rd);
    // now shift by MY_PROC:
    for (int i = 0; i < PROCS; i++) {
      int j = sorter->perm[i] + MY_PROC;
      sorter->perm[i] = (j < PROCS) ? j : (j - PROCS);
    }
  }
  else {
    // generate independent random perms
    xors_t rd = xors_init(PROCS, MY_PROC);
    make_perm(PROCS, sorter->perm, &rd);
  }

  sorter->perm_is_init = true;
}

// a collective routine where Data must be symmetric and max_msg_sz
// needs to be identical on all PEs
int64_t
mpp_sortnp(void *Data, int64_t data_count, sortnp_t *sorter,
           void *usort_scratch, void *oop_buf)
{
  if (PROCS <= 1)
    return data_count;  // nothing to do, really...

  if (MPP_DEBUG_COLLECTIVES & mpp_debug_get()) {
    mpp_debug_check(__func__, "%p", Data);
    // Note: all other values and pointers need not be identical
  }

  // do some quick runtime checks
  mpp_assert(NULL != sorter);
  mpp_assert(sorter->item_sz > 0);
  mpp_assert(PROCS == sorter->pe_count);
  mpp_assert(loom_warp_size() == sorter->td_count);

  if (false == sorter->perm_is_init)
    init_perm(sorter);

  // alloc space if needed
  bool alloc_usort = false;
  if (NULL == usort_scratch) {
    // TODO: any alignment issues?
    usort_scratch =  malloc(sorter->usort_scratch_sz);
    //posix_memalign(&usort_scratch, 64, sorter->usort_scratch_sz);
    mpp_assert(NULL != usort_scratch);
    alloc_usort = true;
  }
  bool alloc_oop = false;
  if (NULL == oop_buf) {
    // TODO: any alignment issues?
    oop_buf = malloc(sorter->oop_buf_sz);
    //posix_memalign(&oop_buf, 64, sorter->oop_buf_sz);
    mpp_assert(NULL != oop_buf);
    alloc_oop = true;
  }

  // we "open a hole" at the topic so this construct can possibly work without dropping data
  int64 data_idx = open_the_hole(Data, data_count, sorter);

  const int64_t oop_capacity = sorter->oop_buf_sz / sorter->item_sz;  // items which can be stored
  const int64_t n_passes = mpp_max_long(ceil(data_count / (double)oop_capacity));

  mpp_barrier(1);  // paranoia?
  // reset atomic target
  atomic_op(sorter, op_set, 0, MY_PROC);
  mpp_barrier(1);

  if (mprint_get_level() >= DEBUG) {  // reduce mprint_all overhead
    mprint_all(0, "n_passes %ld  hole at %ld items  oop_capacity %ld\n",
               n_passes, data_idx, oop_capacity);
  }

  // each PE now has their data_count items of valid stuff starting at
  // the common location data_idx

  int64_t drop_count = 0;
  for (int64_t k = 0; k < n_passes; k++) {
    // compute data I'll usort and distribute on this pass
    int64_t this_sort_count = MIN(oop_capacity, data_count - k*oop_capacity);
    this_sort_count = MAX(this_sort_count, 0);  // make sure it is non-negative

    //mprint_all(0, "k %3ld  tsc %8ld\n", k, this_sort_count);

    // sort locally on PE bits with results to oop_buf and PE indices to thumb_arr:
    uint8_t *Data_mem = (uint8_t *)Data;
    if (this_sort_count > 0) {
      actimer_start(tm_usort, BASE_DETAIL);
      mpp_profile_t sample = mpp_profile_new();
      
      int64_t ret =
        usort_sort_expert(sorter->usorter, this_sort_count, NULL,
                          &Data_mem[data_idx * sorter->item_sz], oop_buf,
                          usort_scratch, sorter->thumb_arr);
      mpp_profile_stop_named(&sample, PROF_OP_USER(3), "usort", -1,
                             this_sort_count * sorter->item_sz);
      actimer_stop(tm_usort, BASE_DETAIL, this_sort_count * sorter->item_sz);
      if (ret < 0) {
        mprint(MY_PROC, 0, "ERROR: usort_sort_expert %ld - %s\n", ret, usort_error_string(ret));
        mprint(MY_PROC, 0, "tsc %ld  data_idx %ld  item_sz %ld  %p %p %p\n",
               this_sort_count, data_idx, sorter->item_sz, oop_buf, usort_scratch, sorter->thumb_arr);
        mpp_exit2(1, 1.0e7);
      }
      mpp_assert(ret == this_sort_count);
    }
    mpp_barrier(1);  // all usorts must be complete before any puts can happen

    // we cannot write past the space we just opened or the max capacity of our array:
    int64_t limit_idx = MIN(data_idx + oop_capacity, sorter->max_items);
    
    if (this_sort_count > 0) {
      uint8_t *oop_mem     = (uint8_t *)oop_buf;
      int64_t  new_dropped = 0;
      
      actimer_start(tm_sortnp_xfer, BASE_DETAIL);
      loom_enqueue_parallel(sorter->comms_td_count,
                            LOOM_TASK(Transfer_Data, Data_mem, limit_idx,
                                      oop_mem, sorter, &new_dropped));
      loom_wait();
      drop_count += new_dropped;
      actimer_stop(tm_sortnp_xfer, BASE_DETAIL, 0);
    }
    data_idx += oop_capacity;  // Note: must maintain symmetry!!

    // Note: barrier required to be sure non-blocking puts are complete
    //       and hence source buffer can be re-used
    mpp_barrier(1);

#if 0 == REMOTE_DROP_CORRECTION
    // in this case fix locally
    long my_recv_items = atomic_op(sorter, op_fetch, -1, MY_PROC);
    if (my_recv_items > limit_idx)
      atomic_op(sorter, op_set, limit_idx, MY_PROC);
#endif      
  }

  // cleanup (if needed)
  if (alloc_usort)
    free(usort_scratch);
  if (alloc_oop)
    free(oop_buf);

  // how many items did I end up with?
  int64_t out_count = atomic_op(sorter, op_fetch, -1, MY_PROC);
  if (out_count > sorter->max_items) {
    mprint(MY_PROC, 0, "ERROR: out %ld is too big (> %ld)\n", out_count, sorter->max_items);
    out_count = sorter->max_items;
    mpp_exit2(1, 1.0e7);
  }

  if (mprint_get_level() >= DEBUG) {
    // debug / info
    mprint_all(0, "drop_count %ld\n", drop_count);
    drop_count = mpp_accum_long(drop_count);
    if (drop_count > 0)
      mprint_np(0, 0, "internal total drop_count %ld\n", drop_count);
    int64_t tot_out_count  = mpp_accum_long(out_count);
    int64_t tot_data_count = mpp_accum_long(data_count);
    if ((tot_out_count + drop_count) != tot_data_count) 
      mprint_np(0, 0, "ERROR:  toc %8ld  dpc %8ld  tdc %8ld\n",
                tot_out_count, drop_count, tot_data_count);
  }
  
  mpp_barrier(1);  // protect *sorter internals
  
  return out_count;  // amount I have now...
}
