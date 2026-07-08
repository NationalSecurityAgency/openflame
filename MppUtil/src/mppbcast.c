#if _XOPEN_SOURCE < 500
#undef  _XOPEN_SOURCE
#define _XOPEN_SOURCE 500  // needed for pread()
#endif

// TODO: Once we get multithreading/contexts this could be revised
//       to use threads on a node for all of reads/puts/writes.
//       I expect it could be a bit more effective than our 
//       intranode optimizations. (check profiling data...)

#define DEBUG  5

#define PREAD_OPCODE  0
#define PWRITE_OPCODE 1

// we limit these sizes because we are _not_ doing direct I/O
// so expect the kernel to need an extra copy and going too big
// makes that costly...
#define TUNE_READS   (1L<<24)  
#define TUNE_WRITES  (1L<<18)  // for /dev/shm, 128KiB to 4MiB seems best
                               // ...and lower values could help with local node write optimzation

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <bitops.h>
#include <mpp_utilV4.h>
#include <mpp_utilV4_private.h>  // for mkpath()
#include <xorspp.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

#define MAX_PATH  4096
#define MAX_NODES 16384

typedef struct {
  char    path[MAX_PATH];
  mode_t  mode;
  gid_t   gid; 
  int64_t size;
  int64_t global_offset;  // sum of file sizes before this file
} info_t;

typedef struct {
  bool is_leader;               // am I a leader?
  int  my_leader;
  int  leader_arr[MAX_NODES];   // list of all leaders
  int  node_count;
} topology_t;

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

mode_t get_umask (void)
{
  mode_t current = umask(0700);  // set and return prior
  umask(current);  // set back to prior
  return current;
}

// return 0 if found, and fill in the info_t
static
int get_next_file_info (const char *in_dir, DIR *dir, FILE *list, info_t *info)
{
  char line[MAX_PATH] = { 0 };
  bool retry = false;

RETRY:
  if (dir) {
    retry = true;  // we will keep trying on a dir, since we have to select only regular files
    struct dirent *ent = readdir(dir);
    if (ent) {
      snprintf(line, sizeof(line), "%s/%s", in_dir, ent->d_name);
    }
    else {
      return -1;  // done with dir
    }
  }
  else if (list) {
    retry = false;  // we expect each entry in a file list to be valid...

    do {
      line[0] = '\0';
      
      if (NULL == fgets(line, sizeof(line), list))
        return -2;  // nothing found
      
      // terminate at whitespace or '#'
      int i = 0;
      for (i = 0; i < strlen(line); i++) {
        if (line[i] == '#' || isspace(line[i]))
          break;
      }
      if (i < strlen(line))
        line[i] = '\0';
    } while ((!feof(list)) && 0 == strlen(line));
  }
  else {
    mprint(MY_PROC, 0, "ERROR: no dir or list to process!\n");
    return -3;
  }

  if (0 == strlen(line))
    return -4;

  //printf("found name %s\n", line);
  struct stat st;
  if (stat(line, &st) < 0) {
    printf("WARNING: stat failed for **%s** - %s\n", line, strerror(errno));
    if (retry)
      goto RETRY;
    else
      return -5;
  }
  if (S_ISREG(st.st_mode)) {
    strcpy(info->path, line);
    info->gid  = st.st_gid;
    info->mode = st.st_mode;
    info->size = st.st_size;

    return 0;
  }
  else if (retry) {
    goto RETRY;
  }

  return -6;
}

// PE0 is going to stat the files then buffered_broadcastmem results to all

info_t *prep_files (const char *in_dir, const char *file_path, int64_t *return_file_count)
{
  info_t *files       = NULL;
  int64_t file_count  = 0;
  int64_t error_count = 0;

  DIR  *dir  = (in_dir)    ? opendir(in_dir)       : NULL;
  FILE *list = (file_path) ? fopen(file_path, "r") : NULL;

  const int main_pe = 0;
  if (MY_PROC != main_pe)
    goto AFTER_STAT;

  // PE0 loops on files and stat them
  int64_t file_global_offset = 0;
  while (1) {
    info_t info;

    if (0 == get_next_file_info(in_dir, dir, list, &info)) {
      // got another valid file
      files = realloc(files, (1 + file_count)*sizeof(*files));
      info.global_offset  = file_global_offset;
      file_global_offset += info.size;
      files[file_count] = info;
      file_count += 1;
    }
    else {
      break;  // DONE
    }
  }

AFTER_STAT:
  error_count = mpp_accum_long(error_count);
  if (error_count > 0) {
    mprint(0, 0, "ERROR: failed in setup\n");
    mpp_exit(1);
  }

  file_count = mpp_accum_long((main_pe == MY_PROC) ? file_count : 0);
  if (file_count < 1) {
    mprint(0, 0, "ERROR: no files found\n");
    mpp_exit(1);
  }

  if (NULL == files)
    files = malloc(file_count * sizeof(*files));
  if (NULL == files) {
    mprint(MY_PROC, 0, "ERROR: failed to allocate array of %ld info_t's\n", file_count);
    mpp_exit(1);
  }

  // broadcast to other PEs
  mpp_buffered_broadcastmem(&files[0], file_count * sizeof(*files), main_pe);

  if (dir) {
    if (closedir(dir) < 0)
      mprint(MY_PROC, 0, "WARNING: closedir failed - %s\n", strerror(errno));
  }
  if (list) {
    if (fclose(list) < 0)
      mprint(MY_PROC, 0, "WARNING: fclose failed - %s\n", strerror(errno));
  }

  *return_file_count = file_count;
  return files;
}

void setup_unique_output_dirs (const char *dir_path, bool is_leader)
{
  long error_count = 0;
  
  // have every leader PE create the same file
  // if we see collisions then there is a problem!
  uint64_t seed = mpp_accum_long((0 == MY_PROC) ? mpp_get_seed() : 0);
  char file_path[MAX_PATH];
  snprintf(file_path, sizeof(file_path), "%s/mpptest.%016lx", dir_path, seed);

  if (is_leader) {   // NOTE: no collectives can be inside this block
    
    // every PE must make an output dir, and it's ok if one already exists...
    int ret = mkpath(dir_path,  // path
                     0777,      // base perms
                     -1,        // don't set gid
                     true);     // already exists is ok
    if (ret) {
      mprint(MY_PROC, 0, "ERROR: mkpath failed - %d\n", ret);
      mpp_exit2(1, 1.0e8);
    }

    int fd = open(file_path, O_CREAT | O_EXCL, S_IRUSR | S_IWUSR);
    if (fd < 0) {
      mprint(MY_PROC, 0, "ERROR: open of test file failed - %s\n", strerror(errno));
      error_count++;
    }
  
    // cleanup
    if (fd >= 0) {
      close(fd);
      unlink(file_path);
    }
  }  // End: leaders only

  error_count = mpp_accum_long(error_count);
  if (error_count) {
    mprint_all(0, "ERROR: name was %s  errors on %ld of %ld PEs\n", file_path, error_count, (long)PROCS);
    mpp_exit2(1, 1.0e8);
  }
}

static
void  make_perm (int n, int *perm, uint64_t seed0, uint64_t seed1)

{
  // exchange algorithm
  int i, j, k;

  xors_t rd = xors_init(seed0, seed1);

  perm[0] = 0;
  for (i = 1; i < n; i++) {
    j = xorspp2(&rd) % (i+1);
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

// read and broadcast up to chunk_size bytes from file, starting at offset in file
// return actual bytes
static
ssize_t read_bcast_chunk (uint8_t *Bufpos, int64_t chunk_remaining, info_t *file, int64_t offset,
                          topology_t *T, int node_perm[restrict])
{
  int fd = open(file->path, O_RDONLY);
  if (fd < 0) {
    mprint(MY_PROC, 0, "ERROR: open of %s failed - %s\n", file->path, strerror(errno));
    mpp_exit(1);
  }

  ssize_t  to_read = MIN(chunk_remaining, file->size - offset);
  uint8_t *Ptr     = &Bufpos[0];

  mpp_profile_t sample;
  ssize_t  bytes;
TRY_AGAIN:
  sample = mpp_profile_new();
  bytes = pread(fd, &Ptr[0], MIN(to_read, TUNE_READS), offset);
  if (bytes < 0) {
    mprint(MY_PROC, 0, "ERROR: pread of %s @ %ld failed - %s\n",
           file->path, offset, strerror(errno));
    mpp_exit(1);
  }
  mpp_profile_stop_named(&sample, PREAD_OPCODE, "pread", -1, bytes);
  Ptr += bytes;  // update progress in Buf[]
  if (bytes < to_read) {
    mprint(MY_PROC, (bytes < TUNE_READS) ? 1 : 2,
           "INFO: partial read of %s @ %ld - got %ld of %ld\n",
           file->path, offset, bytes, to_read);
    offset  += bytes;
    to_read -= bytes;
    goto TRY_AGAIN;
  }
  else if (bytes > to_read) {
    mprint(MY_PROC, 0, "ERROR: fatal - bytes %ld  to_read %ld\n", bytes, to_read);
    mpp_exit(1);
  }
  mprint(MY_PROC, DEBUG, ">>> read %12ld bytes\n", bytes);

  // share with others (leaders only) by perm
  // Note: I think it's advantageous to have large, but not huge messages
  const int64_t max = 1L<<20;
  for (int64_t i = 0; i < bytes; i += max) {
    int64_t iter = MIN(max, bytes-i);
    
    for (int j = 0; j < T->node_count; j++) {
      int pe = T->leader_arr[node_perm[j]];
      if (MY_PROC != pe)
        mpp_put(&Bufpos[0], &Bufpos[0], iter, pe);
    }
    Bufpos += iter;
  }

  if (close(fd) < 0) {
    mprint(MY_PROC, 0, "WARNING: close of %s failed - %s\n", file->path, strerror(errno));
  }

  return bytes;
}

// Buf contains file data covering [start_bytes, stop_bytes)
// pwrite all relevant files in that range
// Note: no collectives allowed in this routine...

static
int do_pe_writes(const char *out_dir, info_t *files, int64_t file_count,
                 uint8_t *Buf, int64_t start_bytes, int64_t stop_bytes)
{
  // Buf contains a slice of files corresponding to [start_bytes, stop_bytes)
  // pwrite all relevant file(s) to out_dir

  for (int64_t i = 0; i < file_count; i++) {
    if ((files[i].global_offset + files[i].size) > start_bytes) {
      if (files[i].global_offset >= stop_bytes) {
        goto DONE;
      }

      off_t offset =
        (start_bytes <= files[i].global_offset) ? 0 : (start_bytes - files[i].global_offset);
      ssize_t to_write = MIN(files[i].size - offset, stop_bytes - (offset + files[i].global_offset));
      
      // open and pwrite a file (or file slice)

      mpp_string *s = mpp_string_new("");
      mpp_string_append_printf(s, "%s/%s", out_dir, basename(files[i].path));
      char *path = s->str;
      int fd = open(path, O_CREAT | O_WRONLY, files[i].mode);
      if (fd < 0) {
        mprint(MY_PROC, 0, "ERROR: open of %s failed - %s\n", path, strerror(errno));
        mpp_exit(1);
      }

      if (0 == offset) { // only need to do this once
        if (chmod(path, files[i].mode))
          mprint(MY_PROC, 0, "WARNING: chmod of %s failed - %s\n", path, strerror(errno));
        if (chown(path, -1 /* same owner */, files[i].gid))
          mprint(MY_PROC, 0, "WARNING: chown of %s failed - %s\n", path, strerror(errno));
      }

      mpp_profile_t sample;
    TRY_AGAIN:
      sample = mpp_profile_new();
      int64_t buf_offset = files[i].global_offset + offset - start_bytes;
      ssize_t bytes = pwrite(fd, &Buf[buf_offset], MIN(to_write, TUNE_WRITES), offset);
      if (bytes < 0) {
        mprint(MY_PROC, 0, "ERROR: pwrite of %s (fd %d) @ %ld failed - %s\n",
               path, fd, offset, strerror(errno));
        mprint(MY_PROC, 0, "ERROR: bytes %ld  to_write %ld  %ld\n", bytes, to_write, buf_offset);
        mpp_exit(1);
      }
      mpp_profile_stop_named(&sample, PWRITE_OPCODE, "pwrite", -1, bytes);
      if (bytes < to_write) {
        mprint(MY_PROC, (bytes < TUNE_WRITES) ? 1 : 2,
               "INFO: partial write of %s @ %ld - got %ld of %ld\n",
               path, offset, bytes, to_write);
        offset   += bytes;
        to_write -= bytes;
        goto TRY_AGAIN;
      }
      else if (bytes > to_write) {
        mprint(MY_PROC, 0, "ERROR: fatal - bytes %ld  to_write %ld\n", bytes, to_write);
        mpp_exit(1);
      }
      mprint(MY_PROC, DEBUG, ">>> wrote %12ld bytes\n", bytes);
      
      // cleanup for this file
      if (close(fd) < 0) {
        mprint(MY_PROC, 0, "WARNING: close of %s failed - %s\n", path, strerror(errno));
      }
      mpp_string_free(s, true);
    }
  }
  
DONE:
  return 0;
}

// spread writes across PEs on same node

static
int do_writes (const char *out_dir, info_t *files, int64_t file_count, topology_t *T,
               uint8_t *Buf, int64_t start_bytes, int64_t stop_bytes, bool multi_writer)
{
  static long Node_pos = 0;  // must be symmetric
  Node_pos = start_bytes;
  mpp_barrier(1);  // make sure all have set Node_pos

  if (multi_writer) {
    // parcel out these chunks using atomics...
    const int64_t chunk = TUNE_WRITES;

    int64_t file_idx = 0;
    while (1) {
      // get pos and lock
      long get_node_pos;
      long spin_count = 0;
      do {
        get_node_pos = mpp_long_swap(&Node_pos, -1, T->my_leader);
        if (spin_count++ > 100) {
          mpp_nanosleep(1.0e3);  // sleep 1 microsecond
        }
      } while (get_node_pos < 0);
    
      if (get_node_pos >= stop_bytes) {
        // release lock and done
        mpp_long_swap(&Node_pos, get_node_pos, T->my_leader);
        goto DONE;
      }

      int64_t my_stop = MIN(get_node_pos + chunk, stop_bytes);
      mpp_long_swap(&Node_pos, my_stop, T->my_leader);  // update peers on node

      while (file_idx < file_count &&
             (files[file_idx].global_offset + files[file_idx].size) <= get_node_pos) {
        file_idx++;
      }

      mprint(MY_PROC, DEBUG, "write with pos %12ld  stop %12ld  diff %8ld\n",
             get_node_pos, my_stop, my_stop-get_node_pos);
      if (false == T->is_leader) {
        // non-leaders must grab from leader's Buf
        // (fast if intranode optimization available)
        mpp_get(&Buf[get_node_pos-start_bytes], &Buf[get_node_pos-start_bytes],
                my_stop-get_node_pos, T->my_leader);
      }
      int ret = do_pe_writes(out_dir,
                             &files[file_idx],
                             file_count - file_idx,
                             &Buf[get_node_pos-start_bytes],
                             get_node_pos,
                             my_stop);
      mpp_assert(0 == ret);
    }
  }
  else {  // only the leaders write
    if (T->is_leader) {
      int ret = do_pe_writes(out_dir, &files[0], file_count, &Buf[0], start_bytes, stop_bytes);
      mpp_assert(0 == ret);
    }
  }

DONE:
  mpp_barrier(1);  // protect Node_pos
  return 0;
}

// returns 0 on success
// in case of partial success, note that some files may have been written...
int do_bcast (const char *out_dir, info_t *files, int64_t file_count,
              topology_t *T, uint8_t *Buf, int64_t buf_size,
              int64_t chunk_size, bool multi_writer, bool read_only)
{
  int     ret = 0;
  int64_t i;

  int64_t tot_bytes = 0;
  for (i = 0; i < file_count; i++)
    tot_bytes += files[i].size;

  mpp_assert(0 == (buf_size % chunk_size));

  // we want a permutation on nodes
  int *my_perm = malloc(T->node_count * sizeof(int));
  mpp_assert(NULL != my_perm);
  make_perm(T->node_count, &my_perm[0], MY_PROC /* my unique seed */, 0);

  int64_t file_idx = 0;  // index of file I'm looking at

  mprint(0, 0, "starting bcast...\n");
  
  // we are going to work on buf_size chunks in a synchronous manner:
  for (int64_t start_bytes = 0; start_bytes < tot_bytes; start_bytes += buf_size) {
    int64_t stop_bytes = MIN(start_bytes + buf_size, tot_bytes);

    if (mprint_get_level() >= DEBUG) {  // reduce mprint_all overhead    
      mprint_all(0, "INFO: start %12ld  stop %12ld\n", start_bytes, stop_bytes);
    }

    static mpp_job_t mpp_job;
    mpp_job_init(&mpp_job, start_bytes, chunk_size, stop_bytes,
                 MPP_JOB_BALANCE_CHUNK(1), MPP_JOB_CP_DISABLE());

    // here we load-balance chunk_size pieces within [start_bytes, stop_bytes]
    uint64_t chunk_pos;
    while (MPP_JOB_NONE != (chunk_pos = mpp_job_next(&mpp_job, false))) {
      uint64_t chunk_stop = MIN(chunk_pos + chunk_size, tot_bytes);
      
      // must find relevant files:
      while (files[file_idx].global_offset < chunk_stop && chunk_pos < chunk_stop) {
        mprint(MY_PROC, DEBUG, "offset %12ld  idx %5ld  pos %12ld  stop %12ld\n",
               files[file_idx].global_offset, file_idx, chunk_pos, chunk_stop);
        if ((files[file_idx].global_offset + files[file_idx].size) <= chunk_pos) {
          // advance / keep looking
          file_idx += 1;
          continue;
        }
        // we have work to do:
        int64_t file_local_offset = chunk_pos - files[file_idx].global_offset; 
        int64_t bytes_done = read_bcast_chunk(&Buf[chunk_pos - start_bytes],  // location in symm buffer
                                              chunk_stop - chunk_pos,         // max bytes to process
                                              &files[file_idx],               // current file
                                              file_local_offset,              // offset in current file
                                              T,
                                              &my_perm[0]);
                                              
        chunk_pos += bytes_done;
      }
    }
    mpp_barrier(1);
    mpp_job_fin(&mpp_job);

    if (!read_only) {
      // now all PEs have the data covering [start_bytes, stop_bytes] available
      do_writes(out_dir, &files[0], file_count, T, &Buf[0],
                start_bytes, stop_bytes, multi_writer);
    }
  }

  // cleanup
  free(my_perm);

  return ret;
}

void get_topology (topology_t *T) 
{
  mpp_node_t nd;
  memset(&nd, 0, sizeof(nd));  // required for cleanup to work
    
  nd = mpp_node_query(MPP_NODE_CREATE_LIST);
  mpp_assert(nd.node_count <= MAX_NODES);
    
  T->node_count = nd.node_count;
  if (0 == nd.pe_index)
    T->is_leader = true;
  T->my_leader = nd.list[0];
    
  // 0 will make a list of all node leaders
  static int leader_pe_number = -1;
  if (T->is_leader)
    leader_pe_number = MY_PROC;
  mpp_barrier(1);
    
  if (0 == MY_PROC) {
    int j = 0;
    for (int i = 0; i < PROCS; i++) {
      int read_pe_number;
      mpp_get(&read_pe_number, &leader_pe_number, 1, i);
      if (read_pe_number >= 0) {
        mpp_assert(j < T->node_count);
        T->leader_arr[j++] = i;
      }
    }   
    mpp_assert(j == T->node_count);
  }
  mpp_barrier(1);
  // share list with other PEs
  mpp_broadcastmem(&T->leader_arr[0], T->node_count * sizeof(T->leader_arr[0]), 0);
  for (int i = 0; i < T->node_count; i++)
    mprint_np(PROCS-1, 1, "leader[%5d] = %8d\n", i, T->leader_arr[i]);

  free(nd.list);
}

int main (int argc, char *argv[])
{
  int64_t buf_size   = get_amount("4g");
  int64_t chunk_size = buf_size / 128;

  char *file_path = NULL;
  char *in_dir    = NULL;
  char *out_dir   = NULL;
  
  bool multi_writer = false;
  bool trial_run    = false;
  bool read_only    = false;
  bool quiet        = true;

#if __CRAYXC 
  multi_writer = true;  // has intranode optimization
#endif
  
  argc = mpp_util_init(argc, argv, NULL);
  
  if (argc < 5) {
    goto USAGE;
  }

  // set default umask
  umask(077);
  {
    int opt;
    while ((opt = getopt(argc, argv, "i:f:o:u:b:m:c:q:trh")) >= 0) {
      switch (opt) {
        case 'i':
          in_dir = optarg;
          break;
          
        case 'f':
          file_path = optarg;
          break;
          
        case 'o':
          out_dir = optarg;
          break;

        case 'u':
          umask(strtol(optarg, NULL, 0));
          break;

        case 'b':
          buf_size = get_amount(optarg);
          break;

        case 'm':
          multi_writer = atoi(optarg);
          break;

        case 'c':
          chunk_size = get_amount(optarg);
          break;

        case 'q':
          quiet = atoi(optarg);
          break;

        case 't':
          trial_run = true;
          break;

        case 'r':
          read_only = true;
          break;

        case 'h':
        default:
        USAGE:
          mprint_np(0, 0,
                    "Usage:\t%s [-f <file list> | -i <in dir>] -o <out dir> <args>\n"
                    "\t-b <int>    (symmetric) buffer size per broadcast iteration [S]\n"
                    "\t-c <int>    (max) size for reads/writes [S]\n"
                    "\t-u <int>    umask for new files\n"
                    "\t-m <0|1>    multiple writers per node (0->no, 1->yes)\n"
                    "\t-q <0|1>    quiet (0->print timing details, 1->supress timing details)\n"
                    "\t-t          if set, do a quick test run (no data files written)\n"
                    "\t-r          if set, do a test job with read+bcast only (no data files written)\n"
                    "\t-h          help\n"
                    "\t\n"
                    "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n"
                    "\t                               K, M, G, T, P for 1000^x\n"
                    "\t\n"
                    , basename(argv[0]));
        
          // print MPP options and exit<-true
          mpp_usage(true);
          break;
      }
    }
    const size_t mb = 1L<<20;
    
    if (buf_size < mb || (0 != buf_size % mb)) {
      mprint_np(0, 0, "ERROR: buf_size must a positive multiple of 1MiB (should probably be >= 1GiB)\n");
      goto USAGE;
    }
    if (chunk_size < mb || (0 != chunk_size % mb)) {
      mprint_np(0, 0, "ERROR: chunk_size must a positive multiple of 1MiB (should probably be >= 1GiB)\n");
      goto USAGE;
    }
    if (chunk_size > buf_size) {
      mprint_np(0, 0, "ERROR: chunk_size cannot exceed buf_size\n");
      goto USAGE;
    }
    if (file_path && in_dir) {
      mprint_np(0, 0, "ERROR: can only set one of -f and -i\n");
      goto USAGE;
    }
    if (! (file_path || in_dir)) {
      mprint_np(0, 0, "ERROR: must specify -f or -i\n");
      goto USAGE;
    }
    if (NULL == out_dir) {
      mprint_np(0, 0, "ERROR: must specify -o\n");
      goto USAGE;
    }
    mprint_np(0, 0, "running with buf_size %ld MiB  chunk_size %ld MiB  umask 0%03o\n",
              buf_size/mb, chunk_size/mb, get_umask());
    mprint_np(0, 0, "tuning parameters:  reads %.2f MiB  writes %.2f MiB  multi-writer %d\n",
              TUNE_READS/(double)mb, TUNE_WRITES/(double)mb, multi_writer);
  }

  btimer_t bt = btimer_init();
  double t;

  // do some setup
  static topology_t T;  // symmetric struct of topology info
  get_topology(&T);
  
  uint8_t *Buf = mpp_alloc(buf_size);
  if (NULL == Buf) {
    mprint_np(0, 0, "ERROR: failed to allocate symmetric buffer of size %.1f MiB\n",
              buf_size/(double)(1L<<20));
    mpp_exit2(1, 1.0e7);
  }

  int64_t file_count = 0;
  info_t *files = prep_files(in_dir, file_path, &file_count);

  if (file_count > 0) {
    int64_t tot = 0;

    for (int64_t i = 0; i < file_count; i++)
      tot += files[i].size;
    mprint_np(0, 0, "running on %ld files of total size %.3f GiB\n", file_count, tot/(double)(1L<<30));
  }

  setup_unique_output_dirs (out_dir, T.is_leader);
  t = btimer_update(&bt);
  mprint(0, 0, "time in setup:\t%6.2f secs\n", t);
  
  if (trial_run)
    goto DONE;

  int ret = do_bcast(out_dir, &files[0], file_count, &T, Buf, buf_size,
                     chunk_size, multi_writer, read_only);
  if (ret) {
    mprint(0, 0, "ERROR: bcast failed - ret %d\n", ret);
    mpp_exit(1);
  }
  mprint(0, 0, "SUCCESS\n");
  t = btimer_update(&bt);
  mprint(0, 0, "time in bcast:\t%6.2f secs\n", t);
  
DONE:
  // cleanup
  free(files);
  mpp_free(Buf);

  if (quiet) {
    // disable summary/timing output
    mprint_set_filter(NULL);  // set to nothing
  }
  
  mpp_util_end();  // this exits
}
