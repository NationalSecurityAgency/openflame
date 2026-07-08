#define _XOPEN_SOURCE 600

#define NEEDS_POSIX 199309L  // clock_gettime
#if _POSIX_C_SOURCE < NEEDS_POSIX
#undef  _POSIX_C_SOURCE
#define _POSIX_C_SOURCE NEEDS_POSIX
#endif
#include <time.h>
#undef NEEDS_POSIX

#include <mpp_utilV4.h>
// get loom-related functions
#include <mpp_utilV4_loom.h>

#include "mpp_utilV4_private.h" // for SHMEM_{VERSION, SPEC}
#undef ACTIMER_MODULE_NAME

#define ACTIMER_MODULE_NAME test_sortnp
#define ACT_DETAIL 0
#include <actimer.h>

enum timers_e {tm_sortnp, tm_gen, tm_check};

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <libgen.h>
#include <loom.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/time.h>
#include <unistd.h>

#include <xorspp.h>

#if (CRAY_SHMEM_NUMVERSION > 0) || (SHMEM_VERSION >= SHMEM_SPEC(1,4))
#define  DEFAULT_THREADED_COMMS true
#else
#define  DEFAULT_THREADED_COMMS false
#endif

#define NPROC_BITS(X) (64 - _leadz((X)-1))  // Number of high bits to sort on

static int64_t get_amount (const char *str)
{
  long double  val;
  int          pos;
  int64_t      ret;

  if (NULL == str) {
    printf("NULL string!\n");
    return -1;
  }

  if (1 == sscanf(str, "%Lf%n", &val, &pos)) {
    char s = str[pos];

    if (isalpha(s) && strchr("ptgmkb", tolower(s))) {
      int64_t mul;

      if (isupper(s))  mul = 1000;
      else             mul = 1024;

      switch (tolower(s)) {
        case 'p':  val *= mul;
        case 't':  val *= mul;
        case 'g':  val *= mul;
        case 'm':  val *= mul;
        case 'k':  val *= mul;
        case 'b':  val *= 1;
          break;
      }
    }
    ret = (int64_t) val;
    // make sure we didn't change sign!  (can happen if input is ~2^63 - epsilon)
    if ((ret * val) < 0) {
      printf("ERROR: changed sign in conversion %Le -> %ld\n", val, ret);
      return -2;
    }
  }
  else {
    printf("no match for <%s>\n", str);
    return -3;
  }

  return ret;
}

static void report_data (char *banner, uint64_t *Data, int64_t count, int64_t item_words)
{
  if (NULL != banner)
    mprint_np(0, 0, "\t%s\n", banner);
  
  for (int p = 0; p < PROCS; p++) {
    if (MY_PROC == p) {
      for (int64_t j = 0; j < count; j++) {
        mprint_np(MY_PROC, 1, "PE %4ld  %6ld  ", MY_PROC, j);
        for (int64_t k = 0; k < item_words; k++)
          mprint_np(MY_PROC, 1, "%016lx ", Data[j*item_words+k]);
        mprint_np(MY_PROC, 1, "\n");
      }
    }
    mpp_barrier(1);
    mpp_nanosleep(1.0e7);
  }
  mprint_np(0, 0, "\n");
}

int main (int argc, char *argv[])
{
  int64_t  max_items         = 0;
  int64_t  item_words        = 2;
  int64_t  iter_count        = 1;
  int64_t  start_bit         = 0;  // HO bit
  int      row_len           = -1;
  double   max_fraction      = 0.995;
  ssize_t  usort_scratch_sz  = 0;
  ssize_t  oop_buf_sz        = 0;
  int      comms_tds         = 0;
  ssize_t  max_msg_sz        = 0;
  int64_t  max_hole_items    = 0;
  bool     use_put_nb        = false;
  uint64_t seed              = 0;
  bool     have_seed         = false;

  // init loom
  loom_create(0, 0);

  bool do_print = true;
  char *val = getenv("SLURM_PROCID");
  if (val && atol(val) > 0)
    do_print = false;

  {
    int opt;
    
    while ((opt = getopt(argc, argv, "m:w:i:b:r:f:u:o:c:x:l:n:s:h")) >= 0) {
      switch (opt) {
        case 'm': max_items        = get_amount(optarg);         break;
        case 'w': item_words       = atol(optarg);               break;
        case 'i': iter_count       = get_amount(optarg);         break;
        case 'b': start_bit        = atol(optarg);               break;
        case 'r': row_len          = atoi(optarg);               break;
        case 'f': max_fraction     = atof(optarg);               break;
        case 'u': usort_scratch_sz = get_amount(optarg);         break;
        case 'o': oop_buf_sz       = get_amount(optarg);         break;
        case 'c': comms_tds        = atoi(optarg);               break;
        case 'x': max_msg_sz       = get_amount(optarg);         break;
        case 'l': max_hole_items   = get_amount(optarg);         break;
        case 'n': use_put_nb       = atoi(optarg);               break;
        case 's': seed             = strtoul(optarg, NULL, 16);  break;
          
        case 'h':
        default:
        USAGE:
          if (do_print) {
            fprintf(stderr,
                    "Usage:\t%s <args>\n"
                    "\t-m <int>     max items [S]\n"
                    "\t-w <int>     words per item\n"
                    "\t-i <int>     repeat test for this many iterations [S]\n"
                    "\t-b <int>     start bit\n"
                    "\t-r <int>     if >= 1, do concurrent sorts after splitting into rows of this size\n"
                    "\t-f <double>  max_fraction of max_items to generate, in (0,1])\n"
                    "\t-u <int>     usort_scratch (bytes) [S]\n"
                    "\t-o <int>     out-of-place buffer size (bytes) [S]\n"
                    "\t-c <int>     if set, use this many threads for comms\n"
                    "\t-x <int>     enforce a max message size (bytes) [S]\n"
                    "\t-l <int>     if > 0, enforce a max hole size (items) [S]\n"
                    "\t-n <int>     0->regular puts, non-zero->non-blocking puts\n"
                    "\t-s <hex>     seed\n"
                    "\t\n"
                    "\t-h         help\n"
                    "\t\n"
                    "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n"
                    "\t                               K, M, G, T, P for 1000^x\n"
                    "\t\n"
                    , basename(argv[0]));
          }
          sleep(1);
          exit(1);
      }
    }
  }
  // figure out how many threads for comms
  if (comms_tds < 1) {
    comms_tds = (DEFAULT_THREADED_COMMS) ? loom_warp_size() : 1;
  }
  if (comms_tds > loom_warp_size()) {
    printf("ERROR: cannot have more comms tds (%d) than loom pool (%d)\n",
           comms_tds, loom_warp_size());
    goto USAGE;
  }
  comms_tds = MAX(1, comms_tds);
  
  if (do_print) {
    printf("max_items %12ld  item_words %2ld  iter_count %6ld  start_bit %3ld\n"
           "row_len %4d  max_fraction %7.4f  usort_ss %8zd  oop_buf_sz %10zd\n"
           "comms_tds %d  max_msg_sz %8zd  max_hole %ld  use_put_nb %d\n",
           max_items, item_words, iter_count, start_bit, row_len, max_fraction,
           usort_scratch_sz, oop_buf_sz, comms_tds, max_msg_sz, max_hole_items, use_put_nb);
    printf("\n");
  }
  if (max_items <= 0 || item_words <= 0 || iter_count <= 0) {
    if (do_print)
      printf("ERROR: bad params\n");
    goto USAGE;
  }
  if (max_fraction <= 0. || max_fraction > 1.) {
    if (do_print)
      printf("ERROR: bogus max_fraction\n");
    goto USAGE;
  }

  // init mpp_util
  bool all_comms = (comms_tds > 1) ? true : false;
  argc = mpp_util_init(argc, argv,
                       mpp_init_loom((all_comms) ? MPP_THREAD_MULTIPLE : MPP_THREAD_SINGLE, all_comms));
  if (!have_seed) {
    seed = mpp_accum_long((0 == MY_PROC) ? mpp_get_seed() : 0);
    have_seed = true;
  }
  mprint_np(0, 0, "seed %016lx\n\n", seed);

  uint64_t *Data = mpp_alloc(max_items * item_words * sizeof(uint64_t));
  mpp_assert(NULL != Data);

  // seed before splitting, so every PE has a different stream of random
  xors_t rd = xors_init(seed, MY_PROC);

  mpp_comm_t row;
  if (row_len >= 1) {
    mpp_comm_split(row_len, &row);
    mpp_assert(0 == mpp_comm_push(row, true));
  }

  sortnp_t *sorter = NULL;
  {
    int64_t ret = mpp_sortnp_create_expert( (sortnp_opt_t)
                                            {   .max_items        = max_items,
                                                .item_sz          = item_words*sizeof(uint64_t),
                                                .start_bit        = start_bit,
                                                .usort_scratch_sz = usort_scratch_sz,
                                                .oop_buf_sz       = oop_buf_sz,
                                                .max_msg_sz       = max_msg_sz,
                                                .max_hole_items   = max_hole_items,
                                                .pe_count         = -1,  //PROCS,  // test defaults
                                                .td_count         = -1, //loom_warp_size(),  // test defaults
                                                .comms_td_count   = comms_tds,
                                                .use_put_nb       = use_put_nb },
                                            &sorter);
    mpp_assert(ret >= 0);
  }
  {
    ssize_t u, o;
    mpp_sortnp_info((0 == MY_PROC) ? stdout : NULL, sorter, &u, &o);
    mprint_np(0, 0, "sorter returned:  %zd bytes for usort  %zd bytes for oop\n", u, o);
  }

  for (int64_t k = 0; k < iter_count; k++) {
    double   my_fraction = max_fraction - 0.07 * dxorspp(&rd) * dxorspp(&rd);
    int64_t  my_items    = MAX(max_items * my_fraction, 0);
    uint64_t ck1;
    uint64_t ck2;

    int64_t tot_gen_items = mpp_accum_long(my_items);
    mpp_assert(tot_gen_items <= (PROCS * max_items));

    mpp_profile_t sample = mpp_profile_new();
    actimer_start(tm_gen, ACT_DETAIL);
    // generate independent data
    int64_t i;
    for (i = 0; i < (my_items * item_words); i++) {
      Data[i]  = xorspp(&rd);
      //Data[i] &= xorspp(&rd);  // HACK
      //Data[i] = 0; // HACK
    }
#if 0  // HACK    
    for (int64_t z = 0; z < my_items; z++)
      Data[z * item_words] = z;
#endif    
    actimer_stop(tm_gen, ACT_DETAIL, my_items * item_words * sizeof(uint64_t));
    mpp_profile_stop_named(&sample, PROF_OP_USER(0), "gen_data", -1,
                           my_items * item_words * sizeof(uint64_t));

    for (; i < (max_items * item_words); i++)
      Data[i] = 0;

    sample = mpp_profile_new();
    ck1 = 0;
    for (ck1 = 0, i = 0; i < (my_items * item_words); i++)
      ck1 += Data[i];
    ck1 = mpp_accum_long(ck1);

    if (0)
      report_data("generated:", Data, my_items, item_words);
    {
      int64_t min = mpp_min_long(my_items);
      int64_t max = mpp_max_long(my_items);
      mprint(0, 0, "items range from %7.3f%% to %7.3f%% of max\n",
             min*100./(double)max_items, max*100./(double)max_items);
    }
    mpp_profile_stop_named(&sample, PROF_OP_USER(1), "pre-check_data", -1, 0);

    // sort
    actimer_start(tm_sortnp, ACT_DETAIL);
    int64_t my_new_items = mpp_sortnp(Data, my_items, sorter, NULL, NULL);
    actimer_stop(tm_sortnp, ACT_DETAIL, my_items * item_words * sizeof(uint64_t));
    mprint_all(2, "new %ld\n", my_new_items);
    
    actimer_start(tm_check, ACT_DETAIL);
    sample = mpp_profile_new();
    
    int64_t tot_returned = mpp_accum_long(my_new_items);

    {
      bool not_sorted = false;
      int  word       = start_bit >> 6;
      
      uint64_t mask = _maskl(NPROC_BITS(PROCS)) >> (start_bit & 0x3f);
      uint64_t val  = MY_PROC;
      val <<= 64-NPROC_BITS(PROCS);
      val >>= start_bit & 0x3f;
      
      for (ck2 = 0, i = 0; i < my_new_items; i++) {
        for (int64_t j = 0; j < item_words; j++) 
          ck2 += Data[i*item_words + j];
        not_sorted = (val != (Data[i*item_words + word] & mask)) ? true : not_sorted;
      }
      ck2 = mpp_accum_long(ck2);
      not_sorted = mpp_or_long(not_sorted);

      // Note: if items drops, then cksums aren't expected to match...
      mprint(0, 0, "dropped %10ld of %12ld items  %8.4f%%  srt %s  ck %s\n",
             tot_gen_items - tot_returned, tot_gen_items,
             (tot_gen_items - tot_returned)*100.0 / (double)tot_gen_items,
             (!not_sorted) ? "PASS" : "FAIL",
             (ck1 == ck2)  ? "PASS" : "FAIL");
      mprint(0, 2, "ck: %016lx %016lx\n", ck1, ck2);
    }

    //report_data("sorted:", Data, my_new_items, item_words);
        
    actimer_stop(tm_check, ACT_DETAIL, my_new_items * item_words * sizeof(uint64_t));
    mpp_profile_stop_named(&sample, PROF_OP_USER(2), "post-check_data", -1, 0);
    
    mpp_barrier(1);
  }

  // cleanup
  mpp_barrier(1);
  if (row_len >= 1) {
    mpp_comm_pop(true);
    mpp_assert(0 == mpp_comm_destroy(&row));
  }
  mpp_sortnp_destroy(sorter);

  // must free after return to world:
  mpp_free(Data);
  Data = NULL;
  
  int ret = mpp_util_fin();
  loom_destroy(LOOM_CLEANUP);
  actimer_cleanup();
  exit(ret);
}
