/**
 * @file vis_draw.c
 * @brief Functions for drawing elements.
 */

#include <assert.h>
#include "vis_private.h"

#define MAX_DETAIL_LEN 40

static double
computeCommScene(scene_t *scene, scene_data_t *scene_data, const profile_t **data, int64_t start,
                 int64_t end)
{
  int64_t s, t;
  int32_t other_pe = -1;
  double  mymax    = 0.0;
  int64_t arr_size = sizeof(double) * scene_data->limits->max_pe + 1;

  if (arr_size > MAX_WORKSPACE_SIZE) {
    fprintf(stderr, "WARNING: Trying to allocate %0.4lf GiB of workspace\n",
            (double)(2 * arr_size) / (1 << 30));
    return 0;
  }

  double *dt    = (double *)malloc(arr_size);
  double *units = (double *)malloc(arr_size);

  if ((dt == NULL) || (units == NULL)) {
    fprintf(stderr, "WARNING: Failed to allocate workspace in %s\n", __func__);
    return 0.0;
  }

  int64_t pe;

  bool show_p2p = ((scene->filter & (P2P_OTHER_FILTER | PUT_FILTER | GET_FILTER)) > 0);

  for (pe = start; pe < end; ++pe) {
    if ((pe < 0) || (pe >= scene_data->npes)) continue;

    memset((void *)dt, 0, (scene_data->limits->max_pe + 1) * sizeof(double));
    memset((void *)units, 0, (scene_data->limits->max_pe + 1) * sizeof(double));

    // Look back in time until we go out of time window
    int64_t new_start = 0;
    int64_t new_stop  = scene_data->pe_nsamples[pe];

    new_start = searchBack(data[pe], scene_data->pe_nsamples[pe], scene->last_start, scene->x_min);

    for (s = new_start; s < new_stop; ++s) {
      double sample_stop = (double)data[pe][s].stop;

      // Stop searching through samples once we find a sample that is sufficiently beyond the edge
      // of our scene (in time).
      if (sample_stop > (scene->x_max + MAX_COMM_TIME)) break;

      double sample_start = (double)data[pe][s].start;
      if ((sample_start > scene->x_max) || (sample_stop < scene->x_min)) continue;

      module_t module = getModule(data[pe][s]);

      if (MPP_MODULE_ID == module) {
        // The following classes only makes sense in mpp_util module
        opcode_t opcode = getOpcode(data[pe][s]);

        // Point-to-point operations
        // NOTE: assuming point-to-point operations have valid data field with number of bytes
        // transferred?
        if (IS_CLASS(module, opcode, PROF_OP_CLASS_P2P) && show_p2p &&
            opcodeFilter(scene->filter, scene->last_opcode, module, opcode)) {
          other_pe = data[pe][s].other_pe;
          if ((other_pe >= 0) && (other_pe <= scene_data->limits->max_pe)) {
            units[other_pe] += data[pe][s].data;
            dt[other_pe] += MAX(EPS_COMM_TIME, data[pe][s].stop - data[pe][s].start);
          }
        }

        // Atomic operations
        else if (IS_CLASS(module, opcode, PROF_OP_CLASS_ATOMIC) && !show_p2p &&
                 opcodeFilter(scene->filter, scene->last_opcode, module, opcode)) {
          other_pe = data[pe][s].other_pe;
          if ((other_pe >= 0) && (other_pe <= scene_data->limits->max_pe)) {
            units[other_pe] += 1;  // count the atomics
            dt[other_pe] += MAX(EPS_COMM_TIME, data[pe][s].stop - data[pe][s].start);
          }
        }
      }
    }

    // NOTE: t is other pe
    for (t = 0; t <= scene_data->limits->max_pe; ++t) {
      float units_per_sec                                              = units[t] / dt[t];
      scene_data->comm_data[pe * (scene_data->limits->max_pe + 1) + t] = units_per_sec;
      if (units_per_sec > mymax) mymax = units_per_sec;
    }
  }
  free(dt);
  free(units);
  return mymax;
}

static bounds_t
countSamplesInInterval(const profile_t *data, int64_t nsamples, double x_min, double x_max)
{
  // Binary search...
  int64_t  a          = 0;
  int64_t  max_sample = nsamples - 1;
  int64_t  b          = max_sample;
  bounds_t ret;

  if (b <= 0) {
    b = 0;
    goto DONE;
  }

  double stopA = (double)data[a].stop;
  double stopB = (double)data[b].stop;

  int64_t stepA_size = b / 2;
  int64_t stepB_size = b / 2;

  bool a_done = false;
  bool b_done = false;

  if (stopB < x_max) b_done = true;
  if (stopA > x_min) a_done = true;

  while (1) {
    if (b <= 0) {
      b = 0;
      a = 0;
      break;
    }
    if (!b_done) {
      if (stopB > x_max) b -= stepB_size;
      if (stopB <= x_max) b += stepB_size;
      stepB_size /= 2;
      if ((b > max_sample) || (b <= 0))
        b_done = true;
      else
        stopB = data[b].stop;
      if (stepB_size < 2) b_done = true;
    }
    if (!a_done) {
      if (stopA < x_min) a += stepA_size;
      if (stopA >= x_min) a -= stepA_size;
      stepA_size /= 2;
      if ((a > max_sample) || (a <= 0))
        a_done = true;
      else
        stopA = data[a].stop;
      if (stepA_size < 2) a_done = true;
    }
    if (a_done && b_done) break;
  }
DONE:
  ret.start = MAX(0, a - 2);
  ret.stop  = MAX(0, MIN(max_sample, b + 2));
  return ret;
}

// Drawing functions (single threaded)

/**
 * Draw a rectangle.
 *
 * @param a             Point in one corner of the rectangle to draw
 * @param b             Point in corner opposite point a
 * @param y_lower_bound Minimum y-value to draw (may cut the rectangle)
 * @param y_upper_bound Maximum y-value to draw (may cut the rectangle)
 * @param color         Color of the rectangle to draw
 * @param mask          Bool that determines if color is used as an xor mask or a raw color
 * @param width         Width of the line drawn
 */
static void
drawRect(point_t a, point_t b, int64_t y_lower_bound, int64_t y_upper_bound, uint32_t color,
         bool mask, int64_t width)
{
  int64_t x_min = MIN(a.x, b.x);
  int64_t x_max = MAX(a.x, b.x);
  int64_t y_min = MIN(a.y, b.y);
  int64_t y_max = MAX(a.y, b.y);
  int64_t x, y;

  // Draw the boundaries (width-wide)

  // Top side
  for (y = y_min; y < y_min + width; ++y)
    if (y >= y_lower_bound && y < y_upper_bound)
      for (x = x_min; x < x_max; ++x) {
        if (x >= SCREEN_WIDTH) break;
        if (x >= 0 && x < SCREEN_WIDTH) {
          if (mask)
            point(x, y) ^= color;
          else
            point(x, y) = color;
        }
      }

  // Bottom side
  if (y_max > y_min)
    for (y = y_max; y < y_max + width; ++y)
      if (y >= y_lower_bound && y < y_upper_bound)
        for (x = x_min; x < x_max + width; ++x) {
          if (x >= SCREEN_WIDTH) break;
          if (x >= 0 && x < SCREEN_WIDTH) {
            if (mask)
              point(x, y) ^= color;
            else
              point(x, y) = color;
          }
        }

  // Left side
  for (x = x_min; x < x_min + width; ++x)
    if (x >= 0 && x < SCREEN_WIDTH)
      for (y = y_min + width; y < y_max; ++y) {
        if (y >= SCREEN_HEIGHT) break;
        if (y >= y_lower_bound && y < y_upper_bound) {
          if (mask)
            point(x, y) ^= color;
          else
            point(x, y) = color;
        }
      }

  // Right side
  if (x_max > x_min)
    for (x = x_max; x < x_max + width; ++x)
      if (x >= 0 && x < SCREEN_WIDTH)
        for (y = y_min; y < y_max; ++y) {
          if (y >= SCREEN_HEIGHT) break;
          if (y >= y_lower_bound && y < y_upper_bound) {
            if (mask)
              point(x, y) ^= color;
            else
              point(x, y) = color;
          }
        }

  if (SDL_MUSTLOCK(screen)) SDL_UnlockSurface(screen);

  SDL_UpdateRect(screen, (Sint32)MAX(0, MIN(SCREEN_WIDTH, x_min)),
                 (Sint32)MAX(0, MIN(SCREEN_HEIGHT, y_min)),
                 (Uint32)MIN(SCREEN_WIDTH, (x_max - x_min) + width),
                 (Uint32)MIN(SCREEN_HEIGHT, (y_max - y_min) + width));

  if (SDL_MUSTLOCK(screen)) SDL_LockSurface(screen);
}

static void
drawDivider(int64_t offset)
{
  int32_t x, y;
  for (x = 0; x < SCREEN_WIDTH; ++x)
    for (y = offset; y < offset + DIV_HEIGHT; ++y)
      point(x, y) = DIV_COLOR;
}

static void
drawDividers(scene_t *scene)
{
  if (scene->mode & COMM_MODE) {
    drawDivider(getViewVerticalOffset(scene, DIV_VIEW_1));
    drawDivider(getViewVerticalOffset(scene, DIV_VIEW_2));
  }
  else {
    drawDivider(getViewVerticalOffset(scene, DIV_VIEW_0));
  }
}

static void
drawSample(const scene_t *scene, const scene_data_t *scene_data, profile_t sample, int64_t pe,
           double pix_per_pe, int32_t height, int32_t y_offset)
{
  int64_t  x, y, xmin, xmax;
  double   vspace     = 0;
  uint32_t val        = 0;
  double   time_scale = scene->x_max - scene->x_min;

  double   sample_stop  = (double)sample.stop;
  double   sample_start = (double)sample.start;
  module_t module       = getModule(sample);
  opcode_t opcode       = getOpcode(sample);

  int32_t tid = scene->show_threads ? getThreadID(sample) : 0;
  tid         = tid & THREAD_ID_MASK;  // Wrap thread id

  double scaled_start = (((sample_start - scene->x_min) / time_scale) * SCREEN_WIDTH);
  double scaled_stop  = (((sample_stop - scene->x_min) / time_scale) * SCREEN_WIDTH);

  double dxmin = scaled_start;
  double dxmax = MAX(scaled_stop, scaled_start + 2 * (MIN(scene->point_size, PIXEL_SCALE) - 1));

  if (scene->line_mode == STOP_POINT_MODE)  // Use stops for starting point
    dxmin = scaled_stop;
  if (scene->line_mode != LINE_MODE)  // Line mode
    dxmax = dxmin + MIN(scene->point_size, 3);

  // NOTE: put this after set_start so we don't skip samples in view when filter is turned off
  if (!opcodeFilter(scene->filter, scene->last_opcode, module, opcode)) return;

  // Get color and vertical spacing of sample
  if (0 != getVerticalOffsetAndColor(scene, scene_data, sample, &vspace, &val)) return;

  int64_t ymin = (int64_t)ceil(((double)(pe + vspace) - scene->y_min) * pix_per_pe);

  // Limit to PE boundary:
  // int64_t ymax = (int64_t) MAX( ymin + 1, MIN( ceil(((double)pe - scene->y_min) * pix_per_pe)
  //                               + pix_per_pe, ymin + scene->point_size ) );

  // NOTE: This lets samples cross PE boundaries when point size is large enough
  int64_t ymax = (int64_t)MAX(ymin + 1, ymin + scene->point_size);

  ymin = MAX(y_offset, MIN(height + y_offset, ymin + y_offset));
  ymax = MAX(y_offset, MIN(height + y_offset, ymax + y_offset));

  if (dxmin < SCREEN_WIDTH) {
    xmin = MAX(0, MIN(SCREEN_WIDTH, (int)dxmin));
    xmax = MAX(0, MIN(SCREEN_WIDTH, (int)dxmax + 1));

    int64_t xlen = xmax - xmin;

    for (y = (int64_t)ymin; y < (int64_t)ymax; ++y) {
      for (x = xmin; x < xmax; ++x)
        point(x, y) = val;

      // NOTE: Put some space between long samples (if next to similar samples)
      if (xlen > 20) {
        if ((xmin > 0) && (point(xmin - 1, y) == val)) point(xmin, y) = EMPTY_COLOR;
        if ((xmax < (SCREEN_WIDTH - 1)) && (point(xmax + 1, y) == val))
          point(xmax, y) = EMPTY_COLOR;
      }

      // NOTE: Make the points look 3-D
      if (y < (ymax - DEFAULT_POINT_SIZE)) xmin = MAX(0, MIN(SCREEN_WIDTH, xmin - 1));
      if (y > ymin + DEFAULT_POINT_SIZE - 2) xmax = MAX(0, MIN(SCREEN_WIDTH, xmax - 1));
    }
  }
}

static void
drawCommBackground(scene_t *scene, int64_t min, int64_t max, uint32_t color)
{
  //    TIME   (scene->time_screen_height)
  //    DIV    (DIV_HEIGHT)
  //    COMM   (scene->comm_screen_height)
  //    DIV    (DIV_HEIGHT)
  //  OVERVIEW (scene->view_screen_height)
  int64_t x, y;
  int32_t y_offset = getCommViewVerticalOffset(scene);
  if (max + y_offset >= SCREEN_HEIGHT) {
    fprintf(stderr, "ERROR: Out of bounds (max %ld, y_offset %d) in %s\n", max, y_offset, __func__);
    exit(1);
  }

  for (y = min + y_offset; y < max + y_offset; ++y)
    for (x = 0; x < SCREEN_WIDTH; ++x)
      point(x, y) = color;  // BACKGROUND_COLOR; // Fill the comm screen
}

static void
drawCommRows(scene_t *scene, scene_data_t *scene_data, int64_t start, int64_t end, double max)
{
  int64_t  x, y, z, xmin, xmax, ymin, ymax, s;
  uint32_t val;
  int32_t  H           = scene->comm_screen_height;
  int32_t  y_offset    = getCommViewVerticalOffset(scene);
  double   scene_x_min = scene->comm_x_min;
  double   scene_x_max = scene->comm_x_max;
  double   scene_y_min = scene->comm_y_min;
  double   pe_scale    = scene->comm_y_max - scene->comm_y_min;
  int64_t  pe;

  for (pe = start; pe < end; ++pe) {
    if ((pe < 0) || (pe >= scene_data->npes)) continue;

    // Set colors for each "other PE"
    ymin = (int64_t)floor(((double)pe - scene_y_min) / (pe_scale)*H);
    ymax = (int64_t)ceil(((double)(pe + 1) - scene_y_min) / (pe_scale)*H);
    if ((ymax < 0) || (ymin > H)) continue;
    ymin = MAX(0, ymin);
    ymax = MIN(H, ymax);

    for (s = 0; s <= scene_data->limits->max_pe; ++s) {
      xmin = (int)(((double)s - scene_x_min) / (scene_x_max - scene_x_min) * SCREEN_WIDTH);
      xmax = (int)(((double)(s + 1) - scene_x_min) / (scene_x_max - scene_x_min) * SCREEN_WIDTH);
      xmin = MAX(0, MIN(SCREEN_WIDTH, xmin));
      xmax = MAX(0, MIN(SCREEN_WIDTH, xmax));
      val  = scaledColor(scene_data->comm_data[pe * (scene_data->limits->max_pe + 1) + s], 0.0, max,
                         scene->power, scene->color_map);
      for (y = ymin; y < ymax; ++y) {
        z = y + y_offset;
        for (x = xmin; x < xmax; ++x)
          point(x, z) = val;
      }
    }
  }
}

/**
 * Draw the background for the time view
 *
 * @param scene         The scene
 * @param scene_data    Data for the scene
 * @param pixel_bounds  The range of pixels to be drawn by this thread
 * @param view          The identifier for the view being drawn (e.g., TIME_VIEW)
 */
static void
drawTimeBackground(const scene_t *scene, const scene_data_t *scene_data, bounds_t pixel_bounds,
                   int32_t view)
{
  int64_t x, y;
  int64_t min_pix = pixel_bounds.start;
  int64_t max_pix = pixel_bounds.stop;
  double  x_min   = (view == OVER_VIEW) ? scene->over_x_min : scene->x_min;
  double  x_max   = (view == OVER_VIEW) ? scene->over_x_max : scene->x_max;
  double  y_min   = (view == OVER_VIEW) ? scene->over_y_min : scene->y_min;
  double  y_max   = (view == OVER_VIEW) ? scene->over_y_max : scene->y_max;

  int32_t H        = getViewHeight(scene, view);
  int32_t y_offset = getViewVerticalOffset(scene, view);

  int64_t npes        = scene_data->npes;
  int64_t nthreads    = scene_data->limits->max_tid + 1;
  double  pe_scale    = y_max - y_min;
  double  pix_per_pe  = (double)H / pe_scale;
  double  num_threads = scene->show_threads ? (double)nthreads : 1.;
  double  min_time    = scene_data->limits->min_time;
  double  max_time    = scene_data->limits->max_time;

  bool new_pe   = true;
  bool new_node = true;
  bool new_tid  = true;

  if (max_pix + y_offset > SCREEN_HEIGHT) {
    fprintf(stderr, "ERROR: Out of bounds (max %ld, y_offset %d) in %s\n", max_pix, y_offset,
            __func__);
    exit(1);
  }

  for (y = min_pix; y < max_pix; ++y) {
    double  yt = pixel2val(y, (double)H, y_min, y_max);
    int32_t z  = y + y_offset;

    new_pe          = true;
    new_node        = true;
    int64_t curr_pe = (int64_t)floor(yt);
    int64_t old_pe  = (int64_t)floor(yt - (1. / pix_per_pe));
    int64_t old_pe2 = (int64_t)floor(yt - (2. / pix_per_pe));
    if (old_pe == curr_pe) new_pe = false;

    // Make node divider 2 pixels
    if (old_pe2 == curr_pe) new_node = false;

    new_tid          = true;
    int64_t curr_tid = (int64_t)floor(yt * num_threads);
    int64_t old_tid  = (int64_t)floor((yt - (1. / pix_per_pe)) * num_threads);
    if (old_tid == curr_tid) new_tid = false;

    for (x = 0; x < SCREEN_WIDTH; ++x) {
      double xt = pixel2val(x, (double)SCREEN_WIDTH, x_min, x_max);

      // Out of bounds is background color
      if ((yt < 0) || (yt > npes) || (xt < min_time) || (xt > max_time)) {
        point(x, z) = BACKGROUND_COLOR;
      }
      // Node Divider
      else if ((new_node) && (NULL != scene_data->node_map) &&
               (pix_per_pe > PE_PIX_THRESH / scene_data->limits->max_pes_per_node) &&
               (scene_data->node_map[curr_pe].pe_index == 0)) {
        point(x, z) = NODE_DIV_COLOR;
      }
      // PE Divider
      else if ((new_pe) && (pix_per_pe > PE_PIX_THRESH))
        point(x, z) = PE_DIV_COLOR;
      // Thread Divider
      else if ((new_tid) && (num_threads > 1) && (pix_per_pe > (PE_PIX_THRESH * num_threads)))
        point(x, z) = THREAD_DIV_COLOR;
      // Fill the rest with the empty sample color
      else
        point(x, z) = EMPTY_COLOR;
    }
  }
}

static void
drawTimeRows(scene_t *scene, const scene_data_t *scene_data, const profile_t **data, int64_t min,
             int64_t max, int32_t height, int32_t y_offset)
{
  int64_t  s;
  double   pe_scale   = scene->y_max - scene->y_min;
  double   pix_per_pe = (double)height / pe_scale;
  uint64_t last_start = scene->last_start;
  uint64_t set_start  = 1;

  int64_t pe;
  brand_t br;

  for (pe = min; pe < max; ++pe) {
    if ((pe < (int64_t)scene->y_min) || (pe < 0) || (pe >= scene->y_max) ||
        (pe >= scene_data->npes))
      continue;

    double ylower = (double)(pe + scene->y_min) * pix_per_pe;
    if (ceil(ylower) == ceil(ylower - pix_per_pe)) continue;

    brand_init(&br, pe);

    int64_t   n          = sample_heap_size(scene_data->sample_heaps[pe]);
    profile_t worst      = scene_data->sample_heaps[pe][n - 1];
    double    look_ahead = worst.stop - worst.start;

    // Look back in time until we go out of bounds
    int64_t new_start = 0;
    int64_t new_stop  = scene_data->pe_nsamples[pe];

    new_start = searchBack(data[pe], scene_data->pe_nsamples[pe], scene->last_start, scene->x_min);

    int64_t  step   = 1;
    bounds_t bounds = { .start = new_start, .stop = scene_data->pe_nsamples[pe] };
    if ((scene->decimate) || (scene->quick))  // decimate each PE separately
    {
      bounds           = countSamplesInInterval(data[pe], bounds.stop, scene->x_min, scene->x_max);
      int64_t nsamples = bounds.stop - bounds.start;

      step = (int64_t)MAX(1, nsamples / ((double)SCREEN_WIDTH * pix_per_pe));

      if (step > 1) {
        new_start = bounds.start;
        new_stop  = bounds.stop;
      }
    }

    for (s = new_start; s < new_stop; s += step) {
      if (step > 1) {
        s += brand(&br) % (step);
        if (s >= scene_data->pe_nsamples[pe]) break;  // don't go out of bounds
      }

      profile_t sample = data[pe][s];

      if ((double)sample.stop > (scene->x_max + look_ahead)) break;
      if (((double)sample.start > scene->x_max) || ((double)sample.stop < scene->x_min)) continue;

      if (set_start) {
        last_start = s;
        set_start  = 0;
      }

      drawSample(scene, scene_data, sample, pe, pix_per_pe, height, y_offset);
    }

    // Now draw samples in heap, if they exist. They are not subject
    // to the LOOK_AHEAD_TIME constraint.
    if (scene_data->sample_heaps != NULL) {
      for (s = 0; s < n; ++s) {
        if ((scene_data->sample_heaps[pe][s].stop == sample_HEAP_INIT.stop) &&
            (scene_data->sample_heaps[pe][s].start == sample_HEAP_INIT.start)) {
          // printHeap(scene_data->sample_heaps[pe]);
          break;
        }
        profile_t sample = scene_data->sample_heaps[pe][s];
        drawSample(scene, scene_data, sample, pe, pix_per_pe, height, y_offset);
      }
    }
  }

  uint64_t min_start = Loom_Reduce_Integer(last_start, LOOM_OP_MIN);
  uint64_t not_set   = Loom_Reduce_Integer(set_start, LOOM_OP_ADD);

  if (loom_thread_id() == 0) {
    if ((int)not_set == loom_warp_size())
      scene->last_start = 0;
    else
      scene->last_start = min_start;
  }
}

void
drawDragBoundary(const control_t *control, bool clear)
{
  drawRect(control->mouse_down, control->mouse_last, 0, SCREEN_HEIGHT, DRAG_XOR, true, 1);
  if (clear) return;
  drawRect(control->mouse_down, control->mouse_now, 0, SCREEN_HEIGHT, DRAG_XOR, true, 1);
}

void
drawBoundary(scene_t *scene, bool erase)
{
  int32_t H        = scene->view_screen_height;
  int32_t y_offset = SCREEN_HEIGHT - H;  // NOTE: positive integer
  int64_t x, y;
  int32_t cnt = 0;
  point_t a, b;

  a.x = scene->old_bound_left;
  a.y = scene->old_bound_top + y_offset;
  b.x = scene->old_bound_right;
  b.y = scene->old_bound_bottom + y_offset;

  // Overwrite old boundary rect (if necessary)
  if (erase) drawRect(a, b, y_offset, SCREEN_HEIGHT, BOUNDARY_XOR, true, 2);

  // Draw the new markers and set old marker
  if (0 == cnt) {
    // Draw 0 under boundary markers
    int64_t x_zero = (int64_t)(((0 - scene->over_x_min) * (double)SCREEN_WIDTH) /
                               (scene->over_x_max - scene->over_x_min));
    for (x = x_zero - 2; x < x_zero + 2; ++x)
      if (x >= 0 && x < SCREEN_WIDTH)
        for (y = 0; y < H; ++y) {
          if (y + y_offset >= SCREEN_HEIGHT) break;
          if (y >= 0 && y + y_offset >= 0 && y + y_offset < SCREEN_HEIGHT)
            point(x, y + y_offset) = ZERO_COLOR;
        }
  }

  int64_t x_min = (int64_t)(((scene->x_min - scene->over_x_min) * (double)SCREEN_WIDTH) /
                            (scene->over_x_max - scene->over_x_min));
  int64_t x_max = (int64_t)(((scene->x_max - scene->over_x_min) * (double)SCREEN_WIDTH) /
                            (scene->over_x_max - scene->over_x_min));
  int64_t y_min = (int64_t)(((scene->y_min - scene->over_y_min) * (double)H) /
                            (scene->over_y_max - scene->over_y_min));
  int64_t y_max = (int64_t)(((scene->y_max - scene->over_y_min) * (double)H) /
                            (scene->over_y_max - scene->over_y_min));

  scene->old_bound_left   = x_min;
  scene->old_bound_right  = MAX(x_min + 2, x_max);
  scene->old_bound_top    = y_min;
  scene->old_bound_bottom = MAX(y_min + 2, y_max);
  a.x                     = scene->old_bound_left;
  a.y                     = scene->old_bound_top + y_offset;
  b.x                     = scene->old_bound_right;
  b.y                     = scene->old_bound_bottom + y_offset;

  drawRect(a, b, y_offset, SCREEN_HEIGHT, BOUNDARY_XOR, true, 2);
}

/**
 * Draw vertical and horizontal markers in time view
 */
void
drawMarkers(scene_t *scene, bool erase)
{
  int64_t y        = 0;
  int64_t x        = 0;
  int32_t H        = scene->time_screen_height;
  int32_t y_offset = getViewVerticalOffset(scene, TIME_VIEW);

  if ((y_offset < 0) || (H + y_offset >= SCREEN_HEIGHT)) {
    fprintf(stderr, "ERROR: Out of bounds (H %d, y_offset %d) in %s\n", H, y_offset, __func__);
    exit(1);
  }
  if (erase) {
    // Erase old markers if they were on the screen
    x = scene->old_marker_left;
    if (x >= 0 && x < SCREEN_WIDTH) {
      for (y = 0 + y_offset; y < H + y_offset; ++y)
        point(x, y) ^= LEFT_MARKER_XOR;
    }
    x = scene->old_marker_right;
    if (x >= 0 && x < SCREEN_WIDTH) {
      for (y = 0 + y_offset; y < H + y_offset; ++y)
        point(x, y) ^= RIGHT_MARKER_XOR;
    }

    // Horizontal markers...
    y = scene->old_marker_top;
    if (y >= 0 && y < H) {
      for (x = 0; x < SCREEN_WIDTH; ++x)
        point(x, y + y_offset) ^= TOP_MARKER_XOR;
    }

    y = scene->old_marker_bottom;
    if (y >= 0 && y < H) {
      for (x = 0; x < SCREEN_WIDTH; ++x)
        point(x, y + y_offset) ^= BOTTOM_MARKER_XOR;
    }
  }

  // Draw the new markers and set old marker
  x                      = (int64_t)(((scene->marker_left - scene->x_min) * (double)SCREEN_WIDTH) /
                (scene->x_max - scene->x_min));
  scene->old_marker_left = x;

  if (x >= 0 && x < SCREEN_WIDTH) {
    for (y = 0 + y_offset; y < H + y_offset; ++y)
      point(x, y) ^= LEFT_MARKER_XOR;
  }

  x = (int64_t)(((scene->marker_right - scene->x_min) * (double)SCREEN_WIDTH) /
                (scene->x_max - scene->x_min));
  scene->old_marker_right = x;

  if (x >= 0 && x < SCREEN_WIDTH) {
    for (y = 0 + y_offset; y < H + y_offset; ++y)
      point(x, y) ^= RIGHT_MARKER_XOR;
  }

  // Horizontal markers
  // Draw the new markers and set old marker
  y = (int64_t)(((scene->marker_top - scene->y_min) * (double)H) / (scene->y_max - scene->y_min));
  scene->old_marker_top = y;

  if (y >= 0 && y < H) {
    for (x = 0; x < SCREEN_WIDTH; ++x)
      point(x, y + y_offset) ^= TOP_MARKER_XOR;
  }

  y                        = (int64_t)(((scene->marker_bottom - scene->y_min) * (double)H) /
                (scene->y_max - scene->y_min));
  scene->old_marker_bottom = y;

  if (y >= 0 && y < H) {
    for (x = 0; x < SCREEN_WIDTH; ++x)
      point(x, y + y_offset) ^= BOTTOM_MARKER_XOR;
  }
}

/**
 * @brief Draw text at position (x,y) on screen
 *
 * @param textImage      Image of text in ASCII order
 * @param string         Text to draw on screen
 * @param x              x position on screen
 * @param y              y position on screen
 * @param y_upper_bound  Upperbound of y position to be drawn
 * @param scale          Scale of display (scale of 2 is good for 4k monitors)
 */
void
drawText(SDL_Surface *textImage, const char *string, int x, int y, int y_upper_bound, int scale)
{
/* Rastered text in .bmp being loaded (16 characters per row)

    !"#$%&'()*+,-./
   0123456789:;<=>?
   @ABCDEFGHIJKLMNO
   PQRSTUVWXYZ[\]^_
   'abcdefghijklmno
   pqrstuvwxyz

*/
#define CHARS_PER_ROW 16
  SDL_Rect src  = { .h = (Uint16)getFontHeight(scale), .w = (Uint16)getFontWidth(scale) };
  SDL_Rect dst  = { .x = x, .y = y };
  int      cols = CHARS_PER_ROW;

  for (int i = 0; i < (int)strlen(string); ++i) {
    int frame = string[i] - ' ';  // subract <SPACE> to get correct position in rastered text
    src.y     = (frame / cols) * src.h;
    src.x     = (frame % cols) * src.w;

    SDL_Rect ch = { .h = src.h, .w = src.w, .x = src.x, .y = src.y };
    // Keep within bounds
    ch.h = MIN(MAX(0, y_upper_bound - y), src.h);

    SDL_BlitSurface(textImage, &ch, screen, &dst);
    dst.x += src.w;
  }
}

/**
 * @brief Draw a summary of a sample with upper left corner at (x,y).
 *
 * @param textImage   Image of text in ASCII order
 * @param scene       The scene
 * @param scene_data  Scene data
 * @param data        The sample to summarize
 * @param x           x position on screen
 * @param y           y position on screen
 * @param pe          PE of the sample
 * @param mapped_pe   Mapped PE of the sample
 * @param scale       Scale of the pixels
 */
void
drawSampleDetail(SDL_Surface *textImage, const scene_t *scene, const scene_data_t *scene_data,
                 profile_t data, int x, int y, int64_t pe, int64_t mapped_pe, int scale)
{
#define NLINES 7
  int  offset                        = getFontHeight(scale);
  char lines[NLINES][MAX_DETAIL_LEN] = { { 0 } };
  char text[MAX_DETAIL_LEN + 1]      = { 0 };
  int  max_cnt                       = 0;

  point_t sample_point1 = { .x = x - 2, .y = y - 2 };
  point_t sample_point2 = { .x = x + 2, .y = y + 2 };
  if ((data.start == data.stop) && (data.start == 0)) { return; }

  // Module (line 0)
  const char *module_name = moduleName(getModule(data));

  int cnt = 0;
  if (module_name) { cnt = snprintf(lines[0], MAX_DETAIL_LEN, "%s", module_name); }
  else {
    cnt = snprintf(lines[0], MAX_DETAIL_LEN, "Module %d", getModule(data));
  }
  max_cnt = MAX(max_cnt, cnt);

  // Opcode (line 1)
  cnt     = snprintf(lines[1], MAX_DETAIL_LEN, "%s", opcodeName(getModule(data), getOpcode(data)));
  max_cnt = MAX(max_cnt, cnt);

  // PE::hostname (line 2)
  cnt     = snprintf(lines[2], MAX_DETAIL_LEN, "PE %ld::%s", mapped_pe,
                 scene_data->node_map ? scene_data->node_map[pe].name : "");
  max_cnt = MAX(max_cnt, cnt);

  // Time (line 3)
  cnt     = snprintf(lines[3], MAX_DETAIL_LEN, "%0.6g sec",
                     ((double)data.stop - (double)data.start) / TIME_RESOLUTION);
  max_cnt = MAX(max_cnt, cnt);

  uint16_t thread_id = getThreadID(data);

  // Thread (line 4)
  cnt     = snprintf(lines[4], MAX_DETAIL_LEN, "Thread: %d", thread_id);
  max_cnt = MAX(max_cnt, cnt);

  // Data (line 5)
  cnt     = snprintf(lines[5], MAX_DETAIL_LEN, "Data: %ld", data.data);
  max_cnt = MAX(max_cnt, cnt);

  // Other PE (line 6)
  if (data.other_pe < 0) { cnt = snprintf(lines[6], MAX_DETAIL_LEN, "Other PE: N/A"); }
  else {
    cnt = snprintf(lines[6], MAX_DETAIL_LEN, "Other PE: %d", data.other_pe);
  }
  max_cnt = MAX(max_cnt, cnt);

  int view_height = getViewHeight(scene, TIME_VIEW);
  // NOTE: Set lower bound here to allow sample detail to overlap COMM_VIEW (assumes COMM_VIEW is
  // above TIME_VIEW)
  int y_lower_bound =
      MIN(getViewVerticalOffset(scene, TIME_VIEW), getViewVerticalOffset(scene, COMM_VIEW));
  int y_upper_bound = getViewVerticalOffset(scene, TIME_VIEW) + view_height;
  int nchars        = MIN(MAX_DETAIL_LEN - 1, max_cnt) + 1;
  int width         = getFontWidth(scale) * nchars;
  int height        = offset * NLINES;

  // Orient text left or right of selected point
  if (x > SCREEN_WIDTH / 2) { x -= width + 4; }
  else {
    x += 4;
  }

  // Orient text above or below selected point
  if ((y - y_lower_bound) > view_height / 2) { y -= height + 4; }
  else {
    y += 4;
  }

  int i = 0;
  for (i = 0; i < NLINES; i++) {
    assert(nchars <= MAX_DETAIL_LEN);
    char line[MAX_DETAIL_LEN + 1] = { 0 };
    memcpy(line, lines[i], MAX_DETAIL_LEN);
    snprintf(text, MAX_DETAIL_LEN + 1, "%*s", nchars, line);
    drawText(textImage, text, x, y + offset * i + 1,
             getViewVerticalOffset(scene, TIME_VIEW) + getViewHeight(scene, TIME_VIEW), scale);
  }

  point_t a = { .x = x, .y = y };
  point_t b = { .x = x + width, .y = y + height };

  uint32_t color  = 0;
  uint32_t opcode = getOpcode(data);
  uint32_t module = getModule(data);

  if (((scene->mode & MODE_MASK) == OTHER_PE_MODE) && (scene->color_mode != COLOR_0) &&
      (IS_CLASS(module, opcode, PROF_OP_CLASS_P2P)) && (MPP_MODULE_ID == module)) {
    // Gets and Puts (Color based on mode)
    double d = (double)data.data + 1;
    color =
        scaledColor(log(d), log((double)scene_data->limits->min_p2p + 1),
                    log((double)scene_data->limits->max_p2p + 1), scene->power, scene->color_map);
  }
  else {
    color = opcodeColor(module, opcode, scene->color_mode);
  }
  drawRect(a, b, y_lower_bound, y_upper_bound, color, false, scale > 1 ? 4 : 2);
  drawRect(sample_point1, sample_point2, y_lower_bound, y_upper_bound, DRAG_XOR, true, 2);
}

/**
 * @brief Draw detail of communication rate.
 *
 * @param textImage   Image of text in ASCII order
 * @param scene       The scene
 * @param scene_data  Scene data
 * @param control     The control data structure
 * @param scale       Scale of the pixels
 */
void
drawCommDetail(SDL_Surface *textImage, const scene_t *scene, const scene_data_t *scene_data,
               const control_t *control, int scale)
{
  int64_t pe        = (int64_t)control->mouse_y_min;
  int64_t pe_to     = (int64_t)control->mouse_x_min;
  int64_t mapped_pe = getMappedPEUnderMouse(control, scene_data);
  if (mapped_pe < 0) { return; }

  int x = control->mouse_down.x;
  int y = control->mouse_down.y;

#define COMM_DETAIL_LINES 2
  int  offset                                   = getFontHeight(scale);
  char lines[COMM_DETAIL_LINES][MAX_DETAIL_LEN] = { { 0 } };
  char text[MAX_DETAIL_LEN + 1]                 = { 0 };
  int  max_cnt                                  = 0;

  point_t sample_point1 = { .x = x - 2, .y = y - 2 };
  point_t sample_point2 = { .x = x + 2, .y = y + 2 };

  int cnt = 0;
  if (scene_data->node_map != NULL) {
    cnt = snprintf(lines[0], MAX_DETAIL_LEN, "PE %ld (%s) to PE %ld", mapped_pe,
                   scene_data->node_map[pe].name, pe_to);
  }
  else {
    cnt = snprintf(lines[0], MAX_DETAIL_LEN, "PE %ld to PE %ld", mapped_pe, pe_to);
  }

  max_cnt = MAX(max_cnt, cnt);

  uint64_t filter = scene->filter;

  if ((control->selected_view == COMM_VIEW) && (scene_data->comm_data != NULL)) {
    double data_rate =
        scene_data->comm_data[pe * (scene_data->limits->max_pe + 1) + pe_to] * TIME_RESOLUTION;
    double gb_per_sec = data_rate / (double)(1.0e9);
    // Do nothing if clicking on invalid point
    if (isnan(data_rate)) { return; }

    if (filter == PUT_FILTER) {
      cnt = snprintf(lines[1], MAX_DETAIL_LEN, "%0.3lf Put GB/sec", gb_per_sec);
    }
    else if (filter == GET_FILTER) {
      cnt = snprintf(lines[1], MAX_DETAIL_LEN, "%0.3lf Get GB/sec", gb_per_sec);
    }
    else if ((filter & (P2P_OTHER_FILTER | PUT_FILTER | GET_FILTER)) > 0) {
      cnt = snprintf(lines[1], MAX_DETAIL_LEN, "%0.3lf P2P GB/sec", gb_per_sec);
    }
    else if ((filter & ATOMIC_FILTER) > 0) {
      cnt = snprintf(lines[1], MAX_DETAIL_LEN, "%0.3lf Atomics/sec", data_rate);
    }
  }

  max_cnt = MAX(max_cnt, cnt);

  int view_height   = getViewHeight(scene, COMM_VIEW);
  int y_lower_bound = getViewVerticalOffset(scene, COMM_VIEW);
  int y_upper_bound = getViewVerticalOffset(scene, COMM_VIEW) + view_height;
  int nchars        = MIN(MAX_DETAIL_LEN - 1, max_cnt) + 1;
  int width         = getFontWidth(scale) * nchars;
  int height        = offset * COMM_DETAIL_LINES;

  // Orient text left or right of selected point
  if (x > SCREEN_WIDTH / 2) { x -= width + 4; }
  else {
    x += 4;
  }

  // Orient text above or below selected point
  if ((y - y_lower_bound) > view_height / 2) { y -= height + 4; }
  else {
    y += 4;
  }

  int i = 0;
  for (i = 0; i < COMM_DETAIL_LINES; i++) {
    assert(nchars <= MAX_DETAIL_LEN);
    char line[MAX_DETAIL_LEN + 1] = { 0 };
    memcpy(line, lines[i], MAX_DETAIL_LEN);
    snprintf(text, MAX_DETAIL_LEN + 1, "%*s", nchars, line);
    drawText(textImage, text, x, y + offset * i + 1,
             getViewVerticalOffset(scene, COMM_VIEW) + getViewHeight(scene, COMM_VIEW), scale);
  }

  point_t a = { .x = x, .y = y };
  point_t b = { .x = x + width, .y = y + height };

  uint32_t color =
      scaledColor(scene_data->comm_data[pe * (scene_data->limits->max_pe + 1) + pe_to], 0.0,
                  scene_data->last_comm_data.global_max, scene->power, scene->color_map);

  drawRect(a, b, y_lower_bound, y_upper_bound, color, false, scale > 1 ? 4 : 2);
  drawRect(sample_point1, sample_point2, y_lower_bound, y_upper_bound, DRAG_XOR, true, 2);
}

// Drawing functions (multi-threaded/thread-safe)

void
DrawOverview(scene_t *overview, const scene_t *scene, const scene_data_t *scene_data,
             const profile_t **data)
{
  int32_t  H_view   = scene->view_screen_height;
  bounds_t o_bounds = getLoomBounds(0, H_view);
  Loom_Barrier();
  drawTimeBackground(scene, scene_data, o_bounds, OVER_VIEW);
  Loom_Barrier();

  bounds_t pe_bounds     = getLoomBounds(0, scene_data->npes);
  overview->show_threads = scene->show_threads;
  drawTimeRows(overview, scene_data, data, pe_bounds.start, pe_bounds.stop, H_view,
               getOverViewVerticalOffset(scene));
  Loom_Barrier();
}

void
DrawScene(scene_t *scene, scene_data_t *scene_data, const profile_t **data)

{
  int32_t H_time = scene->time_screen_height;
  int32_t H_comm = scene->comm_screen_height;

  int64_t  min_pe    = MAX(0, floor(scene->y_min));
  int64_t  max_pe    = MIN(scene_data->npes, ceil(scene->y_max));
  bounds_t pe_bounds = getLoomBounds(min_pe, max_pe);
  bounds_t t_bounds  = getLoomBounds(0, H_time);

  drawTimeBackground(scene, scene_data, t_bounds, TIME_VIEW);
  Loom_Barrier();

  if (loom_thread_id() == 0) drawDividers(scene);

  drawTimeRows(scene, scene_data, data, pe_bounds.start, pe_bounds.stop, H_time,
               getViewVerticalOffset(scene, TIME_VIEW));
  Loom_Barrier();

  if (scene->mode & COMM_MODE) {
    min_pe    = MAX(0, floor(scene->comm_y_min));
    max_pe    = MIN(scene_data->npes, ceil(scene->comm_y_max));
    pe_bounds = getLoomBounds(min_pe, max_pe);
    t_bounds  = getLoomBounds(0, H_comm);

    drawCommBackground(scene, t_bounds.start, t_bounds.stop, BACKGROUND_COLOR);
    Loom_Barrier();

    if (scene_data->comm_data != NULL) {
      double global_max = 0.0;
      if (!((scene_data->last_comm_data.x_min == scene->x_min) &&
            (scene_data->last_comm_data.x_max == scene->x_max) &&
            (scene->filter == scene_data->last_comm_data.filter))) {
        // Compute the entire scene and save it
        bounds_t local_pe_bounds = getLoomBounds(0, scene_data->npes);
        double   local_max =
            computeCommScene(scene, scene_data, data, local_pe_bounds.start, local_pe_bounds.stop);
        global_max                            = Loom_Reduce_Floating(local_max, LOOM_OP_MAX);
        scene_data->last_comm_data.x_min      = scene->x_min;
        scene_data->last_comm_data.x_max      = scene->x_max;
        scene_data->last_comm_data.filter     = scene->filter;
        scene_data->last_comm_data.global_max = global_max;
      }

      if (scene_data->last_comm_data.global_max > 0) {
        drawCommRows(scene, scene_data, pe_bounds.start, pe_bounds.stop,
                     scene_data->last_comm_data.global_max);
        Loom_Barrier();
      }
    }
  }
}
