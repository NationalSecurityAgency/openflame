/**
 * @file vis_print.c
 * @brief Functions for printing data and help information to the console
 */

#include "vis_private.h"

#define MS_SORTTYPE    op_data_t
#define MS_SORTKEY     sort_time
#define MS_SORTKEYTYPE double
#include <multisort.h>
#undef MS_SORTKEYTYPE

// Print functions

static void
printEntry(profile_t data, int64_t index)
{
  const char *opstr   = opcodeName(getModule(data), getOpcode(data));
  const char *typestr = opcodeClassName(getModule(data), getOpcode(data));

  printf("Sample ID: %15ld\n", index);
  printf("Start:     %15.6lf sec\n", (double)data.start / TIME_RESOLUTION);
  printf("Stop:      %15.6lf sec\n", (double)data.stop / TIME_RESOLUTION);
  printf("Duration:  %15.6g sec\n", ((double)data.stop - (double)data.start) / TIME_RESOLUTION);
  printf("Opcode:    %15s, (%s, 0x%02x)\n", opstr, typestr, getOpcode(data));
  uint16_t thread_id = getThreadID(data);
  printf("Thread:    %15d\n", thread_id);
  if (data.other_pe < 0)
    printf("Other PE:  %15s\n", "N/A");
  else
    printf("Other PE:  %15d\n", data.other_pe);
  printf("Data:      %15ld\n\n", data.data);
}

void
printKeys(void)
{
  printf(
      " Keystroke                Actions\n"
      " ----------------------------------------------------------------------------\n"
      " Help\n"
      "  h                       Print this help menu\n\n"

      " Modes/Views\n"
      "  m                       Change mode (cycles through OPCODES, OTHER PE, and DATA modes)\n"
      "  x                       Show transfer rates (P2P or atomic rates from PE i to PE j)\n"
      "  d                       Toggle decimation of samples (ON: helps performance, but\n"
      "                           doesn't display all samples)\n"
      "  t                       Toggle separation of threads within PE space\n"
      "  l                       Cycle through line/starting point/end point modes\n"
      "  c                       Cycle through color modes\n"
      "  -/+                     Decrease/increase marker depth\n\n"

      " Filters\n"
      "  n                       Clear filters\n"
      "  Shift-n                 Invert filters\n"
      "  a                       Show only Atomic operations\n"
      "  p                       Show only all P2P operations (including gets and puts)\n"
      "  f                       Show only Puts\n"
      "  g                       Show only Gets\n"
      "  b                       Show only Sync operations (e.g. barriers)\n"
      "  y                       Show only Reduction operations\n"
      "  k                       Show only Collective operations\n"
      "  j                       Show only MPP JOB operations\n"
      "  .                       Show only Control operations\n"
      "  u                       Show only User-defined operations\n"
      "  0                       Show only samples from module 0\n"
      "  Alt-f                   Show only the selected opcode (set by right clicking on a "
      "sample)\n"
      "  Ctrl-f                  Show only the selected module (set by right clicking on a "
      "sample)\n"
      "  Shift-<filter-key>      Toggle filtering for <filter-key> class (show/hide the opcode "
      "class)\n"
      "  Space                   Cycle through opcode color modes to differentiate within opcode "
      "classes\n\n"

      " Analytics\n"
      "  1                       Compute bandwidth or atomics/sec for samples in time window\n"
      "  2                       Count the number of samples visible in the current detail window\n"
      "  3                       Compute the average message size\n"
      "  4                       Look for PE with low barrier time (straggler)\n"
      "  s                       Print a summary of visible samples according to opcode\n"
      "  Alt-h                   Print a histogram of the visible samples for the selected "
      "opcode\n\n"

      " Navigation\n"
      "  r                       Reset to original scene\n"
      "  z                       Horizontal zoom to markers\n"
      "  Alt-z                   Horizontal zoom to markers\n"
      "  Shift-z                 Vertical zoom to markers\n"
      "  Alt-Shift-z             Zoom to markers (horizontal and vertical)\n"
      "  i                       Zoom in horizontally\n"
      "  o                       Zoom out horizontally\n"
      "  Shift-s                 Sync data to latest sync that stopped prior to the sync point\n"
      "  e                       Show/hide text in scene\n"
      "  Home/End                Vertical zoom out/in\n"
      "  Insert/Delete           Horizontal zoom out/in\n"
      "  PgUp/PgDn               Increase/decrease contrast (OTHER PE mode and transfer rates)\n"
      "  Arrow Keys              Pan up/down/left/right\n"
      "  Ctrl-z                  Undo\n"
      "  Ctrl-Shift-z            Redo\n\n"

      " Control\n"
      "  Ctrl-p                  Print the current parameters\n"
      "  w                       Write a screenshot to a .bmp file\n"
      "  Shift-w                 Write the current parameters to a file\n"
      "  v                       Print the version string\n"
      "  Shift-q                 Quit\n\n");
}

void
printMouse(void)
{
  printf(
      " Mouse Click              Actions\n"
      " -----------------------------------------------------------------------------\n"
      " Mouse Over Detail View\n"
      "  Left click and drag     Grab detail view and pan with mouse\n"
      "  Right click             Show detail of sample under mouse pointer\n"
      "  Middle click            Show detail of sample under mouse without clearing other "
      "summaries\n"
      "  Ctrl-click              Set left, right, or left and right markers to the start, end, or\n"
      "                           start and end of the sample under the mouse when clicking the\n"
      "                           left, right, or middle mouse buttons respectively.\n"
      "  Ctrl-shift-click        Print details of PE samples at time of mouse pointer\n"
      "  Scroll                  Zoom (in/out) centered at mouse pointer\n"
      "  Alt-scroll              Horizontal zoom (in/out) centered at mouse pointer\n"
      "  Shift-scroll            Vertical zoom (in/out) centered at mouse pointer\n"
      "  Alt-left                Set left marker\n"
      "  Alt-right               Set right marker\n"
      "  Shift-left              Set top marker\n"
      "  Shift-right             Set bottom marker\n"
      " Mouse Over Overview\n"
      "  Button down             Set 1st corner of zoom window\n"
      "  Button up               Set 2nd corner of zoom window and zoom to window\n\n");
}

#define EXEC_NAME "vpvis"
#define LIB_NAME  "vprof"

/**
 * Print control documentation for visualizer to stdout.
 */
void
visHelp(void)
{
  printf("\n\n" EXEC_NAME " (a visualization tool for " LIB_NAME
         " profiling data)\n\n"
         " The default display of the data has a detail view (top) and an\n"
         " overview (bottom). The overview shows a zoomed out view of the entire\n"
         " data set (all time and all PEs). There is a black vertical bar that\n"
         " shows time 0, and a box around the area shown in the detail\n"
         " view. Using the mouse, a box can be dragged out in the overview to\n"
         " control the data viewed in the detailed view.\n\n"
         "MODES:\n"
         " There are three main modes; OPCODES, OTHER PE, and DATA modes. In OPCODES mode,\n"
         " each line/point is offset vertically (within the PE's row) by the\n"
         " value of the opcode. In OTHER PE mode the vertical offset is set by the\n"
         " value of \"other_pe\" (with PE 0 at the top). In DATA mode the vertical\n"
         " offset is determined by the value in the data field of the sample. The\n"
         " vertical space is scaled so that the minimum and maximum data values within\n"
         " each opcode class are at the bottom and top (respectively) of the PE's row.\n\n");
  printKeys();
  printMouse();
}

void
printLine(const char *fmt, ...)
{
  va_list vargs;
  va_start(vargs, fmt);
  printf("\x1b[2K\x1b[1G");
  vprintf(fmt, vargs);
  fflush(stdout);
  va_end(vargs);
}

void
printEntries(const control_t *control, const scene_data_t *scene_data, const profile_t **data,
             int64_t filter, int64_t last_opcode)
{
  int64_t pe        = (int64_t)control->mouse_y_min;
  int64_t mapped_pe = getMappedPEUnderMouse(control, scene_data);
  if (mapped_pe < 0) { return; }
  int64_t s   = 0;
  int64_t cnt = 0;

#define MAX_STR_LEN 512

  char pe_str[MAX_STR_LEN + 1] = { 0 };

  // Check if we have a node map
  if (scene_data->node_map != NULL) {
    snprintf(pe_str, MAX_STR_LEN, "PE %ld (host %s, id %ld)", mapped_pe,
             scene_data->node_map[pe].name, scene_data->node_map[pe].id);
  }
  else {
    snprintf(pe_str, MAX_STR_LEN, "PE %ld", mapped_pe);
  }

  if ((control->selected_view == COMM_VIEW) && (scene_data->comm_data != NULL)) {
    int64_t pe_to = (int64_t)control->mouse_x_min;

    if (filter == PUT_FILTER)
      printLine("\n%s to PE %ld : %0.3lf Put GB/sec\n", pe_str, pe_to,
                scene_data->comm_data[pe * (scene_data->limits->max_pe + 1) + pe_to] *
                    TIME_RESOLUTION / (double)(1.0e9));
    else if (filter == GET_FILTER)
      printLine("\n%s to PE %ld : %0.3lf Get GB/sec\n", pe_str, pe_to,
                scene_data->comm_data[pe * (scene_data->limits->max_pe + 1) + pe_to] *
                    TIME_RESOLUTION / (double)(1.0e9));
    else if ((filter & (P2P_OTHER_FILTER | PUT_FILTER | GET_FILTER)) > 0)
      printLine("\n%s to PE %ld : %0.3lf P2P GB/sec\n", pe_str, pe_to,
                scene_data->comm_data[pe * (scene_data->limits->max_pe + 1) + pe_to] *
                    TIME_RESOLUTION / (double)(1.0e9));
    else if ((filter & ATOMIC_FILTER) > 0)
      printLine(
          "\n%s to PE %ld : %0.3lf Atomics/sec\n", pe_str, pe_to,
          scene_data->comm_data[pe * (scene_data->limits->max_pe + 1) + pe_to] * TIME_RESOLUTION);
  }
  else if (control->selected_view == TIME_VIEW) {
    printLine(
        "\n%s at time [%0.6lf : %0.6lf] sec\n"
        "---------------------------------------------------------------\n",
        pe_str, control->mouse_x_min / TIME_RESOLUTION, control->mouse_x_max / TIME_RESOLUTION);

    for (s = 0; s < scene_data->pe_nsamples[pe]; ++s) {
      double sample_start = (double)data[pe][s].start;
      double sample_stop  = (double)data[pe][s].stop;
      if ((sample_stop >= control->mouse_x_min) && (sample_start <= control->mouse_x_max)) {
        opcode_t opcode = getOpcode(data[pe][s]);
        module_t module = getModule(data[pe][s]);
        // Apply the filter...
        if (!opcodeFilter(filter, last_opcode, module, opcode)) continue;
        if (cnt < MAX_ENTRIES) printEntry(data[pe][s], s);
        cnt++;
      }
    }
    if (cnt == 0) {
      printf("No samples at this time for this PE\n");
      fflush(stdout);
    }
    if (cnt > MAX_ENTRIES) printLine("Suppressing %ld entries\n\n\n", cnt - MAX_ENTRIES);
  }
}

void
printScene(const scene_t *scene)
{
  printf("\n\n          SCENE PARAMETERS\n");
  printf("-------------------------------------\n");
  printf("%20s %16d\n", "SCREEN_HEIGHT:", SCREEN_HEIGHT);
  printf("%20s %16d\n", "SCREEN_WIDTH:", SCREEN_WIDTH);
  printf("%20s %16d\n", "time_screen_height:", scene->time_screen_height);
  printf("%20s %16d\n", "comm_screen_height:", scene->comm_screen_height);
  printf("%20s %16d\n", "view_screen_height:", scene->view_screen_height);
  printf("%20s %12.6g sec\n", "x_min:", scene->x_min / TIME_RESOLUTION);
  printf("%20s %12.6g sec\n", "x_max:", scene->x_max / TIME_RESOLUTION);
  printf("%20s %16.6g\n", "y_min:", scene->y_min);
  printf("%20s %16.6g\n", "y_max:", scene->y_max);
  printf("%20s %16.6g\n", "marker_left:", scene->marker_left);
  printf("%20s %16.6g\n", "marker_right:", scene->marker_right);
  printf("%20s %16.6g\n", "marker_top:", scene->marker_top);
  printf("%20s %16.6g\n", "marker_bottom:", scene->marker_bottom);
  printf("%20s %16ld\n", "last_start:", scene->last_start);
  printf("%20s %16.6lf\n", "scaling_power:", scene->power);
  printf("%20s %16.6g\n", "comm_x_min:", scene->comm_x_min);
  printf("%20s %16.6g\n", "comm_x_max:", scene->comm_x_max);
  printf("%20s %16.6g\n", "comm_y_min:", scene->comm_y_min);
  printf("%20s %16.6g\n", "comm_y_max:", scene->comm_y_max);
  printf("%20s            0x%03x\n", "mode:", scene->mode);
  printf("%20s              %3d\n", "color_mode:", scene->color_mode);
  printf("%20s %16d\n", "color_map:", scene->color_map);
  printf("%20s %16d\n", "line_mode:", scene->line_mode);
  printf("%20s %16ld\n", "point_size:", scene->point_size);
  printf("%20s %16lx\n", "filter:", scene->filter);
  printf("%20s %16ld (%s)\n", "last_opcode:", scene->last_opcode,
         opcodeName(scene->last_opcode >> 8, scene->last_opcode & 0xff));
  printf("%20s %16s\n", "decimate:", scene->decimate ? "YES" : "NO");
  printf("%20s %16s\n", "quick:", scene->quick ? "YES" : "NO");
  printf("%20s %16s\n", "show_status:", scene->show_status ? "YES" : "NO");
  printf("%20s %16s\n", "show_threads:", scene->show_threads ? "YES" : "NO");
  printf("\n");
  fflush(stdout);
}

void
printSceneData(const scene_data_t *scene_data)
{
  printf("\n\n             SCENE DATA\n");
  printf("-------------------------------------\n");
  printf("%20s %16s\n", "title:", scene_data->title);
  printf("%20s %16ld\n", "npes:", scene_data->npes);
  printf("%20s %12.6lf sec\n", "min_time:", scene_data->limits->min_time / TIME_RESOLUTION);
  printf("%20s %12.6lf sec\n", "max_time:", scene_data->limits->max_time / TIME_RESOLUTION);
  printf("%20s %16ld\n", "max_pe:", scene_data->limits->max_pe);
  printf("%20s %16ld\n", "max_tid:", scene_data->limits->max_tid);
  printf("%20s %16ld\n", "min_opcode:", scene_data->limits->min_opcode);
  printf("%20s %16ld\n", "max_opcode:", scene_data->limits->max_opcode);
  printf("%20s %16ld\n", "min_p2p:", scene_data->limits->min_p2p);
  printf("%20s %16ld\n", "max_p2p:", scene_data->limits->max_p2p);
  printf("%20s\n", "opcode class ranges:");
  printf("%14s  %16s %16s\n", "class", "min", "max");
  printf("    ---------------------------------------------\n");

  for (int i = 0; i < NUM_OPCODE_CLASSES; i++) {
    // Check for valid (min,max) pair before printing
    if (scene_data->limits->min_data[i] <= scene_data->limits->max_data[i]) {
      printf("%14s: %16ld,%16ld\n", opcodeClassName((i >> 4), i), scene_data->limits->min_data[i],
             scene_data->limits->max_data[i]);
    }
  }
  printf("\n%20s\n", "opcode ranges:");
  printf("%32s  %16s %16s\n", "name", "min", "max");
  printf("    ---------------------------------------------------------------\n");
  for (int i = 0; i < PROFILE_NUM_OPCODES; i++) {
    if (scene_data->limits->min_opcode_data[i] <= scene_data->limits->max_opcode_data[i])
      // Valid (min,max)
      printf("%32s: %16ld,%16ld\n", opcodeName(i >> 8, i & 0xff),
             scene_data->limits->min_opcode_data[i], scene_data->limits->max_opcode_data[i]);
  }
  printModuleData();
}

void
printSummary(const scene_t *scene, scene_data_t *scene_data, const profile_t **data)
{
  summary_t *summary = &scene_data->summary;
  if (hasSummarySceneChanged(scene, scene_data->summary.summary_scene)) {
    // Recompute Summary
    loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(RecomputeSummary, scene, scene_data, data));
    loom_wait();

    // Don't want to update summary->op.data if we haven't recomputed since the order will not make
    // sense after sorting by sort_time.
    for (int i = 0; i < PROFILE_NUM_OPCODES; ++i) {
      if (scene_data->limits->thread_counts[i]) {
        summary->op.data[i].sort_time =
            (double)summary->op.data[i].time / scene_data->limits->thread_counts[i];
      }
      else {
        summary->op.data[i].sort_time = 0;
      }
      summary->op.data[i].module = i >> 8;
      summary->op.data[i].opcode = i & 0xff;
    }

    // Don't want to sort again if we haven't recomputed summary->op.data
    ms_sort_op_data_t(summary->op.data, PROFILE_NUM_OPCODES, 0);
  }

  int64_t total_time    = 0;
  int64_t total_samples = 0;
  int64_t nthreads      = scene_data->limits->max_tid + 1;

  int opwidth     = nthreads > 1 ? 21 : 17;
  int modwidth    = 10;
  int datawidth   = strlen("total data");
  int samplewidth = strlen("nsamples");
  for (int64_t i = 0; i < PROFILE_NUM_OPCODES; ++i) {
    if (0 == summary->op.data[i].cnt) { continue; }
    // Get names and compute lengths of fields
    const char *modname = moduleName(summary->op.data[i].module);
    const char *name    = opcodeName(summary->op.data[i].module, summary->op.data[i].opcode);
    if (NULL == name) { continue; }
    int len = strlen(name);
    opwidth = MAX(opwidth, len + 1);
    if (NULL != modname) {
      len      = strlen(modname);
      modwidth = MAX(modwidth, len + 1);
    }
    datawidth   = MAX(datawidth, ceil(log10(summary->op.data[i].data + 1)) +
                                     (((int64_t)summary->op.data[i].data < 0) ? 1 : 0));
    samplewidth = MAX(samplewidth, ceil(log10(summary->op.data[i].cnt + 1)) +
                                       (((int64_t)summary->op.data[i].cnt < 0) ? 1 : 0));
  }
  modwidth = MAX(10, MIN(50, modwidth));
  opwidth  = MAX(15, MIN(50, opwidth));  // Don't go too crazy to line up opcodes

  double total_pe_time     = MAX(0, summary->window_time * summary->npes / TIME_RESOLUTION);
  double total_thread_time = total_pe_time * nthreads;

  int total_line_len = snprintf(NULL, 0, "%*s %*s : %13s  %*s    sec/sample %*s %10s  %s\n",
                                modwidth, "module", opwidth, "opcode name", "time (sec)",
                                samplewidth, "samples", datawidth, "total data", "data/sec",
                                nthreads > 1 ? "% PE time  % thread time  threads" : "% PE time") -
                       1;

  // Find the number of nodes
  printf("\n\nSummary of visible samples across %ld PEs (%ld hosts, and %ld thread(s) per PE)\n",
         summary->npes, summary->num_hosts, nthreads);
  for (int j = 0; j < total_line_len; ++j) {
    printf("-");
  }
  printf("\n");

  // Header
  printf("%*s %*s : %13s  %*s    sec/sample %*s %10s  %s\n", modwidth, "module", opwidth,
         "opcode name", "time (sec)", samplewidth, "samples", datawidth, "total data", "data/sec",
         nthreads > 1 ? "% PE time  % thread time  threads" : "% PE time");
  for (int j = 0; j < total_line_len; ++j) {
    printf("-");
  }
  printf("\n");

  for (int64_t i = PROFILE_NUM_OPCODES - 1; i >= 0; --i) {
    if (summary->op.data[i].cnt > 0) {
      total_time += summary->op.data[i].time;
      total_samples += summary->op.data[i].cnt;

      double   time           = summary->op.data[i].time / TIME_RESOLUTION;
      int64_t  cnt            = summary->op.data[i].cnt;
      uint64_t data           = summary->op.data[i].data;
      module_t module         = summary->op.data[i].module;
      opcode_t opcode         = summary->op.data[i].opcode;
      int64_t opcode_nthreads = scene_data->limits->thread_counts[((uint16_t)module << 8) | opcode];
      int64_t single_thread   = opcode_nthreads > 1 ? 0 : 1;
      double  thread_time     = total_pe_time * opcode_nthreads;
      char    data_per_sec[32] = { 0 };

      if (summary->op.data[i].data == 0)
        snprintf(data_per_sec, 32, "%8s", "--");
      else
        snprintf(data_per_sec, 32, "%8.4g", (double)data / time);

      char        modname[64] = { 0 };  // 64 characters should be enough for a name
      char        opname[64]  = { 0 };  // 64 characters should be enough for a name
      const char *module_name = moduleName(module);
      if (module_name) { snprintf(modname, 63, "%s", module_name); }
      else {
        snprintf(modname, 63, "%d", module);
      }
      snprintf(opname, 63, "%s", opcodeName(module, opcode));
      printf("%*s %*s : %13.4lf  %*ld %13.7lf %*ld %10s  ", modwidth, modname, opwidth, opname,
             time, samplewidth, cnt, time / cnt, datawidth, data, data_per_sec);

      if (nthreads > 1) {
        printf("%9.4lf%1s %13.4lf%1s %7ld\n", time / total_pe_time * 100, !single_thread ? "" : "*",
               time / thread_time * 100, single_thread ? "" : "*", opcode_nthreads);
      }
      else {
        printf("%9.4lf\n", time / total_pe_time * 100);
      }
    }
  }
  for (int j = 0; j < total_line_len; ++j) {
    printf("=");
  }
  printf("\n");

  printf(" %*s : %13.4lf (%*ld %13.7lf)\n", modwidth + opwidth, "TOTALS",
         total_time / TIME_RESOLUTION, samplewidth, total_samples,
         (0 == total_samples) ? 0 : ((double)total_time / (double)total_samples) / TIME_RESOLUTION);
  if (nthreads > 1)
    printf(" %*s : %13.4lf\n", modwidth + opwidth, "THREAD TIME IN WINDOW", total_thread_time);
  printf(" %*s : %13.4lf\n", modwidth + opwidth, "PE TIME IN WINDOW", total_pe_time);

  for (int j = 0; j < total_line_len; ++j) {
    printf("-");
  }
  printf("\n");
}

void
printHeap(sample_heap_t *H)
{
  for (size_t i = 0; i < sample_heap_size(H); ++i) {
    printf("%ld :: start, stop : %ld, %ld : %ld\n", i, H[i].start, H[i].stop,
           H[i].stop - H[i].start);
  }
}
