/**
 * @file vis.c
 * @brief Visualizer core.
 */

#include <bitops.h>
#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <vprof.h>

#include "vis.h"
#include "vis_private.h"

#define MS_SORTTYPE file_t
#define MS_SORTKEY  id
#include <multisort.h>

// SDL global buffer of pixels
SDL_Surface *screen;

unsigned int *pnt;
int32_t       SCREEN_WIDTH  = 1920;
int32_t       SCREEN_HEIGHT = 1080;

/**
 * Return true if opcode should be filtered out.
 *
 * @param filter       The current user-defined filter
 * @param last_opcode  Last opcode selected by the user
 * @param opcode       The opcode of the sample in question
 *
 * @return Return false if opcode is filtered out, true if it should be displayed.
 */
bool
opcodeFilter(int64_t filter, int64_t last_opcode, module_t module, opcode_t opcode)
{
  int64_t standard_filter = filter & STANDARD_FILTER_MASK;
  if ((filter & CUSTOM_FILTER) && (last_opcode != -1)) {
    return (module == last_opcode >> 8) &&
           (opcode == (last_opcode & 0xff));  // last_opcode == -1 is uninitialized last_opcode
  }
  if ((filter & CUSTOM_MODULE_FILTER) && (last_opcode != -1)) {
    return (module == (last_opcode >> 8));
  }
  if (standard_filter == NO_FILTER) { return true; }

  if (MPP_MODULE_ID == module) {
    if (((standard_filter & P2P_OTHER_FILTER) > 0) &&
        (IS_CLASS(module, opcode, PROF_OP_CLASS_P2P)) && (opcode != PROF_OP_PUT) &&
        (opcode != PROF_OP_GET)) {
      return true;
    }
    if (((standard_filter & PUT_FILTER) > 0) && (opcode == PROF_OP_PUT)) { return true; }
    if (((standard_filter & GET_FILTER) > 0) && (opcode == PROF_OP_GET)) { return true; }
    if (((standard_filter & ATOMIC_FILTER) > 0) &&
        (IS_CLASS(module, opcode, PROF_OP_CLASS_ATOMIC))) {
      return true;
    }
    if (((standard_filter & SYNC_FILTER) > 0) && (IS_CLASS(module, opcode, PROF_OP_CLASS_SYNC))) {
      return true;
    }
    if (((standard_filter & USER_FILTER) > 0) && (IS_CLASS(module, opcode, PROF_OP_CLASS_USER_0) ||
                                                  IS_CLASS(module, opcode, PROF_OP_CLASS_USER_1))) {
      return true;
    }
    if (((standard_filter & REDUCTION_FILTER) > 0) &&
        (IS_CLASS(module, opcode, PROF_OP_CLASS_REDUCTION))) {
      return true;
    }
    if (((standard_filter & COLLECTIVE_FILTER) > 0) &&
        (IS_CLASS(module, opcode, PROF_OP_CLASS_COLLECTIVE))) {
      return true;
    }
    if (((standard_filter & JOB_FILTER) > 0) && (IS_CLASS(module, opcode, PROF_OP_CLASS_JOB))) {
      return true;
    }
    if (((standard_filter & CONTROL_FILTER) > 0) &&
        (IS_CLASS(module, opcode, PROF_OP_CLASS_CONTROL))) {
      return true;
    }
  }
  else {
    if (((standard_filter & USER_FILTER) > 0)) { return true; }
  }
  return false;
}

// Parameter setting functions

static void
setOverviewTimes(scene_t *scene, scene_data_t *scene_data)
{
  double xslack = OVERVIEW_X_SLACK * (scene_data->limits->max_time - scene_data->limits->min_time);
  double yslack = OVERVIEW_Y_SLACK * scene_data->npes;
  scene->over_x_min = scene_data->limits->min_time - xslack;
  scene->over_x_max = scene_data->limits->max_time + xslack;
  scene->over_y_min = -yslack;
  scene->over_y_max = scene_data->npes + yslack;
}

static void
setOverviewScene(scene_t *overview, scene_t *scene, scene_data_t *scene_data, limits_t *limits)
{
  initScene(overview, scene_data, scene_data->npes, limits, NULL);
  setOverviewTimes(scene, scene_data);
  resetScene(overview, scene_data, TIME_VIEW, true);

  overview->x_min = scene->over_x_min;
  overview->x_max = scene->over_x_max;
  overview->y_min = scene->over_y_min;
  overview->y_max = scene->over_y_max;

  // Reflect detail view (but always decimate?)
  overview->decimate    = true;
  overview->filter      = scene->filter;
  overview->last_opcode = scene->last_opcode;
  overview->mode        = scene->mode;
  overview->color_mode  = scene->color_mode;
  overview->power       = scene->power;
  overview->color_map   = scene->color_map;
}

static void
snapToSample(scene_t *scene, profile_t sample, bool left, bool right)
{
  if ((0 == sample.start) && (0 == sample.stop)) return;
  if (left) scene->marker_left = sample.start;
  if (right) scene->marker_right = sample.stop;
}

// Status message

static void
setStatusText(char *text, size_t max_text_len, char *comm_text, size_t max_comm_text_len,
              const scene_t *scene, const scene_data_t *scene_data, int32_t view, bool terminal)
{
  // Set text for analysis function
  setAnalysisText(text, max_text_len, scene, scene_data);

  // Protect the bounds for accessing pe_map[]
  int64_t min_pe = MIN(scene_data->npes, MAX(0, floor(scene->comm_y_min)));
  int64_t max_pe = MIN(scene_data->npes, MAX(0, ceil(scene->comm_y_max)));

  if (((int64_t)ceil(scene->comm_y_max) - 1 < 0) ||
      ((int64_t)floor(scene->comm_y_min) > scene_data->npes - 1)) {
    snprintf(comm_text, max_comm_text_len, "No PEs in view");
    return;
  }

  if (scene->mode & COMM_MODE) {
    if (scene_data->comm_data != NULL)
      snprintf(comm_text, max_comm_text_len, "FROM PEs [%ld : %ld], TO PEs [%ld : %ld]",
               scene_data->pe_map[min_pe], scene_data->pe_map[max_pe - 1],
               (int64_t)MAX(0, floor(scene->comm_x_min)),
               (int64_t)MIN(scene_data->limits->max_pe, ceil(scene->comm_x_max) - 1));
    else
      snprintf(comm_text, max_comm_text_len,
               "Communication map is not available (may be too large)");
  }
  else
    snprintf(comm_text, max_comm_text_len, "%s", "");

  // Only print to terminal when told to; other things are printing to
  // terminal and we don't want to clobber them.
  if (terminal) {
    if (view == COMM_VIEW)
      printLine("%s", comm_text);
    else
      printLine("%s", text);
  }
}

/**
 * @brief Reset time base (multi-threaded)
 *
 * @param scene       Scene to update
 * @param scene_data  Scene data for scene
 * @param [in, out] data        Data points to resync
 * @param sync_point  Point at which to sync traces
 */
static void Resync(scene_t *scene, scene_data_t *scene_data, profile_t **data, int64_t sync_point);
LOOMIFY_PARALLEL(static, Resync, scene_t *, scene, scene_data_t *, scene_data, profile_t **, data,
                 int64_t, sync_point)
static void
Resync(scene_t *scene, scene_data_t *scene_data, profile_t **data, int64_t sync_point)
{
  // For each PE find first barrier that stops to the left of the left marker
  int64_t  s, pe;
  bounds_t pe_bounds = getLoomBounds(0, scene_data->npes);
  int64_t  sync_ind  = 0;
  double   min_time  = 0.0;
  double   max_time  = 0.0;

  opcode_t sync_code =
      (((sync_point == SYNC_LEFT_MARKER) || (sync_point == SYNC_RIGHT_MARKER)) ? PROF_OP_BARRIER :
                                                                                 PROF_OP_USER_SYNC);

  for (pe = pe_bounds.start; pe < pe_bounds.stop; ++pe) {
    if ((sync_point == SYNC_LEFT_MARKER) || (sync_point == SYNC_RIGHT_MARKER) ||
        (sync_point == SYNC_USER_LEFT) || (sync_point == SYNC_USER_RIGHT)) {
      int64_t a          = 0;
      double  stopA      = (double)data[pe][a].stop;
      int64_t stepA_size = (scene_data->pe_nsamples[pe] - 1) / 2;
      double  mark       = 0.0;
      if ((sync_point == SYNC_LEFT_MARKER) || (sync_point == SYNC_USER_LEFT))
        mark = scene->marker_left;
      else if ((sync_point == SYNC_RIGHT_MARKER) || (sync_point == SYNC_USER_RIGHT))
        mark = scene->marker_right;

      // Find marker sample index (binary search)
      while (1) {
        if (stopA < mark) {
          a += stepA_size;
          a = MAX(0, MIN(a, scene_data->pe_nsamples[pe] - 1));
        }
        else if (stopA > mark) {
          a -= stepA_size;
          a = MIN(scene_data->pe_nsamples[pe] - 1, MAX(0, a));
        }
        else
          break;

        double dstep = ceil((double)stepA_size / 2.0);
        stopA        = (double)data[pe][a].stop;
        if ((a == 0) || (a == scene_data->pe_nsamples[pe] - 1)) break;
        if ((stopA >= mark) && ((double)data[pe][a - 1].stop < mark)) break;
        if (dstep < 1) {
          printf("PE %ld, dstep %lf\n", pe, dstep);
          fflush(stdout);
          break;
        }
        stepA_size = (int64_t)ceil(dstep);
      }

      for (s = MIN(a, scene_data->pe_nsamples[pe] - 1); s >= 0; --s) {
        opcode_t opcode = (opcode_t)getOpcode(data[pe][s]);
        if ((sync_code == opcode) && (data[pe][s].stop < mark)) {
          sync_ind = s;
          break;
        }
      }
    }
    else if (sync_point == SYNC_LAST_STARTUP) {
      // Find sync
      int64_t nstartups = 0;
      for (s = 0; s < scene_data->pe_nsamples[pe]; ++s) {
        opcode_t module = getModule(data[pe][s]);
        opcode_t opcode = getOpcode(data[pe][s]);
        if (isInitOpcode(module, opcode)) {
          nstartups++;
          if (nstartups == VPROF_CONTROL_COUNT) { sync_ind = s; }
        }
      }
      if (nstartups != VPROF_CONTROL_COUNT) {
        printf("\nWARNING (thread %d): Init opcode count (%ld) is not the expected number (%d)\n",
               loom_thread_id(), nstartups, VPROF_CONTROL_COUNT);
        fflush(stdout);
      }
    }
    else {
      break;  // Invalid sync point
    }

    // Recompute times...
    int64_t sync_val = data[pe][sync_ind].stop;

    for (s = 0; s < scene_data->pe_nsamples[pe]; ++s) {
      data[pe][s].start -= sync_val;
      data[pe][s].stop -= sync_val;
      if (data[pe][s].start < min_time) min_time = (double)data[pe][s].start;
      if (data[pe][s].stop > max_time) max_time = (double)data[pe][s].stop;
    }

    // Recompute heap times as well
    for (s = 0; s < (int64_t)sample_heap_size(scene_data->sample_heaps[pe]); ++s) {
      scene_data->sample_heaps[pe][s].start -= sync_val;
      scene_data->sample_heaps[pe][s].stop -= sync_val;
    }
  }

  double global_min = Loom_Reduce_Floating(min_time, LOOM_OP_MIN);
  double global_max = Loom_Reduce_Floating(max_time, LOOM_OP_MAX);

  if (loom_thread_id() == 0) {
    scene_data->limits->min_time = global_min;
    scene_data->limits->max_time = global_max;
    scene->marker_left           = 0.0;
    scene->marker_right          = global_max;
    scene->x_min                 = 0.0;
    scene->x_max                 = MAX(scene->x_min + MIN_TIME_STEP, global_max);
    scene->last_start            = 0;
    setOverviewTimes(scene, scene_data);
  }
}

/**
 * Strip a trailing slash from a string
 *
 * @param path  String from which to strip the tailing slash.
 */
static void
stripSlash(char *path)
{
  int64_t last = (int64_t)strlen(path) - 1;
  if ((last >= 0) && (path[last] == '/')) { path[last] = '\0'; }
}

/**
 * Make the window title from the data directory name(s).
 *
 * @param [out] title       Pointer to the window title.
 * @param [in]  data_dirs   Pointer to a list of data directories.
 * @param [in]  n_data_dirs Number of data directories.
 */
static void
makeTitle(char **title, char **data_dirs, int64_t n_data_dirs)
{
  if (n_data_dirs > 1) {
    char  *path0    = strdup(data_dirs[0]);
    char  *dir0     = dirname(path0);
    size_t dir0_len = strlen(dir0);

    for (int64_t dir_id = 1; dir_id < n_data_dirs; ++dir_id) {
      stripSlash(data_dirs[dir_id]);
      char  *path1 = strdup(data_dirs[dir_id]);
      char  *path2 = strdup(data_dirs[dir_id]);
      char  *dir   = dirname(path1);
      size_t n     = MIN(dir0_len, strlen(dir));

      char *new_component = path2;
      if (dir0_len == strlen(dir)) {
        int ret = strncmp(dir, dir0, n);
        if (0 == ret) { new_component = basename(path2); }
      }

      // Allocate
      int old_len = strlen(*title);
      int new_len = old_len + strlen(new_component) + 2;  // +2 for ',' and trailing '\0'
      *title      = realloc(*title, new_len);
      memset(*title + old_len, 0, new_len - old_len);

      if (NULL == *title) {
        fprintf(stderr, "ERROR: Failed to allocate title\n");
        exit(1);
      }
      char *tmp = strdup(*title);
      snprintf(*title, new_len, "%s,%s", tmp, new_component);

      free(tmp);
      free(path1);
      free(path2);
    }
    free(path0);
  }
}

/**
 * Run the visualizer.
 *
 * @param data                Pointer to arrays of profile data (one array per PE)
 * @param limits              Struct with mins and maxes gathered from scanning the data
 * @param npes                Number of PE profiles loaded into memory
 * @param pe_nsamples         An array of valid samples counts in each array of data
 * @param pe_map              An array of the absolute PE index for each PE
 * @param node_map            An array of node_t structs (one for each PE)
 * @param title               Session name (i.e., directory path for data files)
 * @param parameter_file_in   Filename of scene parameters to load
 * @param parameter_file_out  Filename for saving scene parameters
 * @param height              Height of window in pixels
 * @param width               Width of window in pixels
 */
static void
run(profile_t **data, limits_t *limits, int64_t npes, int64_t *pe_nsamples, int64_t *pe_map,
    node_t *node_map, char *title, char *parameter_file_in, char *parameter_file_out,
    int32_t height, int32_t width)
{
  const profile_t **const_data = (const profile_t **)data;
  if (0 != height) SCREEN_HEIGHT = height;
  if (0 != width) SCREEN_WIDTH = width;
  bool destroy_loom = false;
  if (!loom_exists()) {
    destroy_loom = true;
    int nt       = MIN(MAX_LOOM_THREADS, loom_default_threads());
    loom_create(nt, LOOM_BIND);
  }

  printf("Running version: %s\n", VIS_VERSION);
  printf("Running with %d threads\n", loom_warp_size());

  scene_t      scene;
  control_t    control;
  scene_data_t scene_data = { .pe_data = { NULL } };

  memset(&scene, 0, sizeof(scene_t));
  memset(&control, 0, sizeof(control_t));
  memset(&scene_data, 0, sizeof(scene_data_t));

  if (NULL == title) title = "PROFILE";
  initScreen(title);

#define MAX_STATUS_LEN 512

  char status[MAX_STATUS_LEN + 1]      = { 0 };
  char comm_status[MAX_STATUS_LEN + 1] = { 0 };

  // The surface should be freed by SDL_Quit()?
  SDL_Surface *text   = NULL;
  SDL_Surface *text2x = NULL;
  getFontSurface(&text, 1);
  getFontSurface(&text2x, 2);

  bool    free_pe_map = false;
  int64_t i;
  if (pe_map == NULL) {
    free_pe_map = true;
    pe_map      = (int64_t *)malloc(sizeof(int64_t) * npes);
    if (NULL == pe_map) {
      printf("ERROR: Failed to allocate pe_map\n");
      exit(1);
    }
    for (i = 0; i < npes; ++i)
      pe_map[i] = i;
  }

  initSceneData(&scene_data, npes, limits, node_map, pe_map, pe_nsamples, title, parameter_file_in,
                parameter_file_out);
  initControl(&control);
  initScene(&scene, &scene_data, npes, limits, scene_data.parameter_file_in);

  setTitle(&scene, title);

  scene_data.sample_heaps = (sample_heap_t **)malloc(sizeof(sample_heap_t *) * npes);
  if (NULL == scene_data.sample_heaps) {
    fprintf(stderr, "WARNING: Failed to allocate heap pointer\n");
  }
  else {
    printf("Initializing heaps...");
    fflush(stdout);
    loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(InitHeaps, scene_data.sample_heaps,
                                                      const_data, pe_nsamples, npes));
    loom_wait();
    printf("done\n");
    fflush(stdout);
  }

  bool overwrite_sample_summary = false;

  while (!control.done) {
    // Get zipped font from vis_font.c and unzip it
    int          scale       = PIXEL_SCALE;
    int          text_height = getFontHeight(scale);
    SDL_Surface *text_surf   = (scale >= 2) ? text2x : text;

    bool reset_overwrite = false;
    if ((control.snap_left) || (control.snap_right)) {
      sample_data_t sample_data = getSampleUnderMouse(&control, &scene, &scene_data, const_data);
      snapToSample(&scene, sample_data.sample, control.snap_left, control.snap_right);
      control.draw_markers = true;
    }

    if (control.resync) {
      // Updates profiling data
      loom_enqueue_parallel(loom_warp_size(),
                            LOOM_TASK(Resync, &scene, &scene_data, data, control.sync_point));
      loom_wait();
      control.resync = false;
    }
    if (control.redraw || (control.draw_markers && overwrite_sample_summary)) {
      // Do analysis of the data (reduce to a double)
      loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(Analyze, &scene, &scene_data, const_data));
      loom_wait();
      loom_enqueue_parallel(loom_warp_size(),
                            LOOM_TASK(DrawScene, &scene, &scene_data, const_data));
      loom_wait();
      reset_overwrite = true;
    }
    if (control.draw_overview) {
      scene_t overview;
      setOverviewScene(&overview, &scene, &scene_data, limits);
      loom_enqueue_parallel(loom_warp_size(),
                            LOOM_TASK(DrawOverview, &overview, &scene, &scene_data, const_data));
      loom_wait();
    }
    if (control.print_summary) {
      printSummary(&scene, &scene_data, const_data);
      control.print_summary = false;
    }
    if (control.print_entries) {
      printEntries(&control, &scene_data, const_data, scene.filter, scene.last_opcode);
      control.print_entries = false;
    }
    if (control.draw_markers || control.redraw) {
      drawMarkers(&scene, !control.redraw && !overwrite_sample_summary);
      drawBoundary(&scene, !control.draw_overview);
    }

    if ((control.redraw) || (control.draw_overview)) {
      setStatusText(status, MAX_STATUS_LEN, comm_status, MAX_STATUS_LEN, &scene, &scene_data,
                    control.selected_view, control.terminal_status);
    }

    // Draw text in scene and display text in terminal
    if ((scene.show_status) &&
        ((control.draw_markers) || (control.redraw) || (control.draw_overview))) {
      drawText(text_surf, status, 0,
               MAX(0, (getViewVerticalOffset(&scene, TIME_VIEW) + scene.time_screen_height -
                       text_height)),
               getViewVerticalOffset(&scene, TIME_VIEW) + getViewHeight(&scene, TIME_VIEW), scale);
      if (scene.mode & COMM_MODE) {
        drawText(text_surf, comm_status, 0,
                 MAX(0, (getViewVerticalOffset(&scene, COMM_VIEW) + scene.comm_screen_height -
                         text_height)),
                 getViewVerticalOffset(&scene, COMM_VIEW) + getViewHeight(&scene, COMM_VIEW),
                 scale);
      }
    }

    if (reset_overwrite) overwrite_sample_summary = false;

    if (control.draw_sample_summary) {
      int32_t view = getView(&scene, control.mouse_down.x, control.mouse_down.y);

      if (COMM_VIEW == view) { drawCommDetail(text_surf, &scene, &scene_data, &control, scale); }
      else {
        sample_data_t sample_data = getSampleUnderMouse(&control, &scene, &scene_data, const_data);
        drawSampleDetail(text_surf, &scene, &scene_data, sample_data.sample, control.mouse_down.x,
                         control.mouse_down.y, control.mouse_y_min, sample_data.pe, scale);
      }
      overwrite_sample_summary = true;
    }

    // Update all or part of the screen
    if ((control.draw_markers) || (control.redraw))
      SDL_Flip(screen);
    else if (control.draw_overview)
      refreshView(&scene, OVER_VIEW);

    control.snap_left           = false;
    control.snap_right          = false;
    control.draw_markers        = false;
    control.draw_overview       = false;
    control.redraw              = false;  // NOTE: set this to false after drawMarkers
    control.draw_sample_summary = false;
    control.terminal_status     = false;
    getEvent(&scene, &control, &scene_data, const_data);
  }

  // Clean up
  destroySceneData(&scene_data);
  SDL_FreeSurface(text);
  SDL_FreeSurface(text2x);
  SDL_FreeSurface(screen);
  SDL_Quit();

  if (free_pe_map) free(pe_map);
  if (destroy_loom) loom_destroy(LOOM_CLEANUP);
}

static void
runSummary(const profile_t **data, limits_t *limits, int64_t npes, int64_t *pe_nsamples,
           node_t *node_map)
{
  scene_t      *scene      = calloc(1, sizeof(*scene));
  scene_data_t *scene_data = calloc(1, sizeof(*scene_data));
  if ((NULL == scene) || (NULL == scene_data)) {
    fprintf(stderr, "ERROR: Failed to allocate memory for scene and scene_data\n");
  }

  int64_t  i;
  int64_t *pe_map = (int64_t *)malloc(sizeof(*pe_map) * npes);
  if (NULL == pe_map) {
    printf("ERROR: Failed to allocate pe_map\n");
    exit(1);
  }
  for (i = 0; i < npes; ++i) {
    pe_map[i] = i;
  }

  initSceneData(scene_data, npes, limits, node_map, pe_map, pe_nsamples, NULL, NULL, NULL);
  initScene(scene, scene_data, npes, limits, NULL);
  printSummary(scene, scene_data, data);

  destroySceneData(scene_data);
  free(pe_map);
  free(scene_data);
  free(scene);
}

void
vis(const option_t *option)
{
  int64_t nfiles        = option->nfiles;
  int64_t sample_limit  = option->sample_limit;
  int64_t sample_offset = option->sample_offset;
  int64_t pe_stride     = option->pe_stride;
  int64_t nthreads      = option->nthreads;
  int64_t n_data_dirs   = option->n_data_dirs;
  int32_t height        = option->height;
  int32_t width         = option->width;
  bool    interpolate   = option->interpolate;
  char  **data_dirs     = option->data_dirs;
  char   *in_param      = option->in_param;
  char   *out_param     = option->out_param;

  swap_bytes = option->swap_bytes;

  // Data
  node_t     *node_map    = NULL;
  int64_t    *pe_map      = NULL;
  int64_t    *pe_nsamples = NULL;
  profile_t **data        = NULL;

  if (n_data_dirs > 1) { interpolate = false; }

  if (in_param) {
    FILE *fp = fopen(in_param, "r");
    if (fp == NULL) {
      fprintf(stderr, "ERROR: Failed to open parameters from file %s (%s)\n", in_param,
              strerror(errno));
      in_param = NULL;
    }
    else {
      fclose(fp);
    }
  }

  // USE AT MOST 24 threads
  int nt = loom_default_threads();
  nt     = MIN(24, nt);
  if (0 != nthreads) nt = nthreads;
  loom_create(nt, LOOM_BIND);

  // File tracking
  int64_t file_cnt    = 0;
  int64_t npes        = 0;
  int64_t n_allocated = 0;
  file_t *filelist    = NULL;

  // Sample limits
  limits_t *limits = calloc(1, sizeof(*limits));
  if (NULL == limits) {
    fprintf(stderr, "ERROR: Failed to allocate limits data structure\n");
    exit(1);
  }
  limits->min_opcode = NUM_OPCODE_CLASSES;
  limits->min_p2p    = -1;

  for (int64_t i = 0; i < NUM_OPCODE_CLASSES; i++) {
    limits->min_data[i] = (UINT64_C(1) << 63) - 1;
    limits->max_data[i] = 0;
  }
  for (int64_t i = 0; i < PROFILE_NUM_OPCODES; i++) {
    limits->min_opcode_data[i] = (UINT64_C(1) << 63) - 1;
    limits->max_opcode_data[i] = 0;
    limits->opcode_present[i]  = 0;
  }

  int64_t file_id_offset = 0;
  int64_t total_samples  = 0;

  for (int64_t dir_id = 0; dir_id < n_data_dirs; ++dir_id) {
    file_id_offset        = file_cnt;  // Offset file id by number of files already processed
    int64_t this_file_cnt = 0;
    int64_t this_npes     = 0;

    char *data_dir                      = data_dirs[dir_id];
    char  opcode_path[MAX_FILENAME_LEN] = { 0 };
    char  module_path[MAX_FILENAME_LEN] = { 0 };
    char  info_path[MAX_FILENAME_LEN]   = { 0 };
    int   nwritten =
        snprintf(opcode_path, MAX_FILENAME_LEN, "%s/" VPROF_OPCODE_MAP_FILENAME, data_dir);

    if (nwritten > MAX_FILENAME_LEN) {
      fprintf(stderr, "ERROR: Filename name (%s) is too long (truncated)\n", opcode_path);
      exit(-1);
    }

    nwritten = snprintf(module_path, MAX_FILENAME_LEN, "%s/" VPROF_MODULE_MAP_FILENAME, data_dir);

    if (nwritten > MAX_FILENAME_LEN) {
      fprintf(stderr, "ERROR: Filename name (%s) is too long (truncated)\n", module_path);
      exit(-1);
    }

    nwritten = snprintf(info_path, MAX_FILENAME_LEN, "%s/" VPROF_INFO_FILENAME, data_dir);

    if (nwritten > MAX_FILENAME_LEN) {
      fprintf(stderr, "ERROR: Filename name (%s) is too long (truncated)\n", info_path);
      exit(-1);
    }

    initModule(info_path, opcode_path, module_path);

    // Scan directory for files that have format [0-9].*
    DIR *dir = opendir(data_dir);
    if (dir == NULL) {
      fprintf(stderr, "ERROR: Failed to open directory \"%s\"\n", data_dir);
      exit(1);
    }

    struct dirent *ent;

    while (NULL != (ent = readdir(dir))) {
      file_t      file = { .name = { 0 } };
      struct stat stat_info;

      int nwritten = snprintf(file.name, MAX_FILENAME_LEN, "%s/%s", data_dir, ent->d_name);
      if (nwritten > MAX_FILENAME_LEN) {
        fprintf(stderr, "ERROR: Filename path (%s/%s) is too long (truncated)\n", data_dir,
                ent->d_name);
        exit(-1);
      }

      // Stat file.name and check if it is a directory
      if (stat(file.name, &stat_info) < 0) {
        fprintf(stderr, "%s: ", file.name);
        perror("stat");
        exit(-1);
      }

      if (S_ISDIR(stat_info.st_mode)) { continue; }
      else {
        int64_t id = parsePE(ent->d_name);
        if (id < 0) { continue; }

        if (file_cnt >= n_allocated) {
          n_allocated = file_cnt + ALLOCATE_CHUNK;
          filelist    = (file_t *)realloc(filelist, sizeof(file_t) * n_allocated);
          if (NULL == filelist) {
            fprintf(stderr, "\nERROR: Failed to allocate file list in %s\n", __func__);
            exit(1);
          }
        }
        // Populate filelist item
        file.id            = id + file_id_offset;
        filelist[file_cnt] = file;
        file_cnt++;
        this_file_cnt++;
      }
    }

    if (0 > closedir(dir)) {
      fprintf(stderr, "ERROR: Failed to close directory in %s (%s)\n", __func__, strerror(errno));
    }

    // Sort the file list by file id
    ms_sort_file_t(filelist + file_id_offset, this_file_cnt, 0, 0);

    if (0 >= this_file_cnt) {
      fprintf(stderr, "WARNING: Failed to find any data files in \"%s\"\n", data_dir);
    }
    else {
      // SUCCESS: The directory looks good, scan and read the data
      // Scan directory for max length
      printf("Scanning files in directory %s\n", data_dir);

      // Take all files or first nfiles files
      int64_t n = (nfiles < 0) ? this_file_cnt : nfiles * pe_stride;
      n         = MIN(n, this_file_cnt);
      this_npes = ((n - 1) / pe_stride) + 1;
      npes += this_npes;

      if (0 == this_npes) {
        fprintf(stderr, "WARNING: Failed to load any files from \"%s\"\n", data_dir);
      }

      // Allocate pointers to PE data
      data = (profile_t **)realloc(data, sizeof(profile_t *) * npes);

      if (data == NULL) {
        fprintf(stderr, "ERROR: Failed to allocate pointers in %s\n", __func__);
        exit(1);
      }

      // Allocate enough space for npes
      pe_map      = (int64_t *)realloc(pe_map, npes * sizeof(int64_t));
      pe_nsamples = (int64_t *)realloc(pe_nsamples, npes * sizeof(int64_t));
      node_map    = (node_t *)realloc(node_map, npes * sizeof(node_t));

      if ((pe_nsamples == NULL) || (pe_map == NULL) || (node_map == NULL)) {
        fprintf(stderr, "ERROR: Failed to allocate pe_map or pe_nsamples\n");
        exit(1);
      }

      int64_t start_pe = npes - this_npes;

      for (int64_t i = start_pe; i < npes; ++i) {
        node_map[i].name = (char *)calloc(MAX_NODE_NAME_LEN, sizeof(char));
      }

      // Scan the data in parallel and allocate space for data
      loom_enqueue_parallel(
          loom_warp_size(),
          LOOM_TASK(ScanFilesAndLoadData, data + start_pe, filelist + file_id_offset,
                    node_map + start_pe, pe_map + start_pe, pe_nsamples + start_pe, limits,
                    this_npes, pe_stride, sample_limit, sample_offset, interpolate));
      loom_wait();

      for (int64_t i = start_pe; i < npes; ++i) {
        total_samples += pe_nsamples[i];
      }

      printf("Loaded %ld files from %s\n", this_npes, data_dir);

      // Set node IDs assuming that node contain consecutive PEs (as we have ordered them)
      char   *curr_name = node_map[start_pe].name;
      int64_t curr_id   = 0;
      int64_t pe_index  = 0;

      // Only compare node names within a data directory
      for (int64_t i = start_pe; i < npes; ++i) {
        if (0 == strncmp(curr_name, node_map[i].name, MAX_NODE_NAME_LEN)) {
          node_map[i].id = curr_id;
        }
        else {
          node_map[i].id = ++curr_id;
          curr_name      = node_map[i].name;
          pe_index       = 0;  // reset cnt of PEs on the node
        }
        // Count PEs on node (keep track of max on one node)
        node_map[i].pe_index     = pe_index++;
        limits->max_pes_per_node = MAX(pe_index, limits->max_pes_per_node);
      }
    }
  }

  printf("Loaded %ld total samples (%0.4lf GiB)\n", total_samples,
         total_samples * (double)sizeof(profile_t) / (double)(1 << 30));

  if (0 == total_samples) {
    fprintf(stderr, "ERROR: Loaded 0 total samples. Exiting...\n");
    exit(1);
  }
  if (0 == npes) {
    fprintf(stderr, "ERROR: Failed to load any files\n");
    exit(1);
  }
  if (0 == file_cnt) {
    fprintf(stderr, "ERROR: Failed to find any data files\n");
    exit(1);
  }

  // Clean up temporary data...

  // Destroy filelist
  free(filelist);

  stripSlash(data_dirs[0]);

  char *title = strdup(data_dirs[0]);
  makeTitle(&title, data_dirs, n_data_dirs);

  if (option->summary_only) {
    runSummary((const profile_t **)data, limits, npes, pe_nsamples, node_map);
  }
  else {
    // Display the data
    run(data, limits, npes, pe_nsamples, pe_map, node_map, title, in_param, out_param, height,
        width);
  }

  // Clean up the long-term data
  for (int64_t i = 0; i < npes; ++i) {
    free(data[i]);
    free(node_map[i].name);
  }

  free(limits);
  free(data_dirs);
  free(data);
  free(pe_map);
  free(pe_nsamples);
  free(node_map);
  free(title);
  loom_destroy(LOOM_CLEANUP);
}
