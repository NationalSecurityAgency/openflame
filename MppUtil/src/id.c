#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

int mpp_mimd (void)
{
#if MPP_MIMD
  return 1;
#else
  return 0;
#endif
}

const char *mpp_hostname (void)
{
  static char host[100];

  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  mpp_lock(MPP_LOCK_HOSTNAME);

  if (0 == strlen(host)) {
    if (gethostname (host, sizeof(host)) < 0)
      strncpy (host, "unknown", sizeof(host));
    // make sure it's null-terminated 
    host[sizeof(host)-1] = '\0';
  }

  mpp_unlock(MPP_LOCK_HOSTNAME);

  return &host[0];
}

// Note: this makes the most sense in the global context...

mpp_node_t mpp_node_query (ulong opt)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  mpp_node_t nd;
  memset(&nd, 0, sizeof(nd));

  const size_t bytes = PROCS * sizeof(long);
  long *Host_Hash = mpp_alloc(bytes);
  mpp_assert(NULL != Host_Hash);
  memset(Host_Hash, 0, bytes);

  const long my_hash = mpp_hash_string(mpp_hostname());
  
#if 0  // old (but valid) approach, which sometimes broke due to broken in-place shmem reductions 
  Host_Hash[MY_PROC] = my_hash;
  // send to all (uses the fact that all entries but 1 are zero)
  mpp_accumv_long(Host_Hash, Host_Hash, PROCS);
  
#else
  mpp_allgather_long(Host_Hash, PROCS, my_hash);
  
#endif

  // soundness check because we've seen failures (bad hcoll)
  if (my_hash != Host_Hash[MY_PROC]) {
    mprint(MY_PROC, 0, "ERROR: my_hash %016lx != global hash %016lx\n",
           my_hash, Host_Hash[MY_PROC]);
    mpp_exit2(1, 1.0e8);
  }

  // find our leader
  int leader = 0;
  for (; leader < PROCS; ++leader) {
    if (my_hash == Host_Hash[leader])
      break;
  }
  mpp_assert(leader < PROCS);

  nd.pe_count   = 0;
  nd.pe_index   = 0;
  nd.contiguous = true;

  for (int i = leader; i < PROCS; ++i) {
    if (my_hash == Host_Hash[i]) {
      if (i - leader > nd.pe_count)
        nd.contiguous = false;

      if (i == MY_PROC)
        nd.pe_index = nd.pe_count;
      
      if (opt & MPP_NODE_CREATE_LIST) {
        nd.list = realloc(nd.list, (1 + nd.pe_count) * sizeof(int));
        nd.list[nd.pe_count] = i;
      }
      ++nd.pe_count;
    }
  }
  mpp_barrier(1);
  mpp_free(Host_Hash);

  // compute total number of nodes
  nd.node_count = mpp_accum_long((0 == nd.pe_index) ? 1 : 0);

  // check for homogeneity
  {
    long val = 0;
    val   = nd.pe_count;
    val <<= 1;
    val  ^= nd.contiguous;
    nd.homogeneous = mpp_equal_long(val);
  }

  return nd;
}
