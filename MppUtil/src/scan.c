#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define DEBUG 5
#define MAX_WORK   64
//#define MAX_WORK   2  // for stress testing
//#define MAX_WORK   4  // for stress testing

#define xor(a,b) ((a)^(b))
#define sum(a,b) ((a)+(b))
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))

#defcases (TYPE,OP,INIT,IS_FP) =                \
  (long,   sum,       0L, 0),                   \
  (long,   min, LONG_MAX, 0),                   \
  (long,   max, LONG_MIN, 0),                   \
  (long,   xor,       0L, 0),                   \
  (double, sum,       0., 1),                   \
  (double, min, HUGE_VAL, 1),                   \
  (double, max,-HUGE_VAL, 1)

TYPE mpp_scan_##OP##_##TYPE (TYPE in, enum mpp_scan_e which_scan)
{
#if IS_FP
  // just as in our reduction routines, we check for NaN and fail when found
  if (isnan(in)) {
    mprint(MY_PROC, 0, "ERROR: found NaN in %s call, exiting..\n", __func__);
    mpp_exit(1);
  }
#endif  
  
  if (1 == PROCS) {
    if (mpp_inclusive == which_scan)
      return in;    // inclusive
    else
      return INIT;  // exclusive
  }

#if   MPP_USE_SHMEM
  // terminal case for the recursion
  if (PROCS <= MAX_WORK) {
    static TYPE work[MAX_WORK];  // symm scratch

    mpp_barrier(1);  // protect symm scratch
    mpp_allgather_##TYPE(&work[0], MAX_WORK, in);

    TYPE result = INIT;
    for (int i = 0; i < MY_PROC; i++)
      result = OP(result, work[i]);
    if (mpp_inclusive == which_scan)
      result = OP(result, work[MY_PROC]);

    mpp_barrier(1);  // end: protect symm scratch
    
    return result;
  }

  mpp_comm_t row;
  mpp_comm_t col;

  // below I will never barrier in comm_stack routines, but rather do explicit barriers

  mpp_barrier(1);  // protect symm scratch

  // 1. compute a good split
  int row_len = MAX_WORK;
  if (1) {
    int lg_row_len  =  1;
    int best_lg_len = -1;
    int best_score  = -1;
    while ((1 << lg_row_len) <= MAX_WORK) {
      int col_len = PROCS >> lg_row_len;

      int score = col_len + (1 << lg_row_len);
      if (score < best_score || best_score < 0) {
        best_score = score;
        best_lg_len = lg_row_len;
      }
      lg_row_len += 1;  // row_len*=2
    }
    if (best_lg_len >= 0)
      row_len = 1 << best_lg_len;

    if (mprint_get_level() >= DEBUG) {  // reduce mprint_all overhead
      mprint_all(0, "using row_len of %d for scan\n", row_len);  // DEBUG
    }
  }
  mpp_assert(1 < row_len && row_len <= MAX_WORK);
  mpp_comm_split2D(row_len, &row, &col);
  mpp_assert(!mpp_comm_is_null(row));
  mpp_assert(!mpp_comm_is_null(col));

  //   now push rows
  mpp_assert(0 == mpp_comm_push(row, false));
  bool in_first_col = (0 == MY_PROC) ? true : false;  // in the first column
  TYPE prior_row_final = INIT;  // first PE in col will get final scan of prior row
  
  // 2. recurse on rows (w/chosen scan)
  TYPE result = mpp_scan_##OP##_##TYPE(in, which_scan);
  // 3. pop to orig
  mpp_comm_pop(false);
  {
    // and first guy in each row (except 0) gets from last guy in prior row
    static TYPE row_scan;
    row_scan = result;
    // this requires inclusive scan
    if (mpp_inclusive != which_scan)
      row_scan = OP(row_scan, in);
    mpp_barrier(1);  // row_scan must be set prior to get
    if (in_first_col && MY_PROC > 0)
      mpp_get(&prior_row_final, &row_scan, 1, MY_PROC-1);
  }
  
  // 4. push columns
  mpp_assert(0 == mpp_comm_push(col, false));
  //  and scan first column (inclusive)
  TYPE scan_col = INIT;
  if (in_first_col)
    scan_col = mpp_scan_##OP##_##TYPE(prior_row_final, mpp_inclusive);
  
  // 5. switch to rows
  mpp_assert(0 == mpp_comm_switch(row, false));
  //    and broadcast from row leaders
  {
    static TYPE bcast_val = 0;
    const  int  root      = 0;
    mpp_assert(in_first_col == (MY_PROC == root));
    if (MY_PROC == root)
      bcast_val = scan_col;
    mpp_broadcastmem(&bcast_val, sizeof(bcast_val), root);
    // combine our prior row-only result with the final result of prior row
    result = OP(bcast_val, result);
  }

  // 6. pop to orig
  mpp_comm_pop(false);
  //    and cleanup
  mpp_assert(0 == mpp_comm_destroy(&row));
  mpp_assert(0 == mpp_comm_destroy(&col));

  mpp_barrier(1);  // end: protect symm scratch

  return result;

#elif MPP_USE_MPI
  mpp_comm_t comm = MPP_COMM_CURR;
  TYPE result;

  // this is just slightly inelegant
#undef MPI_XOR  // just for safety
#define MPI_XOR MPI_BXOR  // their name for binary xor operation
  
#edit MPI_TYPE = 'MPI_' . uc('TYPE')
#edit MPI_OP   = 'MPI_' . uc('OP')
  MPI_Exscan(&in, &result, 1, MPI_TYPE, MPI_OP, comm.internal->mpi_comm);
#endedit
#endedit

  if (0 == MY_PROC)
    result = INIT;  // our well-defined value for PE0 exclusive case
  if (mpp_inclusive == which_scan) {
    result = OP(result, in);  // inclusive scan case
  }

  return result;

#else  // single node
  mprint(MY_PROC, 0, "ERROR: fatal in scan code for uniprocessor case\n");
  mpp_exit(1);
#endif
}
  
#endcases
