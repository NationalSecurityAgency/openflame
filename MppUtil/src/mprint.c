//
// string prefix options:
//   %a abs pe (default)
//   %r rel pe
//   %n size of comm (#pes)
//   %p shape of comm
//   %c communicator id
//   %l line number (__LINE__)
//   %f filename
//   %h hostname
//   %d thread id
//   %t ftime -> time
//   %s - subroutine/function name
//   
//   %[lowercase] gives just raw values with no extra formatting (chars/spaces)
//   %[uppercase] adds labels/formatting-- e.g. "PE ", "TU ", "COMM ", etc.

#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

// enum ctl_e is : need_lock, no_lock

// If lock_opt != need_lock then we access the level without a lock.
// This is mainly intended to make get_level fast in the case of suppressed mprints.
// In such cases we don't really care about races and such.

static
int mprint_level_ctl (enum mprint_op_e op, int level, enum ctl_e lock_opt)
{
  static int mprint_level = 0;  // 0->minimum, higher verbosity adds more prints
  
  if (need_lock == lock_opt)
    mpp_lock(  MPP_LOCK_MPRINT);

  int old_level = mprint_level;
  if (MPRINT_SET == op)
    mprint_level = level;

  if (need_lock == lock_opt)
    mpp_unlock(MPP_LOCK_MPRINT);

  return old_level;
}

static
int mprint_get_level_expert (enum ctl_e lock_opt)
{
  return mprint_level_ctl(MPRINT_GET, -1, lock_opt);
}

int mprint_set_level (int level)
{
  return mprint_level_ctl(MPRINT_SET, level, need_lock);
}

int mprint_get_level (void)
{
  return mprint_get_level_expert(need_lock);
}

// per-proc default FP
// if lock_opt != need_lock then we assume we already have the lock

static
FILE *mprint_fp_ctl (enum mprint_op_e op, FILE *fp, enum ctl_e lock_opt)
{
  static FILE *mprint_fp = NULL;   // implicit fp

  if (need_lock == lock_opt)
    mpp_lock(  MPP_LOCK_MPRINT);

  FILE *old_fp = mprint_fp;
  if (MPRINT_SET == op)
    mprint_fp = fp;

  if (need_lock == lock_opt)
    mpp_unlock(MPP_LOCK_MPRINT);

  return old_fp;
}

FILE *mprint_set_fp (FILE *fp)
{
  return mprint_fp_ctl(MPRINT_SET, fp, need_lock);
}

FILE *mprint_get_fp (void)
{
  return mprint_fp_ctl(MPRINT_GET, NULL, need_lock);
}

static
FILE *mprint_get_fp_expert (enum ctl_e lock_opt)
{
  return mprint_fp_ctl(MPRINT_GET, NULL, lock_opt);
}

// an mprint_filter that discards input; we'll set mprint_filter to this function
// if someone calls mprint_set_filter(NULL) so we don't have to actually check
// for NULL everywhere we use mprint_filter.
static int
mprint_filter_discard (FILE *fp, const char *format, ...)
{
  return 0;
}

// if called we lock_opt != need_lock, then we assume the caller already has acquired the lock

static mprint_filter_fcn
mprint_filter_ctl (enum mprint_op_e op, mprint_filter_fcn new_fcn, enum ctl_e lock_opt)
{
  static mprint_filter_fcn mprint_filter = fprintf;  // function we give all mprinted strings to

  if (need_lock == lock_opt)
    mpp_lock(  MPP_LOCK_MPRINT);

  mprint_filter_fcn old_fcn = mprint_filter;
  if (MPRINT_SET == op)
    mprint_filter = (NULL == new_fcn) ? mprint_filter_discard : new_fcn;

  if (need_lock == lock_opt)
    mpp_unlock(MPP_LOCK_MPRINT);

  return old_fcn;
}

mprint_filter_fcn mprint_set_filter (mprint_filter_fcn fcn)
{
  return mprint_filter_ctl(MPRINT_SET, fcn, need_lock);
}

static mprint_filter_fcn
mprint_get_filter_expert (enum ctl_e lock_opt)
{
  return mprint_filter_ctl(MPRINT_GET, NULL, lock_opt);
}

mprint_filter_fcn mprint_get_filter (void)
{
  return mprint_get_filter_expert(need_lock);
}

// add a timestamp using specified format (input to strftime)
static int
mprint_timestamp_ctl (mpp_string *s, enum mprint_op_e op, const char *new_format, enum ctl_e lock_opt)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  // the default timestamp format is empty, meaning we don't use a timestamp by default
  static char timestamp_format[64] = "";

  int ret = 0;

  if (need_lock == lock_opt)
    mpp_lock(  MPP_LOCK_MPRINT);

  if (MPRINT_SET == op) {
    if      (NULL == new_format)
      timestamp_format[0] = '\0';  // no timestamp
    else if (strlen(new_format) < sizeof(timestamp_format))
      strcpy(timestamp_format, new_format);
    else
      ret = -1;  // can't modify
  }

  // on any call where the mpp_string is non-NULL, we append the timestamp
  if (NULL != s && strlen(timestamp_format) > 0) {
    char timestamp[64];
    time_t t;
    
    time(&t); 
    if (strftime(timestamp, sizeof(timestamp), timestamp_format, gmtime(&t)) <= 0) {
      ret = -2;
      goto DONE;
    }
    
    // make sure it is null-terminated
    timestamp[sizeof(timestamp)-1] = '\0';
    mpp_string_append(s, timestamp);
  }

 DONE:
  if (need_lock == lock_opt)
    mpp_unlock(MPP_LOCK_MPRINT);
  
  return ret;
}
  
int mprint_set_ftime (const char *format)
{
  return mprint_timestamp_ctl(NULL, MPRINT_SET, format, need_lock);  // need_lock -> acquire/release lock
}

static
int append_timestamp (mpp_string *s)
{
  return mprint_timestamp_ctl(s, MPRINT_GET, NULL, no_lock);  // no_lock -> assume we have lock
}

// operand is char* (GET, SET) or char** (GET_PTR)

int mprint_prefix_ctl (enum mprint_op_e op, enum mprint_prefix_e prefix_idx, 
                       void *operand, size_t size, enum ctl_e lock_opt)
{
  mpp_exist_or_die();  // check that lib is initialized (expensive routines only)

  static char prefix[PREFIX_NUM][128] = {
    MPP_UTIL_STRING,  // initial PREFIX_STD
    "<all> "          // initial PREFIX_ALL
  };

  int ret = 0;

  if (prefix_idx < 0 || prefix_idx >= PREFIX_NUM) {
    ret = -1;  // failure
    return ret;
  }
  
  if (need_lock == lock_opt)
    mpp_lock(  MPP_LOCK_MPRINT);
  
  switch (op) {
  case MPRINT_SET:
    if (NULL != operand) {
      if (strlen(operand) < 128)
        strcpy(prefix[prefix_idx], operand);
      else
        ret = -2;  // failure
    }
    break;
    
  case MPRINT_GET:
    if (NULL != operand) {
      if (strlen(prefix[prefix_idx]) < size)
        strcpy(operand, prefix[prefix_idx]);
      else
        ret = -3;  // failure
    }
    break;

  case MPRINT_GET_PTR:
    {
      // export a pointer to the prefix via operand (assumed to be a char **)
      char **p = (char **)operand;
      *p = &prefix[prefix_idx][0];
    }
    break;
    
  default:
    ret = -4;  // failure
    break;
  }
  
  if (need_lock == lock_opt)
    mpp_unlock(MPP_LOCK_MPRINT);

  return ret;
}

int mprint_set_format (const char *format)
{
  return mprint_prefix_ctl(MPRINT_SET, PREFIX_STD, (char *)format, 0, need_lock);
}

int mprint_get_format (char *format, size_t size)
{
  return mprint_prefix_ctl(MPRINT_GET, PREFIX_STD, format, size, need_lock);
}

static
void format_pe_list (mpp_string *s, const char *pe_list, int field_width, bool raw)
{
  bool list_done     = false;
  int  prepend_count = 0;
  int  append_count  = strlen("...");

  if (!raw) {
    prepend_count += strlen("PE[");
    append_count  += strlen("]");
    mpp_string_append_printf (s, "PE[");
  }

  // constrain width, but only if we can find a comma at which to break
  if (field_width > 0 && (prepend_count + strlen(pe_list) + append_count) > field_width) {
    int i;
    int pos = -1;

    // find the last ',' before field width is reached
    for (i = (field_width - prepend_count - append_count - 1); i >= 0; i--)
      if (',' == pe_list[i]) {
        pos = i;
        break;
      }
    // if that failed, then just find the next ',' and stop
    if (pos < 0) {
      i = MAX(0, field_width - prepend_count - append_count - 1);
      for (; i < strlen(pe_list); i++)
        if (',' == pe_list[i]) {
          pos = i;
          break;
        }
    }
    if (pos > 0) {
      mpp_string_append_n(s, pe_list, pos);
      mpp_string_append(s, ",...");
      list_done = true;
    }
  }

  if (!list_done)
    // no need to truncate
    mpp_string_append(s, pe_list);

  if (!raw)
    mpp_string_append_printf (s, "]");
}

static
int compute_width (long base, long max_val)
{
  int  width    = 1;
  long iter_val = base;  // 1+ max. val that can be represented in this width
  while (iter_val <= max_val) {
    ++width;
    iter_val *= base;
  }
  //printf("b %ld  max %10ld   -> width %d\n", base, max_val, width);
  return width;
}

static int
append_term (mpp_string *s, int c, int width, mpp_comm_t comm, const char *func,
             const char *filepath, int line_no, const char *pe_list, const int pe_count)
{
  int   ret   = 0;
  long  d     = -1;
  bool  raw   = (islower(c)) ? true : false;
  char *filename = NULL;

  if (NULL != filepath) {
    // We don't use basename(3) here because POSIX basename(3)
    // behavior may modify the input string and/or store the result in
    // statically allocated memory.
    filename = strrchr(filepath, '/');
    filename = (NULL == filename) ? (char*)filepath : (1 + filename);
  }
  if (NULL == filename)
    filename = "?";

  width = MAX(width, 0);
  
  switch (tolower(c)) {
    case 'a':
      width = MAX(width, compute_width(10, mpp_procs(MPP_COMM_WORLD) - 1));
      mpp_string_append_printf(s, (raw) ? "" : "PE ");
      mpp_string_append_printf(s, "%*ld", width, mpp_my_abs_proc(comm));
      break;
      
    case 'c':
      mpp_string_append_printf(s, (raw) ? "" : "Comm ");
      mpp_string_append_printf(s, "%*d", width, comm.internal->id);
      break;
    
    case 'd':
      if ((d = mpp_tid()) >= 0) {
        if (0 == width)
          width = 3;  // a sane default
        mpp_string_append_printf(s, (raw) ? "" : "Td ");
        mpp_string_append_printf(s, "%*ld", width, d);
      }
      break;
      
    case 'e':  // pe list (for mprint_all)
      format_pe_list(s, pe_list, width, raw);
      break;

    case 'f':
      mpp_string_append_printf(s, (raw) ? "" : "File ");
      mpp_string_append_printf(s, "%*s", width, filename);
      break;
      
    case 'h':
      mpp_string_append_printf(s, (raw) ? "" : "Host ");
      mpp_string_append_printf(s, "%*s", width, mpp_hostname());
      break;

    case 'l':
      mpp_string_append_printf(s, (raw) ? "" : "Line ");
      mpp_string_append_printf(s, "%*d", width, line_no);
      break;
      
    case 'n':
      mpp_string_append_printf(s, (raw) ? "" : "NPES ");
      mpp_string_append_printf(s, "%*ld", width, mpp_procs(comm));
      break;
      
    case 'p':
      width = MAX(width, compute_width(10, mpp_procs(MPP_COMM_WORLD) - 1));
      mpp_string_append_printf(s, (raw) ? "" : "Shape ");
      mpp_string_append_printf(s, "%*ld+i*%ld", width, comm.start, comm.stride);
      break;
      
    case 'r':
      width = MAX(width, compute_width(10, mpp_procs(comm) - 1));
      mpp_string_append_printf(s, (raw) ? "" : "rPE ");
      mpp_string_append_printf(s, "%*ld", width, mpp_my_proc(comm));
      break;
      
    case 's':
      mpp_string_append_printf(s, (raw) ? "" : "Sub ");
      mpp_string_append_printf(s, "%*s", width, func);
      break;
      
    case 't':
      append_timestamp(s);
      break;
      
    case 'u':  // pe count (for mprint_all)
      if (raw)  mpp_string_append_printf(s, "%*d",         width, pe_count);
      else      mpp_string_append_printf(s, "<count=%*d>", width, pe_count);
      break;

    default:
      ret = -1;  // error
      break;
  }

  return ret;
}

static mpp_string *prefix_mpp_string = NULL;

void mprint_release (void)
{
  mpp_lock(MPP_LOCK_MPRINT);
  if (NULL != prefix_mpp_string)
    mpp_string_free(prefix_mpp_string, true);
  prefix_mpp_string = NULL;
  mpp_unlock(MPP_LOCK_MPRINT);
}

static
char *build_prefix (char *prefix, mpp_comm_t comm, const char *func, const char *filename,
                    int line_no, const char *pe_list, const int pe_count)
{
  char *p;

  // we'll re-use this for future calls (also shared by threads)
  if (NULL == prefix_mpp_string)
    prefix_mpp_string = mpp_string_new("");
  
  // reset string (space still allocated, however)
  mpp_string_assign(prefix_mpp_string, "");

  p = prefix;
  while (*p != '\0') {
    if (*p == '%') {

      do {  // find the formatting character
        p++;
      } while (! (*p == '\0' || *p == '%' || isspace(*p) || isalnum(*p)));

      if      (*p == '\0') {
        break;  // end of string, nothing to do...

      }
      else if (*p == '%' || isspace(*p)) {
        goto APPEND_CHAR;
      }

      else if (isalnum(*p)) {
        int field_width = 0;

        while (isdigit(*p)) {
          field_width  = 10*field_width;
          field_width += *p - '0';
          p++;
        }

        if (isalpha(*p)) {
          append_term(prefix_mpp_string,
                       *p, field_width, comm, func, filename, line_no, pe_list, pe_count);
        }
      }
      else {
        ;  // bogus
      }
    }
    else {
    APPEND_CHAR:
      mpp_string_append_c(prefix_mpp_string, *p);  // just append
    }

    p++;  // next char of format string
  }

  return prefix_mpp_string->str;
}

// Note: this function assumes lock has already been obtained by caller

static
void do_mprint (FILE *fp, char *bufferP, char *bufferV)
{
  // keep track of continuation for stdout, stderr, other
  static bool is_newline[3] = {true, true, true};

  int   fp_idx;
  char *p, *q;
  
  if      (stdout == fp)  fp_idx = 0;
  else if (stderr == fp)  fp_idx = 1;
  else                    fp_idx = 2;

  // p-> start of string to print
  // q-> used to find \n
  p = q = bufferV;

  // get our filter function:
  mprint_filter_fcn mprint_filter =
    mprint_get_filter_expert(no_lock);  // no_lock -> we already have acquired lock
  
  while (*p != '\0') {
    q = index(p, '\n');
    if (NULL == q)
      break;  // no newlines left
    
    *q = '\0';
    // print line, optionally with prefix
    mprint_filter(fp, "%s%s\n", is_newline[fp_idx] ? bufferP : "", p);
    // finished a line, so set is_newline to true
    is_newline[fp_idx] = true;
    p = q+1;
  }
  
  // handle partial line (if any)
  if (*p != '\0') {
    // print partial line, optionally with prefix
    mprint_filter(fp, "%s%s", is_newline[fp_idx] ? bufferP : "", p);
    // partial line, so set is_newline to false
    is_newline[fp_idx] = false;
  }
}

static
void vmfprint_internal (mpp_comm_t comm, FILE *fp, int who, int level, bool with_prefix,
                        enum mprint_prefix_e prefix_idx, const char *func, const char *filename,
                        int line_no, const char *pe_list, const int pe_count,
                        const char *format, va_list vargs)
{
  va_list vargs_copy;
  bool have_lock = false;

  // this call checks level without locking so that level-suppressed mprints are fast
  // we don't really care about races here
  if (mprint_get_level_expert(no_lock) < level)
    goto DONE;  // not sufficiently verbose so suppress

  if (mpp_my_proc(comm) != who)
    goto DONE;  // doesn't match PE so suppress

  //
  // BEGIN CRITICAL REGION
  mpp_lock(MPP_LOCK_MPRINT);
  have_lock = true;

  char  *bufferP     = "";  // prefix buffer pointer

  size_t print_len   = 0;   // for the vsnprintf() buffer
  size_t bufferV_len = 0;

  // print prefix to bufferP
  // print user data to bufferV using vsnprintf
  // parse bufferV to get lines[]
  // foreach (lines[])
  //   bufferO=""
  //   if (is_newline) then copy bufferP to bufferO
  //   concat lines[i] to bufferO
  //   print bufferO
  //   fflush
  // end

  if (with_prefix) {
    char *prefix_format = NULL;    

    // get our prefix (requires lock above)
    mprint_prefix_ctl(MPRINT_GET_PTR, prefix_idx, &prefix_format, 0, no_lock);  // already have lock
    bufferP = build_prefix(prefix_format, comm, func, filename, line_no, pe_list, pe_count);
  }
  else if (NULL != pe_list && strlen(pe_list) > 0) {
    // allow for suppressing other prefix items, but still getting PE list and count for mprint_all_np
    bufferP = build_prefix("%32E %U: ", comm, func, filename, line_no, pe_list, pe_count);
  }

  {
    // need a copy for this vsnprintf() call
    va_copy(vargs_copy, vargs);
    long ret = vsnprintf(NULL, 0, format, vargs_copy);
    va_end(vargs_copy);
    if (ret < 0) {
      // TODO: should we warn??
      goto DONE;
    }
    print_len = 1 + ret;
  }

  // NULL fp means using the implicit one
  if (NULL == fp) {
    // we don't need to acquire lock again
    fp = mprint_get_fp_expert((have_lock) ? no_lock : need_lock);
  }

  // small guys use stack
  if (print_len <= MPRINT_MALLOC_THRESH) {
    bufferV_len = print_len;
    char bufferV[bufferV_len];  // vsnprintf() output buffer

    vsnprintf(bufferV, bufferV_len, format, vargs);
    do_mprint(fp, bufferP, bufferV);
  }
  // else malloc + free
  else {
    // next power-of-2 size (help on fragmentation)
    bufferV_len = 1uL << mpp_ceil_log2(print_len);
    
    char *bufferV = malloc(bufferV_len * sizeof(*bufferV));
    if (NULL == bufferV) {
      printf("ERROR: malloc failed in %s (print_len %zd  bufferV_len %zd)\n",
              __func__, print_len, bufferV_len);
      mpp_exit(1);
    }
    vsnprintf(bufferV, bufferV_len, format, vargs);
    do_mprint(fp, bufferP, bufferV);    

    free(bufferV);
    bufferV = NULL;
  }

  // now flush (TODO: or should we flush each line??)
  fflush(fp);

 DONE:
  if (have_lock) {
    mpp_unlock(MPP_LOCK_MPRINT);
    have_lock = false;
    // END CRITICAL REGION
    //
  }
}

void mfprint_fcn (mpp_comm_t comm, FILE *fp, int who, int level, bool with_prefix,
                  const char *func, const char *filename, int line_no,
                  const char *format, ...)
{
  mpp_exist_or_die_fcn(func, filename, line_no);

  va_list vargs;
  va_start(vargs, format);

  vmfprint_internal(comm, fp, who, level, with_prefix, PREFIX_STD, func,
                     filename, line_no, "", 1, format, vargs);

  va_end(vargs);
}

void vmfprint_fcn (mpp_comm_t comm, FILE *fp, int who, int level, bool with_prefix,
                   const char *func, const char *filename, int line_no,
                   const char *format, va_list vargs)
{
  mpp_exist_or_die_fcn(func, filename, line_no);

  vmfprint_internal(comm, fp, who, level, with_prefix, PREFIX_STD, func, filename,
                     line_no, "", 1, format, vargs);
}

// PE0 reports MPP options / vars and (optionally) exits

void mpp_usage (bool then_exit)
{
  mprint_np(0, 0, "MPP_UTIL command line arguments (- or -- prefix works):\n");
  mprint_np(0, 0, "\t--mpp_verbose  set verbosity level\n");
  mprint_np(0, 0, "\t--mpp_debug    enable runtime deadlock detection\n");
#if MPP_NO_MIMD
  mprint_np(0, 0, "\t--mpp_jobid    [non-MIMD mode] set job number\n");
  mprint_np(0, 0, "\t--mpp_njobs    [non-MIMD mode] set total number of jobs\n");
#endif
  mprint_np(0, 0, "\t\n");
  mprint_np(0, 0, "MPP_UTIL environment vars:\n");
  mprint_np(0, 0, "\tMPP_VERBOSE          set verbosity level\n");
  mprint_np(0, 0, "\tMPP_PRINT            mprint format\n");
  mprint_np(0, 0, "\tMPP_FTIME            mprint timestamp format\n");
  mprint_np(0, 0, "\tMPP_DEBUG            enable runtime deadlock detection\n");
  mprint_np(0, 0, "\tMPP_CHECKPOINT       mpp_job checkpoint file name\n");
#if MPP_NO_MIMD
  mprint_np(0, 0, "\tMPP_JOBID            [non-MIMD mode] set job number\n");
  mprint_np(0, 0, "\tMPP_NJOBS            [non-MIMD mode] set total number of jobs\n");
#endif
  mprint_np(0, 0, "\tVPROF_TIMES    set profiling interval\n");
  mprint_np(0, 0, "\tVPROF_PE_LIST  select profiling PEs\n");
  mprint_np(0, 0, "\t\n");

  if (then_exit) {
    if (MY_PROC > 0)
      // other PEs must wait for PE0
      mpp_nanosleep(2.0e8);
    mpp_exit(0);
  }
}

// this function lets us iteratively build up our PE list for mprint_all
// because of the iterative nature we need some statics
// of course none of this is thread-safe (like nearly all other collectives)

enum all_string_e {
  op_reset, op_add_pe, op_finalize
};

static
void prefix_all_iter (mpp_string *iter, enum all_string_e op, int pe)
{
  const int max_pe_thresh = 256;   // intermediate PE list truncated beyond this length

  static int  last_pe   = -1;
  static int  run_start = -1;
  static bool first_run = true;
  static bool truncated = false;

  switch (op) {
  case op_reset:  // reset statics and free mpp_string
    last_pe   = -1;
    run_start = -1;
    first_run = true;
    truncated = false;
    break;

  case op_finalize:  // finalize pe list, printing last run
    pe = -1;  // cannot add a PE in this case

  case op_add_pe:     // add to PE list
    if (last_pe < 0) {
      if (pe >= 0) {
        // start a run:
        run_start = pe;
        last_pe   = pe-1;
      }  
    }
    if (pe == (last_pe+1)) {
      // continue the run
    }
    else {
      // terminate prior run
      if (first_run)
        first_run = false;
      else if (!truncated)
        mpp_string_append_printf(iter, ",");

      if (truncated || strlen(iter->str) >= max_pe_thresh) {
        if (!truncated) {
          truncated = true;
        }
      }
      else {
        if (run_start == last_pe)
          mpp_string_append_printf(iter, "%d", last_pe);
        else
          mpp_string_append_printf(iter, "%d-%d", run_start, last_pe);
      }
      
      if      (op_add_pe == op) {
        // start new run
        run_start = pe;
      }
      else if (op_finalize == op) {
        // no new run
        run_start = -1;
      }
    }
    last_pe = pe;
    break;
  }
}

// a collective routine (NOT thread-safe) which tries to coalesce output from many PEs
// it's allowed for them to use different verbosity levels 

void mfprint_all_fcn (mpp_comm_t comm, FILE *fp, int level, bool with_prefix,
                      const char *func, const char *filename, int line_no,
                      const char *format, ...)
{
  mpp_exist_or_die_fcn(func, filename, line_no);

  va_list vargs;
  va_start(vargs, format);

  static const uint64_t null_hash = UINT64_C(0x3a62164ed28a0322);

  uint64_t *hash     = NULL;
  long      hash_len = MIN(PROCS, 1L<<17);  // limit memory use to 1MiB
  uint64_t  my_hash  = null_hash;

#if 0 // TESTING HACK (of looping/iterated strategy below)
  hash_len = MIN(hash_len, 8);
#endif

  if (level <= mprint_get_level()) {
    // need a copy of vargs to work with
    va_list vargs_copy;
    va_copy(vargs_copy, vargs);
    
    my_hash = mpp_vhash_format(format, vargs_copy);
    va_end(vargs_copy);

    if (null_hash == my_hash) {
      // avoid special null value
      my_hash = ~null_hash;
    }
  }

  hash = malloc(hash_len * sizeof(*hash));
  if (NULL == hash) {
    printf("ERROR: couldn't allocate %ld items in %s\n", hash_len, __func__);
    mpp_exit(1);
  }

  int  i;
  int  j;
  bool will_report  = true;  // I will report this hashed printf
  int  report_count = 0;     // number of times my_hash is seen

  if (null_hash == my_hash)
    // suppressed...
    will_report = false;

  mpp_string *all_string = mpp_string_new("");  // make an mpp_string for us
  prefix_all_iter(all_string, op_reset, -1);    // reset prefix all maker

  for (i = 0; i < PROCS; i+=hash_len) {
    long iter_len = MIN(hash_len, PROCS-i);
    bool in_range = (i <= MY_PROC && MY_PROC < (i + iter_len)) ? true : false;
    
    const int root = 0;
    mpp_buffered_collect(hash, iter_len * sizeof(*hash),
                          //&my_hash, sizeof(my_hash),
                          (in_range) ? &my_hash        : NULL,
                          (in_range) ? sizeof(my_hash) : 0,
                          root);

    mpp_buffered_broadcastmem(hash, iter_len * sizeof(*hash), root);
    // scan and look for my hash
    for (j = 0; j < iter_len; j++)
      if (my_hash == hash[j]) {
        int pe = i + j;

        if (pe < MY_PROC) {
          // earlier PE match means I don't have to report
          will_report = false;
        }
        else if (will_report) {
          // my responsibility
          // [Note: we have to convert to absolute PE numbers]
          prefix_all_iter(all_string, op_add_pe, mpp_rel_to_abs_proc(MPP_COMM_CURR, pe));
        }
        report_count++;
      }
  }
  if (will_report) {
    prefix_all_iter(all_string, op_finalize, -1);
    vmfprint_internal(MPP_COMM_CURR, fp, MY_PROC, level, with_prefix, PREFIX_ALL, func,
                       filename, line_no, all_string->str, report_count, format, vargs);
  }

  mpp_string_free(all_string, true);  // destroy our entire mpp_string

  free(hash);
  hash = NULL;

  va_end(vargs);
}
