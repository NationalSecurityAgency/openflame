/**
 * @file vis_view.c
 * @brief Visualizer functions for computing view elements.
 */

#include "vis_private.h"

// View level functions

int32_t
getCommViewVerticalOffset(const scene_t *scene)
{
  return (scene->mode & COMM_MODE) ? 0 : 0;
}

int32_t
getTimeViewVerticalOffset(const scene_t *scene)
{
  return scene->comm_screen_height + ((scene->mode & COMM_MODE) ? DIV_HEIGHT : 0);
}

int32_t
getOverViewVerticalOffset(const scene_t *scene)
{
  return scene->comm_screen_height + scene->time_screen_height +
         ((scene->mode & COMM_MODE) ? DIV_HEIGHT * 2 : DIV_HEIGHT);
}

int32_t
getViewVerticalOffset(const scene_t *scene, int32_t view)
{
  if (view == TIME_VIEW)
    return getTimeViewVerticalOffset(scene);

  else if (view == COMM_VIEW)
    return getCommViewVerticalOffset(scene);

  else if (view == OVER_VIEW)
    return getOverViewVerticalOffset(scene);

  // Divider below comm view
  else if (view == DIV_VIEW_0)
    return scene->time_screen_height;

  else if (view == DIV_VIEW_1)
    return scene->comm_screen_height;

  // Below time view
  else if (view == DIV_VIEW_2)
    return getTimeViewVerticalOffset(scene) + scene->time_screen_height;

  else
    return INVALID_OFFSET;
}

int32_t
getViewHeight(const scene_t *scene, int32_t view)
{
  if (view == TIME_VIEW)
    return scene->time_screen_height;
  else if (view == COMM_VIEW)
    return scene->comm_screen_height;
  else if (view == OVER_VIEW)
    return scene->view_screen_height;

  return SCREEN_HEIGHT;
}

int32_t
getView(const scene_t *scene, int x, int y)
{
  // Time view, div, OVER_VIEW
  if (!(scene->mode & COMM_MODE)) {
    if (y < scene->time_screen_height)
      return TIME_VIEW;
    else if (y < (scene->time_screen_height + DIV_HEIGHT))
      return DIV_VIEW_0;
    else if (y < SCREEN_HEIGHT)
      return OVER_VIEW;
  }
  else {
    if (y < scene->comm_screen_height)
      return COMM_VIEW;
    else if (y < (scene->comm_screen_height + DIV_HEIGHT))
      return DIV_VIEW_1;
    else if (y < (scene->comm_screen_height + DIV_HEIGHT + scene->time_screen_height))
      return TIME_VIEW;
    else if (y < (scene->comm_screen_height + 2 * DIV_HEIGHT + scene->time_screen_height))
      return DIV_VIEW_2;
    else if (y < SCREEN_HEIGHT)
      return OVER_VIEW;
  }

  if (x < 0) return NO_VIEW;
  return NO_VIEW;
}

/**
 * Set color and vertical spacing of samples.
 *
 * @param scene       The current scene
 * @param scene_data  Scene data
 * @param sample      The sample
 * @param vspace      Pointer to populate with vertical spacing
 * @param color       Pointer to populate with color value
 *
 * @return Retuns 0 on success and -1 on failure.
 */
int64_t
getVerticalOffsetAndColor(const scene_t *scene, const scene_data_t *scene_data, profile_t sample,
                          double *vspace, uint32_t *color)
{
  int64_t  opcode        = getOpcode(sample);
  int64_t  module        = getModule(sample);
  int64_t  module_opcode = ((int64_t)module << 8) | getOpcode(sample);
  int64_t  opcode_offset = scene_data->limits->opcode_offset[module_opcode];
  double   num_threads   = scene->show_threads ? 1. + scene_data->limits->max_tid : 1.;
  uint16_t tid           = scene->show_threads ? getThreadID(sample) : 0;

  tid = tid & THREAD_ID_MASK;

  // OPCODE MODE
  if ((scene->mode & MODE_MASK) == OPCODE_MODE) {
    // Vertical spacing (fill vertical space with opcode class(es) shown by filter)
    double opcode_range =
        scene_data->limits->max_opcode_offset - scene_data->limits->min_opcode_offset;
    double num_opcodes = opcode_range + OPCODE_SLACK * opcode_range;
    double scale_op    = 1. / (num_threads * num_opcodes);

    *vspace = ((double)opcode_offset - scene_data->limits->min_opcode_offset +
               num_opcodes * (OPCODE_SLACK / 4.) + num_opcodes * tid) *
              scale_op;
    *color = opcodeColor(module, opcode, scene->color_mode);
  }

  // OTHER PE MODE
  else if ((scene->mode & MODE_MASK) == OTHER_PE_MODE) {
    int32_t other_pe = sample.other_pe;
    double  num_pes  = (((double)scene_data->limits->max_pe + 1) +
                      PE_SLACK * ((double)scene_data->limits->max_pe + 1));
    double  scale_pe = 1. / (num_threads * num_pes);

    if (other_pe < 0) other_pe = 0;
    *vspace = ((double)other_pe + num_pes * (PE_SLACK / 4.) + tid * num_pes) * scale_pe;

    // Skip everything (except SYNC) that has invalid other PE
    if ((sample.other_pe < 0) &&
        (!((MPP_MODULE_ID == module) && IS_CLASS(module, opcode, PROF_OP_CLASS_SYNC))))
      return -1;

    if ((scene->color_mode != COLOR_0) &&
        ((MPP_MODULE_ID == module) && IS_CLASS(module, opcode, PROF_OP_CLASS_P2P))) {
      // Gets and Puts (Color based on mode)
      double d = (double)sample.data + 1;
      *color =
          scaledColor(log(d), log((double)scene_data->limits->min_p2p + 1),
                      log((double)scene_data->limits->max_p2p + 1), scene->power, scene->color_map);
    }
    else {
      *color = opcodeColor(module, opcode, scene->color_mode);
    }
  }

  // DATA MODE
  else if ((scene->mode & MODE_MASK) == DATA_MODE) {
    double min_data = scene_data->limits->min_opcode_data[module_opcode];
    double max_data = scene_data->limits->max_opcode_data[module_opcode];

    double data_range    = MAX(1, max_data - min_data);
    double dynamic_range = data_range * (1 + PE_SLACK);
    double scale_pe      = 1. / (num_threads * dynamic_range);

    *vspace = (data_range - ((double)sample.data - (double)min_data) +
               dynamic_range * (PE_SLACK / 4.) + tid * dynamic_range) *
              scale_pe;
    *color = opcodeColor(module, opcode, scene->color_mode);
  }

  else
    return -1;
  return 0;
}

static void
setHeights(scene_t *scene)
{
  int32_t H = SCREEN_HEIGHT - scene->view_screen_height;
  if (scene->mode & COMM_MODE) {
    if (H < (2 * MIN_SCREEN_HEIGHT + 2 * DIV_HEIGHT)) {
      scene->view_screen_height = SCREEN_HEIGHT - (2 * MIN_SCREEN_HEIGHT + 2 * DIV_HEIGHT);
      setHeights(scene);
      return;
    }
    scene->time_screen_height = MAX(MIN_SCREEN_HEIGHT, (int32_t)((double)H * TIME_HEIGHT_FRAC));
    scene->comm_screen_height = H - scene->time_screen_height - 2 * DIV_HEIGHT;
  }
  else {
    if (H < (MIN_SCREEN_HEIGHT + DIV_HEIGHT)) {
      scene->view_screen_height = SCREEN_HEIGHT - (MIN_SCREEN_HEIGHT + DIV_HEIGHT);
      setHeights(scene);
      return;
    }
    scene->time_screen_height = MAX(MIN_SCREEN_HEIGHT, H - DIV_HEIGHT);
    scene->comm_screen_height = 0;
  }
}

void
resetHeights(scene_t *scene)
{
  scene->view_screen_height = MIN(VIEW_LIMIT, SCREEN_HEIGHT * VIEW_HEIGHT_FRAC);
  setHeights(scene);
}

void
resizeHeights(scene_t *scene)
{
  int32_t ndiv    = (scene->mode & COMM_MODE) ? 2 : 1;
  double  total   = (double)(scene->time_screen_height + scene->comm_screen_height +
                          scene->view_screen_height + ndiv * DIV_HEIGHT);
  double  ratio_t = scene->time_screen_height / total;
  double  ratio_c = scene->comm_screen_height / total;

  scene->time_screen_height = (int32_t)(SCREEN_HEIGHT * ratio_t);
  scene->comm_screen_height = (int32_t)(SCREEN_HEIGHT * ratio_c);
  scene->view_screen_height =
      SCREEN_HEIGHT - scene->time_screen_height - scene->comm_screen_height - ndiv * DIV_HEIGHT;
}

/**
 * Change the heights of the views in the screen.
 *
 * @param scene     The scene to be shown on the next redraw
 * @param div       The selected divider view
 * @param mouse_y   The current y coordinate of the mouse
 */
void
changeHeights(scene_t *scene, int32_t div, int mouse_y)
{
  if (div == DIV_VIEW_0) {
    scene->view_screen_height =
        MAX(MIN_SCREEN_HEIGHT,
            MIN(SCREEN_HEIGHT - (MIN_SCREEN_HEIGHT + DIV_HEIGHT), SCREEN_HEIGHT - mouse_y));
    scene->time_screen_height =
        MAX(MIN_SCREEN_HEIGHT, SCREEN_HEIGHT - DIV_HEIGHT - scene->view_screen_height);
    scene->comm_screen_height = 0;
  }
  if (div == DIV_VIEW_1) {
    // Top divider in comm view
    int32_t old_comm_height = scene->comm_screen_height;
    scene->comm_screen_height =
        MAX(MIN_SCREEN_HEIGHT,
            MIN(SCREEN_HEIGHT - (scene->view_screen_height + DIV_HEIGHT * 2 + MIN_SCREEN_HEIGHT),
                mouse_y));
    scene->time_screen_height += (old_comm_height - scene->comm_screen_height);
  }
  if (div == DIV_VIEW_2) {
    // Bottom divider in comm view
    // Keep comm view same height and change time view
    int32_t old_view_height   = scene->view_screen_height;
    scene->view_screen_height = MAX(MIN_SCREEN_HEIGHT,  // at least min screen height
                                    MIN(SCREEN_HEIGHT - (getViewVerticalOffset(scene, TIME_VIEW) +
                                                         MIN_SCREEN_HEIGHT + DIV_HEIGHT),
                                        SCREEN_HEIGHT - mouse_y));
    scene->time_screen_height += (old_view_height - scene->view_screen_height);
  }
}

void
setTitle(const scene_t *scene, const char *session_title)
{
  if (session_title == NULL) { return; }
  char *filter_str;
  char *mode_str;
  char *comm_str;

  switch (scene->mode & MODE_MASK) {
    case OPCODE_MODE: mode_str = "OPCODES"; break;
    case OTHER_PE_MODE: mode_str = "OTHER PE"; break;
    case DATA_MODE: mode_str = "DATA"; break;
    default: mode_str = ""; break;
  }

  if (scene->mode & COMM_MODE)
    comm_str = " -- Rates from PE i to PE j";
  else
    comm_str = "";

  switch (scene->filter) {
    case P2P_OTHER_FILTER | PUT_FILTER | GET_FILTER:
      filter_str = " -- Showing P2P operations only";
      break;
    case PUT_FILTER | GET_FILTER: filter_str = " -- Showing Gets and Puts only"; break;
    case P2P_OTHER_FILTER: filter_str = " -- Showing P2P (without Gets and Puts) only"; break;
    case PUT_FILTER: filter_str = " -- Showing Puts only"; break;
    case GET_FILTER: filter_str = " -- Showing Gets only"; break;
    case SYNC_FILTER: filter_str = " -- Showing sync operations only"; break;
    case ATOMIC_FILTER: filter_str = " -- Showing atomic operations only"; break;
    case USER_FILTER: filter_str = " -- Showing user defined operations only"; break;
    case REDUCTION_FILTER: filter_str = " -- Showing reduction operations only"; break;
    case COLLECTIVE_FILTER: filter_str = " -- Showing collective operations only"; break;
    case JOB_FILTER: filter_str = " -- Showing mpp_job operations only"; break;
    case CONTROL_FILTER: filter_str = " -- Showing control operations only"; break;
    case NO_FILTER: filter_str = ""; break;
    case 0: filter_str = " -- Showing no predefined opcode classes"; break;
    default: filter_str = " -- Showing multiple opcode classes"; break;
  }

  char *sep       = " -- ";
  int   total_len = 5 + strlen(sep) + strlen(session_title) + strlen(mode_str) + strlen(comm_str) +
                  strlen(filter_str);
  char full_title[total_len];
  snprintf(full_title, total_len, "%s%s%s%s%s", mode_str, comm_str, filter_str, sep, session_title);
  SDL_WM_SetCaption(full_title, NULL);
}

bool
resetScene(scene_t *scene, const scene_data_t *scene_data, int32_t selected_view, bool keep_markers)
{
  bool changed = false;
  if ((selected_view == TIME_VIEW) || (!(scene->mode & COMM_MODE))) {
    if ((scene->x_min != scene_data->limits->min_time) ||
        (scene->x_max != scene_data->limits->max_time) || (scene->y_min != 0.0) ||
        (scene->y_max != scene_data->npes) || (scene->last_start != 0)) {
      changed = true;
    }

    scene->x_min      = scene_data->limits->min_time;
    scene->x_max      = scene_data->limits->max_time;
    scene->y_min      = 0.0;
    scene->y_max      = scene_data->npes;
    scene->last_start = 0;
  }
  else if (selected_view == COMM_VIEW) {
    if ((scene->comm_x_min != 0.0) || (scene->comm_x_max != scene_data->limits->max_pe + 1) ||
        (scene->comm_y_min != 0.0) || (scene->comm_y_max != scene_data->npes)) {
      changed = true;
    }

    scene->comm_x_min = 0.0;
    scene->comm_x_max = scene_data->limits->max_pe + 1;
    scene->comm_y_min = 0.0;
    scene->comm_y_max = scene_data->npes;
  }
  int32_t ht = scene->time_screen_height;
  int32_t hc = scene->comm_screen_height;
  int32_t hv = scene->view_screen_height;

  resetHeights(scene);

  if ((ht != scene->time_screen_height) || (hc != scene->comm_screen_height) ||
      (hv != scene->view_screen_height)) {
    changed = true;
  }

  if ((scene->power != POWER_DEFAULT) || (scene->filter != NO_FILTER)) { changed = true; }

  scene->power  = POWER_DEFAULT;
  scene->filter = NO_FILTER;

  if (!keep_markers) {
    if (scene->marker_left != 0.0 || scene->marker_right != scene_data->limits->max_time ||
        scene->marker_top != 0.0 || scene->marker_bottom != scene_data->npes) {
      changed = true;
    }
    scene->marker_left   = 0.0;
    scene->marker_right  = scene_data->limits->max_time;
    scene->marker_top    = 0.0;
    scene->marker_bottom = scene_data->npes;
  }

  return changed;
}

void
refreshView(const scene_t *scene, int32_t view)
{
  // view == NO_VIEW or DIV_VIEW_* refreshes the entire screen
  int32_t H = 0;
  Sint32  x = 0;
  Uint32  w = 0;
  Sint32  y = 0;

  y = getViewVerticalOffset(scene, view);
  if (view == TIME_VIEW)
    H = scene->time_screen_height + DIV_HEIGHT;
  else if (view == COMM_VIEW)
    H = scene->comm_screen_height + DIV_HEIGHT;
  else if (view == OVER_VIEW)
    H = scene->view_screen_height;

  if (SDL_MUSTLOCK(screen)) SDL_UnlockSurface(screen);
  SDL_UpdateRect(screen, x, y, w, (Uint32)H);
  if (SDL_MUSTLOCK(screen)) SDL_LockSurface(screen);
}
