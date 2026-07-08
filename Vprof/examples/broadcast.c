#include "broadcast.h"
#include <bitops.h>
#include <ctype.h>
#include <loom.h>
#include <mpp_utilV4.h>
#include <vprof.h>

#ifndef MIN
#define MIN(A, B) (((A) < (B)) ? (A) : (B))
#endif
#ifndef MAX
#define MAX(A, B) (((A) > (B)) ? (A) : (B))
#endif

// NOTE: We have a global here because the typical broadcast API does not have a message
// size.
size_t global_msg_size = 16384;

/// Default module id selected to avoid conflicts with IDs of other libraries
static uint8_t BCAST_MODULE_ID = 0x30;
static int BCAST_BASE_DETAIL = 0;

typedef enum prof_e {
  prof_warmup,
  prof_fill_data,
  prof_create,
  prof_bcast_test,
  prof_put_chunk
} prof_e;

/**
 * @brief Initialize vprof settings for broadcast library
 *
 * @param [in] module_id    Value to use for broadcast library module ID
 * @param [in] base_detail  Base detail level
 */
void broadcast_vprof_init(uint8_t module_id, int base_detail)
{
  BCAST_MODULE_ID = module_id;
  BCAST_BASE_DETAIL = base_detail;
  vprof_status status = vprof_register_module_name(BCAST_MODULE_ID, "broadcast");
  mprint(0, 0, "Register module status : %s (%s::%d)\n", vprof_strerror(status), __func__,
         __LINE__);
}

static void shuffle(long n, int *perm, brand_t *br)
{
  // exchange algorithm
  long i, j, k;
  for (i = 1; i < n; i++) {
    j = brand(br) % (i + 1);
    if (j < i) {
      k = perm[j];
      perm[j] = perm[i];
      perm[i] = k;
    }
  }
}

static int get_my_leader(void)
{
  int try_leader = MY_PROC - 1;

  while (try_leader >= 0) {
    static int test_int = 0;

    if (mpp_ptr(&test_int, mpp_rel_to_abs_proc(MPP_COMM_CURR, try_leader))) goto TRY_NEXT;
    // they all failed
    break;

  TRY_NEXT:
    try_leader--;
  }
  return 1 + try_leader;
}

static void Fill(uint64_t *data, int64_t nwords, brand_t *pe_brand, uint64_t *sum)
{
  brand_t br;
  uint64_t pe_seed = brand(pe_brand);
  brand_init(&br, pe_seed + loom_thread_id());
  uint64_t local_sum = 0;

  // Break up nwords evenly across the threads
  int64_t n = nwords;
  int64_t id = loom_thread_id();
  int64_t ws = (int64_t)loom_warp_size();
  int64_t each = n / ws;
  int64_t nextra = n - each * ws;
  int64_t min = MAX(0, (id * each) + MAX(0, nextra - (ws - id)));
  int64_t max = min + each + (id >= (ws - nextra) ? 1 : 0);

  for (int64_t i = min; i < max; ++i) {
    uint64_t rand = brand(&br);
    data[i] = rand;
    local_sum += rand;
  }

  *sum = Loom_Reduce_Integer(local_sum, LOOM_OP_ADD);
}
LOOMIFY_PARALLEL(static, Fill, uint64_t *, data, int64_t, data_words, brand_t *, pe_brand,
                 uint64_t *, sum)

static uint64_t fill_data(uint64_t *data, int64_t data_words, brand_t *br, int root)
{
  uint64_t sum = 0;
  if (MY_PROC == root) {
    loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(Fill, data, data_words, br, &sum));
    loom_wait();
  }
  mprint(root, 1, "filled data on root (sum : %016lx)\n", sum);
  return sum;
}

/**
 * Accumulate the mod 2**64 sum of the data words in an array.
 */
static uint64_t get_sum(uint64_t *data, int64_t data_words)
{
  uint64_t sum = 0;
  for (int64_t i = 0; i < data_words; ++i) {
    sum += data[i];
  }
  return sum;
}

static void print_times(const char *prefix, size_t data_size, double start, double stop,
                        int root, int64_t msg_bytes)
{
  // get correct node count for a communicator (e.g., after mpp_split2D)
  int my_leader = get_my_leader();
  int nnodes = mpp_accum_long((my_leader == MY_PROC) ? 1 : 0);
  double GB = (double)data_size / (double)(1e9);
  double max_time = mpp_max_double(stop - start);
  double total_time = mpp_accum_double(stop - start);
  size_t total_comm = data_size * (PROCS - 1);
  size_t network_comm = data_size * (nnodes - 1);
  size_t on_node_comm = total_comm - network_comm;

  mprint(0, 0,
         "%17s :: root: %4d, bcast size: %4.2lf GB (%6.2lf GB on-node, %6.2lf GB "
         "off-node), "
         "msg bytes: %10ld, total PE time %6.1lf s (PE avg: %6.3lf s, PE max: %6.3lf "
         "s)  "
         "%6.3lf "
         "GB/sec\n",
         prefix, root, GB, on_node_comm / 1e9, network_comm / 1e9, msg_bytes, total_time,
         total_time / PROCS, max_time, GB / (total_time / PROCS));
}

static void do_bcast_core_atomic(bcast_t *bcast, uint8_t *data, int64_t byte_count,
                                 int root, int64_t msg_size, bool is_active,
                                 int root_leader)
{
  // NOTE: caller should barrier before and after call to do_bcast_core_atomic()
  static int64_t offset = 0;
  int64_t my_offset = 0;
  int atomic_root = (root + PROCS / 2) % PROCS;
  if (msg_size <= 0) msg_size = 16384;

  // Reset offset and barrier to make sure this is done before any PEs update it
  offset = 0;
  mpp_barrier(1);

  if (bcast->n_leaders > 1 && is_active) {
    while (1) {
      vprof_t sample = vprof_new(BCAST_BASE_DETAIL + 1);
      // Get next chunk
      my_offset = mpp_long_fadd(&offset, msg_size, atomic_root);
      if (my_offset >= byte_count) break;

      int64_t nbytes = MIN(msg_size, byte_count - my_offset);

      // active PEs get from root PE
      mpp_get(&data[my_offset], &data[my_offset], nbytes, root);

      // put to active PEs in random order (root is not active)
      for (int j = 0; j < bcast->n_leaders; ++j) {
        int dst_pe = bcast->perm[j];
        if (dst_pe != root_leader) {
          mpp_put_nb(&data[my_offset], &data[my_offset], nbytes, dst_pe);
        }
      }
      // Make this nicer for the network; fails on large PE counts without the
      // mpp_quiet()
      mpp_quiet();

      vprof_mp_stop(&sample, BCAST_MODULE_ID, prof_put_chunk, -1,
                    bcast->n_leaders * nbytes);
    }
  }
}

static void do_bcast(bcast_t *bcast, uint8_t *data, int64_t byte_count, int64_t msg_size,
                     int root)
{
  // Make sure all PEs have finished prior work on their data arrays
  mpp_barrier(1);

  // Everyone needs to know the leader of the node with the root PE
  int root_leader = -1;
  for (int i = 0; (i + 1) < bcast->n_leaders; ++i) {
    if (bcast->leaders[i] <= root && root < bcast->leaders[i + 1]) {
      root_leader = bcast->leaders[i];
      break;
    }
  }
  if (root_leader < 0) root_leader = bcast->leaders[bcast->n_leaders - 1];

  // All leaders are active, except on root node
  int my_leader = bcast->my_leader;
  bool is_active = (my_leader == MY_PROC) && (my_leader != root_leader);

  do_bcast_core_atomic(bcast, data, byte_count, root, msg_size, is_active, root_leader);

  mpp_barrier(1);  // make sure puts above are visible

  if (!is_active) {
    // Inactive PEs get from leader, except on root node where they always get from
    // root
    int local_leader = (root_leader == my_leader) ? root : my_leader;
    if (MY_PROC != local_leader) mpp_get(data, data, byte_count, local_leader);
  }

  // Don't allow leaders/root to continue until all PEs have finished mpp_get
  mpp_barrier(1);
}

/**
 * Do a warmup that enables faster accesses to memory of other PEs on node.
 */
void xpmem_warmup(uint8_t *buf, int64_t nbytes)
{
  vprof_t sample = vprof_new(BCAST_BASE_DETAIL);
  // This code causes any page faults related to cross-PE mapping to be taken
  // all at once, in parallel.  Otherwise in practice with xpmem and its
  // 4 KiB pages, we saw a pretty big hit in broadcast times until every PE
  // had been leader once.  This caused a measurable, though not large slow-down

  btimer_t bt = btimer_init();
  uint64_t sum = 0;
  int mpp_ptr_count = 0;
  int pe = MY_PROC;
  do {
    uint8_t *local_ptr = mpp_ptr(buf, pe);

    if (NULL != local_ptr) {
      mpp_ptr_count++;
      // this handles cases as small as 1 KiB pages
      for (int64_t i = 0; i < nbytes; i += 1024)
        sum += local_ptr[i];
    }
    if (++pe >= PROCS) pe = 0;
  } while (pe != MY_PROC);

  // this means the compiler cannot optimize away the loads above:
  if (sum > (1L << 62))
    mprint(MY_PROC, 0, "WARNING: should never happen (val %ld)\n", sum);
  if (MY_PROC < 8 && mpp_ptr_count > 1)
    mprint_np(MY_PROC, 1, "INFO: PE %ld pre-mapped inst_buf of %d PEs in %.1f secs\n",
              MY_PROC, mpp_ptr_count, btimer_elapsed(&bt));
  mpp_barrier(1);
  if (mpp_ptr_count > 1) mprint(0, 1, "INFO: reporting is limited to first 8 PEs\n");

  vprof_stop(&sample, BCAST_MODULE_ID, prof_warmup, nbytes);
}

bcast_t bcast_create(void)
{
  vprof_t sample = vprof_new(BCAST_BASE_DETAIL);

  bcast_t bcast;
  bcast.my_leader = get_my_leader();
  static int is_leader = 0;

  is_leader = (bcast.my_leader == MY_PROC) ? 1 : 0;
  bcast.n_leaders = mpp_accum_long((is_leader) ? 1 : 0);

  size_t leaders_nbytes = sizeof(int) * bcast.n_leaders;
  bcast.leaders = malloc(leaders_nbytes);
  bcast.perm = malloc(leaders_nbytes);

  if (NULL == bcast.leaders || NULL == bcast.perm) {
    mprint(MY_PROC, 0, "Failed to allocate leaders or perm\n");
    mpp_exit(1);
  }

  // gather list of leaders to PROCS/2
  int lead_pe = PROCS / 2;
  const int chunk_count = 256;
  int pe_is_leader[chunk_count];
  int cnt = 0;
  int start = 0;
  if (MY_PROC == lead_pe) {
    while (start < PROCS) {
      int stop = MIN(PROCS, start + chunk_count);
      for (int pe = start; pe < stop; ++pe) {
        mpp_get_nb(&pe_is_leader[pe % chunk_count], &is_leader, 1, pe);
      }
      mpp_quiet();
      for (int pe = start; pe < stop; ++pe) {
        if (pe_is_leader[pe % chunk_count]) {
          bcast.leaders[cnt++] = pe;
        }
      }
      start += chunk_count;
    }
  }

  // broadcast to all
  mpp_buffered_broadcastmem(bcast.leaders, leaders_nbytes, lead_pe);

  // give each PE a (different) permuted list of leaders
  brand_t br;
  brand_init(&br, MY_PROC);
  memcpy(bcast.perm, bcast.leaders, leaders_nbytes);
  shuffle(bcast.n_leaders, bcast.perm, &br);

  vprof_stop(&sample, BCAST_MODULE_ID, prof_create, PROCS);

  return bcast;
}

void bcast_destroy(bcast_t *bcast)
{
  free(bcast->perm);
  bcast->perm = NULL;
  free(bcast->leaders);
  bcast->leaders = NULL;
}

void bcast(void *data, size_t byte_count, int root)
{
  bcast_t bcast = bcast_create();
  do_bcast(&bcast, data, byte_count, global_msg_size, root);
  bcast_destroy(&bcast);
}

void test_broadcast_only(void (*broadcastmem)(void *, size_t, int), const char *prefix,
                         void *data, size_t data_size, int root, size_t msg_size)
{
  global_msg_size = msg_size;

  // Broadcast the data
  vprof_t sample = vprof_new(BCAST_BASE_DETAIL);

  double start = wall();
  broadcastmem(data, data_size, root);
  double stop = wall();

  vprof_mp_stop(&sample, BCAST_MODULE_ID, prof_bcast_test, root, data_size);
  mpp_barrier(1);

  // Report times
  print_times(prefix, data_size, start, stop, root, msg_size);
  mpp_barrier(1);
}

void test_broadcast(void (*broadcastmem)(void *, size_t, int), const char *prefix,
                    void *data, size_t data_size, int root, size_t msg_size, brand_t *br)
{
  global_msg_size = msg_size;

  vprof_t sample = vprof_new(BCAST_BASE_DETAIL);

  // Populate data on root
  uint64_t sum = fill_data((uint64_t *)data, data_size / 8, br, root);

  vprof_mp_stop(&sample, BCAST_MODULE_ID, prof_fill_data, root, data_size);
  mpp_barrier(1);

  // Broadcast the data
  test_broadcast_only(broadcastmem, prefix, data, data_size, root, msg_size);

  // Check the data...
  if (MY_PROC != root) {
    sum = get_sum((uint64_t *)data, data_size / 8);
  }

  mprint_all(0, "%s\n", mpp_long_is_equal(sum) ? "SUCCESS" : "FAILURE");
  mpp_barrier(1);
}
