#if defined(HAVE_CONFIG_H)
# include "config.h"
#endif

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <regex.h>
#include <sched.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "hardware.h"
#include "hw/internal.h"

typedef enum hw_type_t
{
  MACHINE = 0,
  SOCKET,
  CORE,
  PU,
  LAST
} hw_type_t;

enum hw_error {
  hw_err_FILE = 2,   // system file missing, protected, or empty
  hw_err_DIRECTORY,  // system directory missing or protected
  hw_err_REGEXP,     // internal error: bad regular expression
  hw_err_RANGE,      // unable to parse a range of integers
  hw_err_BITMASK,    // unable to parse a bitmask
  hw_err_EMPTY,      // bitmask is unexpectedly empty
  hw_err_NUMBERS,    // numbering of hardware units is invalid
  hw_err_THREADS,    // data on threads (PUs) is inconsistent
  hw_err_CORES,      // data on cores is inconsistent
  hw_err_SOCKETS,    // data on sockets is inconsistent
};

typedef struct node_t
{
  struct node_t  *parent;
  struct node_t **child;
  int             child_count;
  int             pid;
  int             lid;
  bool            exclude;
} node_t;

typedef struct row_t
{
  node_t  *list;        // indexed by pid
  node_t **valid;       // indexed by lid
  int      count;
  int      exclude;
} row_t;

// GLOBAL STATE
static row_t      machine[LAST]    = { { NULL } };
static int       *pid_to_lid       = NULL;
static int       *lid_to_pid       = NULL;
static int        cpu_id_limit     = 0;  // counts CPUs
static size_t     cpu_set_size     = 0;  // measured in bytes
static cpu_set_t *process_cpu_mask = NULL;
static cpu_set_t *loom_cpu_mask    = NULL;
static bool       machine_broken   = false;

static cpu_set_t*
alloc_cpu_mask(int limit, size_t *mask_bytes)
{
  if (limit < CPU_SETSIZE)
    limit = CPU_SETSIZE;
  cpu_set_t* mask = CPU_ALLOC(limit);
  size_t size = CPU_ALLOC_SIZE(limit);
  CPU_ZERO_S(size, mask);
  if (mask_bytes != NULL)
    *mask_bytes = size;
  return mask;
}

static void
free_child_lists(node_t* n)
{
  for (int i = 0; i < n->child_count; i++)
    free_child_lists(n->child[i]);
  free(n->child);
}

static char*
read_line_from_file(const char* path)
{
  FILE* io = fopen(path, "r");
  if (io == NULL)
    return NULL;

  char* line = NULL;
  int i = 0, c;

  while ((c = fgetc(io)) != '\n' && c != EOF) {
    line = realloc(line, i + 1);
    line[i++] = c;
  }

  if (i > 0 || c == '\n') {
    line = realloc(line, i + 1);
    line[i++] = '\0';
  }

  fclose(io);
  return line;
}

// "0-47" -> count=48, *list = {0,1,2,...,47}
// "0"    -> count=1,  *list = {0}
// "0-11,16-27" -> count=24, *list = {0,1,...,11,16,17,...,27}
// on failure, *_list is set to NULL; the caller need not clean up
static int
parse_ranges(const char* path, int* _count, int** _list)
{
  char* line = read_line_from_file(path);
  if (line == NULL)
    return hw_err_FILE;

  regex_t re;
  if (regcomp(&re, "([0-9]+)(-([0-9]+))?", REG_EXTENDED) != 0) {
    free(line);
    *_list = NULL;
    return hw_err_REGEXP;
  }

  int count = 0, rv = 0;
  int* list = NULL;

  for (char* tokenize = line, *token;
       (token = strtok(tokenize, ",")) != NULL;
       tokenize = NULL) {
    regmatch_t capture[4];
    if (regexec(&re, token, 4, capture, 0) != 0) {
      free(list);
      list = NULL;
      rv = hw_err_RANGE;
      break;
    }

    token[capture[1].rm_eo] = '\0';
    int a = strtoul(&token[capture[1].rm_so], NULL, 0);
    int b = a;

    if (capture[3].rm_so != -1) {
      token[capture[3].rm_eo] = '\0';
      b = strtoul(&token[capture[3].rm_so], NULL, 0);
    }

    // Insist on nonempty ranges and increasing values
    if (b < a || (count > 0 && a <= list[count - 1])) {
      free(list);
      list = NULL;
      rv = hw_err_RANGE;
      break;
    }

    int c = b - a + 1;
    list = realloc(list, (count + c) * sizeof(int));
    for (int i = 0; i < c; i++)
      list[count + i] = a + i;
    count += c;
  }

  regfree(&re);
  free(line);
  *_count = count;
  *_list = list;
  return rv;
}

// 000001,00000100 -?
//   a[0]  = 8
//   a[1]  = 32
//   count = 2
static int
parse_mask(const char* path, int a[], int* count)
{
  char* line = read_line_from_file(path);
  if (line == NULL)
    return hw_err_FILE;

  regex_t re;
  if (regcomp(&re, "((.+),)?([0-9a-f]+)$", REG_EXTENDED) != 0)
    return hw_err_REGEXP;

  *count = 0;

  for (int i = 0; ;) {
    regmatch_t capture[4];
    if (regexec(&re, line, 4, capture, 0) != 0)
      return hw_err_BITMASK;

    uint32_t v = strtoul(&line[capture[3].rm_so], NULL, 16);
    for (int j = 0; j < 32; j++, i++)
      if ((v >> j) & 1)
        a[(*count)++] = i;

    if (capture[2].rm_so < 0)
      break;
    line[capture[2].rm_eo] = '\0';
  }

  regfree(&re);
  free(line);

  if (*count == 0)
    return hw_err_EMPTY;
  return 0;
}

static void
assign_lid(node_t* n, int lid[], int level)
{
  n->lid = lid[level]++;

  if (n->child_count == 0) {
    lid_to_pid[n->lid] = n->pid;
    pid_to_lid[n->pid] = n->lid;
  }

  for (int i = 0; i < n->child_count; i++)
    assign_lid(n->child[i], lid, level + 1);
}

static bool
assign_exclude(node_t* n, int level)
{
  bool v = (n->child_count > 0) || n->exclude;
  for (int i = 0; i < n->child_count; i++)
    v &= assign_exclude(n->child[i], level + 1);

  n->exclude = v;
  if (n->exclude)
    machine[level].exclude += 1;

  return n->exclude;
}

// Fallback on older linux system that lacks online file
static int
online_cpu_fallback(int* _count)
{
  // Count directories in /sys/devices/system/cpu
  DIR* d = opendir("/sys/devices/system/cpu");
  if (d == NULL)
    return hw_err_DIRECTORY;

  int c = 0;
  for (struct dirent* e = NULL; (e = readdir(d)) != NULL; ) {
    // if the filename matches "cpu[0-9]+", count it as a cpu
    if (strncmp(e->d_name, "cpu", 3) != 0)
      continue;
    int n = strspn(&e->d_name[3], "0123456789");
    c += (n > 0 && e->d_name[n + 3] == 0);
  }

  closedir(d);
  *_count = c;
  return 0;
}

// Set process affinity mask from an environment variable
static int
set_affinity_from_environment(const char* variable_name, int pu_count,
                              const int lid_to_pid[])
{
  char* mask_string = getenv(variable_name);
  if (mask_string == NULL)
    return 1;

  uint64_t* loom_mask = NULL;
  int count = 0;
  int weight = 0;

  if (loom_parse_hex(&loom_mask, &count, &weight, mask_string) != 0) {
    fprintf(stderr, "LOOM: ignoring invalid %s '%s'\n", variable_name, mask_string);
    return 1;
  }
  if (weight == 0)
    return 1;

  size_t mask_size = 0;
  cpu_set_t* cpu_mask = alloc_cpu_mask(count, &mask_size);

  // Iterate over the LOOM_CPU_MASK
  for (int i = 0; i < count; i++)
    if ((loom_mask[i >> 6] >> (i & 0x3f)) & 1) {
      if (i >= pu_count) {
        fprintf(stderr, "LOOM: ignoring bits in %s beyond bit %u\n",
                variable_name, pu_count);
        break;
      }
      CPU_SET_S((lid_to_pid ? lid_to_pid[i] : i), mask_size, cpu_mask);
    }

  int err = sched_setaffinity(0, mask_size, cpu_mask);
  if (err)
    perror(variable_name);
  CPU_FREE(cpu_mask);
  free(loom_mask);

  return err;
}

static void
add_node_to_parent(node_t* C, node_t* P)
{
  C->parent = P;
  P->child = realloc(P->child, (P->child_count + 1) * sizeof(node_t *));
  P->child[P->child_count] = C;
  P->child_count += 1;
}

/* hw_create builds a topology tree from the PU up to the machine level
 *
 * /sys/devices/system/cpu/online and /sys/devices/system/cpu[0-9]+/topology
 * are used to build the tree
 *
 * Example:
 *
 * /sys/devices/system/cpu/online                               0-47
 * /sys/devices/system/cpu/cpu47/topology/physical_package_id   1
 * /sys/devices/system/cpu/cpu47/topology/core_id               13
 * /sys/devices/system/cpu/cpu47/topology/thread_siblings       008000,00800000
 * /sys/devices/system/cpu/cpu47/topology/thread_siblings_list  23,47
 * /sys/devices/system/cpu/cpu47/topology/core_siblings         00fff0,00fff000
 * /sys/devices/system/cpu/cpu47/topology/core_siblings_list    12-23,36-47
 *
 * core_id are assigned by chip manufacturer and not necessarily sequential.
 * This number is NOT what this module calls 'physical id' or 'pid'.  See below.
 *
 * thread_siblings shows which PUs are on the same physical core.
 * core_siblings shows which PUs are on the same socket.
 *
 * The online file is read to determine the number of PU.  PU X has a
 * corresponding directory /sys/devices/system/cpu/cpuX.  The module calls X
 * the 'physical id' or 'pid'.  machine[PU].list stores the pids, but is
 * indexed by arbitrary numbers starting at 0, with pids increasing.
 *
 * One the leaves of the topology tree are determined, the thread siblings
 * files are used to group up hyperthreads and assign 'local id' or 'lid'.  lid
 * values are 0-based, sequential and near-by numbers indicate physical
 * proximity.  For example, on an 24-core IvyBridge system with hyperthreading,
 * cores with pids 0 & 24 share the same physical core.  These two PUs have lid
 * values 0 & 1.
 *
 * Since the core_id is processor specific and details of physical_package_id
 * are not known, this module assigns pid values to cores and sockets in a
 * first-come, first-assigned manner.  So when PU 0 is examined, its core is
 * assigned pid/lid 0 and that core's socket is assigned pid/lid 0.  The PUs
 * are examined in pid order and as new cores or sockets are needed, the pid
 * for that level of the topology tree is incremented.
 *
 * Once the topology tree is built, LOOM_CPU_SET or LOOM_LOCALITY_SET is
 * optionally used to modify the process CPU mask.  The CPU mask is then used to
 * exclude PUs that are not active in the mask.  The topology tree is traversed
 * and internal nodes are excluded if all children are excluded.
 *
 * Finally, at each level of the topology tree a list of valid (non-excluded)
 * entities is created.  The valid lists are indexed in lid order.
 */

static void
topology_path(char path[PATH_MAX], int pid, const char* fname)
{
  snprintf(path, PATH_MAX, "/sys/devices/system/cpu/cpu%u/topology/%s",
           pid, fname);
}

int
loom_hw_create(void)
{
  // Allow multiple creates
  if (machine_broken || machine[MACHINE].count > 0)
    return machine_broken;
  machine_broken = true;

  // PROCESSING UNITS (hardware threads)
  int pu_count, *pu_list;
  int rc = parse_ranges("/sys/devices/system/cpu/online", &pu_count, &pu_list);
  if (rc != 0) {
    if (online_cpu_fallback(&pu_count) != 0)
      return rc;
    pu_list = malloc(pu_count * sizeof(int));
    for (int i = 0; i < pu_count; i++)
      pu_list[i] = i;
  }
  if (pu_count <= 0) {
    free(pu_list);
    return hw_err_NUMBERS;
  }

  machine[PU].list = calloc(pu_count, sizeof(node_t));
  machine[PU].count = pu_count;
  for (int i = 0; i < pu_count; i++)
    machine[PU].list[i].pid = pu_list[i];

  // Now compute the inverse mapping of pu_list
  const int pid_limit = pu_list[pu_count - 1] + 1;
  int pid_to_index[pid_limit];
  for (int pid = 0; pid < pid_limit; pid++)
    pid_to_index[pid] = -1;
  for (int i = 0; i < pu_count; i++)
    pid_to_index[pu_list[i]] = i;
  free(pu_list);

  // CORES
  int list[pu_count];
  int count;
  char path[PATH_MAX];

  topology_path(path, machine[PU].list[0].pid, "thread_siblings");
  rc = parse_mask(path, list, &count);
  if (rc != 0)
    return rc;

  if (pu_count % count)
    return hw_err_CORES;
  int core_count = pu_count / count;
  machine[CORE].list = calloc(core_count, sizeof(node_t));
  machine[CORE].count = core_count;
  int core_id = 0;

  for (int i = 0; i < pu_count; i++)
    if (machine[PU].list[i].parent == NULL) {
      int j = machine[PU].list[i].pid;
      topology_path(path, j, "thread_siblings");
      if ((rc = parse_mask(path, list, &count)) != 0)
        return rc;
      if (list[0] != j)
        return hw_err_THREADS;

      node_t* P = &machine[CORE].list[core_id];
      P->pid = core_id;
      core_id += 1;

      for (int j = 0; j < count; j++) {
        if (list[j] < 0 || list[j] >= pid_limit)
          return hw_err_THREADS;
        int index = pid_to_index[list[j]];
        if (index < 0)
          return hw_err_THREADS;
        add_node_to_parent(&machine[PU].list[index], P);
      }
    }

  if (core_id != core_count)
    return hw_err_CORES;

  // SOCKETS
  topology_path(path, machine[PU].list[0].pid, "core_siblings");
  rc = parse_mask(path, list, &count);
  if (rc != 0)
    return rc;
  if (pu_count % count)
    return hw_err_SOCKETS;

  int socket_count = pu_count / count;
  machine[SOCKET].list = calloc(socket_count, sizeof(node_t));
  machine[SOCKET].count = socket_count;
  int socket_id = 0;

  for (int i = 0; i < pu_count; i++)
    if (machine[PU].list[i].parent->parent == NULL) {
      int j = machine[PU].list[i].pid;
      topology_path(path, j, "core_siblings");
      if ((rc = parse_mask(path, list, &count)))
        return rc;
      if (list[0] != j)
        return hw_err_CORES;

      node_t* P = &machine[SOCKET].list[socket_id];
      P->pid = socket_id;
      socket_id += 1;

      for (int j = 0; j < count; j++) {
        if (list[j] < 0 || list[j] >= pid_limit)
          return hw_err_THREADS;
        int index = pid_to_index[list[j]];
        if (index < 0)
          return hw_err_THREADS;
        node_t* C = machine[PU].list[index].parent;
        if (C->parent == NULL)
          add_node_to_parent(C, P);
      }
    }

  if (socket_id != socket_count)
    return hw_err_SOCKETS;

  // MACHINE
  machine[MACHINE].list = calloc(1, sizeof(node_t));
  machine[MACHINE].count = 1;
  node_t* P = &machine[MACHINE].list[0];
  for (int i = 0; i < machine[SOCKET].count; i++)
    add_node_to_parent(&machine[SOCKET].list[i], P);

  // Assign logical id
  int lid[LAST] = {0};
  pid_to_lid = calloc(pid_limit, sizeof(int));
  lid_to_pid = calloc(pu_count, sizeof(int));
  assign_lid(&machine[MACHINE].list[0], lid, 0);

  // Get original process mask
  if (process_cpu_mask == NULL) {
    cpu_id_limit = pu_count;
    process_cpu_mask = alloc_cpu_mask(cpu_id_limit, &cpu_set_size);
    sched_getaffinity(0, cpu_set_size, process_cpu_mask);
  }

  // Try LOOM_CPU_SET and then LOOM_LOCALITY_SET to update process affinity
  if (set_affinity_from_environment("LOOM_CPU_SET", pu_count, NULL) != 0)
    set_affinity_from_environment("LOOM_LOCALITY_SET", pu_count, lid_to_pid);

  loom_cpu_mask = alloc_cpu_mask(cpu_id_limit, NULL);
  sched_getaffinity(0, cpu_set_size, loom_cpu_mask);
  for (int i = 0; i < pu_count; i++) {
    int j = machine[PU].list[i].pid;
    machine[PU].list[i].exclude = !CPU_ISSET_S(j, cpu_set_size, loom_cpu_mask);
  }

  // Traverse tree and exclude parents if all children excluded
  assign_exclude(&machine[MACHINE].list[0], 0);

  // Create list of valid PIDs per row, update row count
  for (int i = 0; i < LAST; i++) {
    machine[i].count -= machine[i].exclude;
    machine[i].valid  = calloc(machine[i].count, sizeof(node_t *));

    // Iterate through entities in lid order, add to list if not excluded
    if (i == PU)
      for (int j = 0, k = 0; k < machine[i].count; j++) {
        int index = pid_to_index[lid_to_pid[j]];
        if (!machine[i].list[index].exclude)
          machine[i].valid[k++] = &machine[i].list[index];
      }
    else
      for (int j = 0, k = 0; k < machine[i].count; j++) {
        if (!machine[i].list[j].exclude)
          machine[i].valid[k++] = &machine[i].list[j];
      }
  }

  machine_broken = false;
  return 0;
}

int
loom_hw_destroy(void)
{
  if (machine[MACHINE].list != NULL)
    free_child_lists(&machine[MACHINE].list[0]);
  for (int i = 0; i < LAST; i++) {
    free(machine[i].list);
    free(machine[i].valid);
  }
  memset(machine, 0, sizeof(machine));

  CPU_FREE(process_cpu_mask);
  CPU_FREE(loom_cpu_mask);
  process_cpu_mask = NULL;
  loom_cpu_mask = NULL;
  cpu_set_size = 0;

  free(lid_to_pid);
  free(pid_to_lid);
  lid_to_pid = NULL;
  pid_to_lid = NULL;

  machine_broken = false;
  return 0;
}

int
loom_hw_default_threads(void)
{
  return machine_broken ? 1 : loom_hw_at_level(CORE);
}

int
loom_hw_depth(void)
{
  return LAST;
}

int
loom_hw_level_index(loom_hw_level_t level)
{
  switch(level)
  {
    case LOOM_HW_MACHINE: return MACHINE;
    case LOOM_HW_SOCKET : return SOCKET;
    case LOOM_HW_CORE   : return CORE;
    case LOOM_HW_PU     : return PU;
    default             : return -1;
  }
}

int
loom_hw_at_level(int level)
{
  return machine_broken ? 1 : machine[level].count;
}

// Descend from node n to all valid leaf nodes and set
// the corresponding bits in mask
static void
assign_mask(cpu_set_t* mask, node_t* n)
{
  if (n->child_count > 0)
    for (int i = 0; i < n->child_count; i++)
      assign_mask(mask, n->child[i]);
  else if (! n->exclude)
    CPU_SET_S(n->pid, cpu_set_size, mask);
}

// Construct a CPU mask and set it for thread
// level determines the depth in the topology tree
// thread_id and thread_count are used to determine which
// entry in the valid list to use.
int
loom_hw_bind(int level, int thread_id, int thread_count)
{
  if (machine_broken || level < 0)
    return 1;

  int32_t width = loom_hw_at_level(level);
  // The goal is "spreading out the threads as much as possible", per the
  // documentation.  The formula below does the most natural thing when
  // thread_count divides width, and does something reasonable in general.
  int entry = (thread_id * width) / thread_count;

  cpu_set_t* mask = alloc_cpu_mask(cpu_id_limit, NULL);
  assign_mask(mask, machine[level].valid[entry]);
  sched_setaffinity(0, cpu_set_size, mask);
  CPU_FREE(mask);

  return 0;
}

int
loom_hw_restore_binding(void)
{
  if (process_cpu_mask == NULL)
    return 0;
  return sched_setaffinity(0, cpu_set_size, process_cpu_mask);
}

static int
enumerate_cpu_set(const cpu_set_t* mask, int** pid, int** lid)
{
  int n = 0;
  if (pid)
    *pid = NULL;
  if (lid)
    *lid = NULL;

  for (int i = 0; i < cpu_id_limit; i++)
    if (CPU_ISSET_S(i, cpu_set_size, mask)) {
      if (pid) {
        *pid = realloc(*pid, (n + 1) * sizeof(int));
        (*pid)[n] = i;
      }
      if (lid) {
        *lid = realloc(*lid, (n + 1) * sizeof(int));
        (*lid)[n] = pid_to_lid[i];
      }
      n += 1;
    }

  return n;
}

int
loom_hw_get_thread_binding(int** pid, int** lid)
{
  cpu_set_t* mask = alloc_cpu_mask(cpu_id_limit, NULL);
  sched_getaffinity(0, cpu_set_size, mask);
  int rv = enumerate_cpu_set(mask, pid, lid);
  CPU_FREE(mask);
  return rv;
}

int
loom_hw_get_available(int** pid, int** lid)
{
  if (loom_cpu_mask == NULL)
    return 0;
  return enumerate_cpu_set(loom_cpu_mask, pid, lid);
}

int
loom_hw_cpu_id_limit(void)
{
  return cpu_id_limit;
}

int
loom_hw_get_executing_cpu_os_id(void)
{
#if HAVE_SCHED_GETCPU
  return sched_getcpu();
#else
  int cpu = 0;

  char path[64];
  snprintf(path, sizeof(path), "/proc/self/task/%d/stat", syscall(SYS_gettid));
  char* line = read_line_from_file(path);

  if (line != NULL) {
    regex_t    re;
    regmatch_t capture[2];
    regcomp(&re, "([0-9]+)([0-9]+){3}$", REG_EXTENDED);

    if (regexec(&re, line, 2, capture, 0) == 0) {
      line[capture[1].rm_eo] = '\0';
      cpu = strtoul(&line[capture[1].rm_so], NULL, 10);
    }

    regfree(&re);
    free(line);
  }

  return cpu;
#endif
}

int
loom_hw_save_affinity(char data[])
{
  if (data == NULL)
    return cpu_set_size;
  int err = sched_getaffinity(0, cpu_set_size, (cpu_set_t*) data);
  return err ? 0 : cpu_set_size;
}

int
loom_hw_restore_affinity(const char data[])
{
  // We assume that sched_setaffinity doesn't modify the cpu_set,
  // even though its prototype doesn't specify 'const'.
  return sched_setaffinity(0, cpu_set_size, (cpu_set_t*) data);
}

int
loom_hw_bind_to_mask(bool logical, const uint64_t mask[])
{
  cpu_set_t* cpu_set = alloc_cpu_mask(cpu_id_limit, NULL);
  for (int i = cpu_id_limit - 1; i >= 0; i--)
    if ((mask[i >> 6] >> (i & 63)) & 1)
      CPU_SET_S((logical ? lid_to_pid[i] : i), cpu_set_size, cpu_set);
  int rv = sched_setaffinity(0, cpu_set_size, cpu_set);
  CPU_FREE(cpu_set);
  return rv;
}

#if defined(CONFIG)
#include "hw-test.c"
#endif
