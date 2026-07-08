/**
 * @file vis_event.c
 * @brief getEvent() function to be called in event loop.
 */

#include "vis_private.h"

typedef struct sample_times_t {
  double time;
} sample_times_t;

#define MS_SORTTYPE    sample_times_t
#define MS_SORTKEY     time
#define MS_SORTKEYTYPE double
#include <multisort.h>
#undef MS_SORTKEYTYPE

#define NUM_BINS       10
#define MAX_BAR_LENGTH 100

/**
 * @brief Show histogram for specific opcode
 *
 * @param module
 * @param opcode
 * @param scene
 * @param scene_data
 * @param data
 */
void
showHistogram(module_t module, opcode_t opcode, scene_t *scene, const scene_data_t *scene_data,
              const profile_t **data)
{
  int64_t min_pe = MAX(0L, floor(scene->y_min));
  int64_t max_pe = MIN(scene_data->npes, ceil(scene->y_max));

  int32_t height     = getViewHeight(scene, TIME_VIEW);
  int32_t y_offset   = getViewVerticalOffset(scene, TIME_VIEW);
  double  time_scale = scene->x_max - scene->x_min;
  double  pe_scale   = scene->y_max - scene->y_min;
  double  pix_per_pe = (double)height / pe_scale;

  // Op count, min, max
  size_t          count           = 0;
  size_t          alloc           = 256;
  sample_times_t *sample_times    = malloc(alloc * sizeof(*sample_times));
  sample_times_t *data_per_second = malloc(alloc * sizeof(*data_per_second));

  for (int64_t pe = min_pe; pe < max_pe; ++pe) {
    if ((pe < 0) || (pe >= scene_data->npes)) { continue; }

    for (int64_t s = 0; s < scene_data->pe_nsamples[pe]; ++s) {
      profile_t sample = data[pe][s];

      module_t mod = getModule(sample);
      opcode_t op  = getOpcode(sample);
      if ((module == mod) && (opcode == op)) {
        double   vspace       = 0;
        double   sample_stop  = (double)sample.stop;
        double   sample_start = (double)sample.start;
        uint32_t color;
        if (0 != getVerticalOffsetAndColor(scene, scene_data, sample, &vspace, &color)) continue;

        int64_t ymin =
            y_offset + (int64_t)ceil(((double)(pe + vspace) - scene->y_min) * pix_per_pe);
        double dxmin = (((sample_start - scene->x_min) / time_scale) * SCREEN_WIDTH);
        double dxmax = (((sample_stop - scene->x_min) / time_scale) * SCREEN_WIDTH);

        if ((ymin >= y_offset) && (ymin <= (y_offset + height)) && (dxmin < SCREEN_WIDTH) &&
            (dxmax > 0)) {
          // Found a sample of the correct type in the window
          double time = sample_stop - sample_start;

          if (count >= alloc) {
            alloc *= 2;
            sample_times    = realloc(sample_times, alloc * sizeof(*sample_times));
            data_per_second = realloc(data_per_second, alloc * sizeof(*data_per_second));
          }
          sample_times[count].time    = time / TIME_RESOLUTION;
          data_per_second[count].time = (double)sample.data / sample_times[count].time;
          count++;
        }
      }
    }
  }
  if (count <= 1) {
    printf("Not enough samples for histogram\n");
    return;
  }

  ms_sort_sample_times_t(sample_times, count, 0);
  ms_sort_sample_times_t(data_per_second, count, 0);

  for (int i = 0; i < 2; ++i) {
    if (0 == i) { printf("\n\nHistogram of sample times for "); }
    if (1 == i) { printf("\n\nHistogram of data per second for "); }
    sample_times_t *times     = i == 0 ? sample_times : data_per_second;
    double          min_time  = times[0].time;
    double          max_time  = times[count - 1].time;
    double          bin_width = (max_time - min_time) / (double)(NUM_BINS);

    size_t max_bin_count        = 0;
    size_t bin_counts[NUM_BINS] = { 0 };
    for (size_t i = 0; i < count; ++i) {
      size_t bin = (size_t)((times[i].time - min_time) / bin_width);
      if (times[i].time == max_time) { bin = NUM_BINS - 1; }
      if (bin >= NUM_BINS) {
        fprintf(stderr, "ERROR!");
        exit(1);
      }
      bin_counts[bin]++;
      max_bin_count = MAX(max_bin_count, bin_counts[bin]);
    }

    const char *name = moduleName(module);
    if (name) { printf("%s::%s\n\n", name, opcodeName(module, opcode)); }
    else {
      printf("%d::%s\n\n", module, opcodeName(module, opcode));
    }

    for (int bin = 0; bin < NUM_BINS; ++bin) {
      double bin_min = min_time + bin_width * bin;
      double bin_max = min_time + bin_width * (bin + 1);
      size_t bar_length =
          (size_t)((double)bin_counts[bin] / (double)max_bin_count * MAX_BAR_LENGTH);
      bar_length                   = bin_counts[bin] == 0 ? 0 : MAX(1, bar_length);
      char bar[MAX_BAR_LENGTH + 1] = { 0 };
      for (size_t i = 0; i < bar_length; ++i) {
        bar[i] = '-';
      }
      printf("(%#0.3E, %#0.3E) :: %s (%ld)\n", bin_min, bin_max, bar, bin_counts[bin]);
    }
    printf("\n");
  }
}

// Event action helper functions
static void
setMouseBounds(scene_t *scene, control_t *control)
{
  int64_t offset  = SCREEN_HEIGHT - scene->view_screen_height;
  double  x_scale = (scene->over_x_max - scene->over_x_min);
  double  y_scale = (scene->over_y_max - scene->over_y_min);
  scene->x_min    = (control->mouse_down.x / (double)SCREEN_WIDTH) * x_scale + scene->over_x_min;
  scene->x_max    = (control->mouse_now.x / (double)SCREEN_WIDTH) * x_scale + scene->over_x_min;
  scene->y_min    = (control->mouse_down.y - offset) / (double)scene->view_screen_height * y_scale +
                 scene->over_y_min;
  scene->y_max = (control->mouse_now.y - offset) / (double)scene->view_screen_height * y_scale +
                 scene->over_y_min;

  double tmp = 0;
  if (scene->x_min > scene->x_max)  // Swap
  {
    tmp          = scene->x_min;
    scene->x_min = scene->x_max;
    scene->x_max = tmp;
  }
  if (scene->y_min > scene->y_max)  // Swap
  {
    tmp          = scene->y_min;
    scene->y_min = scene->y_max;
    scene->y_max = tmp;
  }
}

static void
setSyncParameters(control_t *control, int64_t sync_point)
{
  control->sync_point    = sync_point;
  control->resync        = true;
  control->redraw        = true;
  control->draw_markers  = true;
  control->prompt        = false;
  control->draw_overview = true;
}

static void
updateMarker(SDL_Event event, double marker_min, double marker_max, double mouse_marker,
             int32_t screen_size, double *p_marker_a, double *p_marker_b)
{
  // Set markers
  if (event.button.button == SDL_BUTTON_LEFT)
    *p_marker_a = mouse_marker * (marker_max - marker_min) / screen_size + marker_min;
  if (event.button.button == SDL_BUTTON_RIGHT)
    *p_marker_b = mouse_marker * (marker_max - marker_min) / screen_size + marker_min;
  if (*p_marker_a > *p_marker_b) {
    double tmp  = *p_marker_a;
    *p_marker_a = *p_marker_b;
    *p_marker_b = tmp;
  }
}

static void
snapToPEs(scene_t *scene, const scene_data_t *scene_data)
{
  if (scene->y_min > 0) scene->y_min = floor(scene->y_min);
  if (scene->y_max < scene_data->npes) scene->y_max = ceil(scene->y_max);
}

bool resize = false;

static void
applyResize(control_t *control)
{
  // NOTE: On some systems the video resizing seems to be buggy. This is a work around that seems to
  // work reasonably well. The SDL_VIDEORESIZE event is registered and on the next event, we can
  // apply the new size. We see strange behavior when the resize is applied immediately in the
  // SDL_VIDEORESIZE event.
  screen = SDL_SetVideoMode(SCREEN_WIDTH, SCREEN_HEIGHT, 32, SDL_SWSURFACE | SDL_RESIZABLE);
  pnt    = screen->pixels;
  control->redraw        = true;
  control->draw_overview = true;
  resize                 = false;
}

// SDL event capture function
void
getEvent(scene_t *scene, control_t *control, scene_data_t *scene_data, const profile_t **data)
{
  static int64_t event_cnt = 0;
  SDL_Event      event;
  scene_t        tmp;
  bool           redo_undo  = false;
  uint32_t       tmp_filter = NO_FILTER;
  memcpy(&tmp, scene, sizeof(scene_t));

  // Save the current scene...
  int64_t index                    = scene_data->curr_param_cnt % MAX_SCENE_HISTORY_DEPTH;
  scene_data->scene_history[index] = *scene;
  scene_data->max_param_cnt        = MAX(scene_data->curr_param_cnt, scene_data->max_param_cnt);
  if ((scene_data->max_param_cnt - scene_data->min_param_cnt) >= MAX_SCENE_HISTORY_DEPTH)
    scene_data->min_param_cnt = scene_data->max_param_cnt - MAX_SCENE_HISTORY_DEPTH + 1;

#define NUM_EVENTS 100
  SDL_Event events[NUM_EVENTS];

  // Look for SDL_QUIT events. Quit if there was one.
  int count = SDL_PeepEvents(events, NUM_EVENTS, SDL_GETEVENT, SDL_QUITMASK);
  if (count) {
    printf("Quit\n");
    control->done = true;
    return;
  }

  // Drop mouse motion and key down events that built up in the event queue while between calls to
  // SDL_WaitEvent(). This seems to keep everything responsive, and then we don't have a long lag
  // time to respond to every event that ever happens during refreshes. We want to keep mouse up and
  // down events, but with decimation turned off, we throw out mouse down events to keep things from
  // getting behind.
  if (!scene->decimate) {
    SDL_PeepEvents(events, NUM_EVENTS, SDL_GETEVENT, SDL_EVENTMASK(SDL_KEYDOWN));
    SDL_PeepEvents(events, NUM_EVENTS, SDL_GETEVENT, SDL_MOUSEBUTTONDOWNMASK);
  }
  SDL_PeepEvents(events, NUM_EVENTS, SDL_GETEVENT, SDL_EVENTMASK(SDL_MOUSEMOTION));

  if (SDL_PollEvent(&event)) {
    int mouse_x, mouse_y;
    SDL_GetMouseState(&mouse_x, &mouse_y);
    int32_t view = getView(scene, mouse_x, mouse_y);

    // Maintain selection of divider when resizing and dragging
    if ((!control->resize_overview) && (!control->dragging)) { control->selected_view = view; }

    double  x_inc, y_inc;
    double *p_xmin;
    double *p_xmax;
    double *p_ymin;
    double *p_ymax;

    if ((view == TIME_VIEW) || (view == OVER_VIEW)) {
      x_inc  = MAX(MIN_TIME_STEP, PAN_RATIO * (scene->x_max - scene->x_min));
      y_inc  = MAX(MIN_PE_STEP, PAN_RATIO * (scene->y_max - scene->y_min));
      p_xmin = &(scene->x_min);
      p_xmax = &(scene->x_max);
      p_ymin = &(scene->y_min);
      p_ymax = &(scene->y_max);
    }
    else if (view == COMM_VIEW) {
      x_inc  = MAX(MIN_TIME_STEP, PAN_RATIO * (scene->comm_x_max - scene->comm_x_min));
      y_inc  = MAX(MIN_PE_STEP, PAN_RATIO * (scene->comm_y_max - scene->comm_y_min));
      p_xmin = &(scene->comm_x_min);
      p_xmax = &(scene->comm_x_max);
      p_ymin = &(scene->comm_y_min);
      p_ymax = &(scene->comm_y_max);
    }
    else {
      // Set p_ymin p_ymax pointers so syncing y-axes in COMM_VIEW and TIME_VIEW will work
      x_inc  = 0;
      y_inc  = 0;
      p_xmin = &(scene->x_min);
      p_xmax = &(scene->x_max);
      p_ymin = &(scene->y_min);
      p_ymax = &(scene->y_max);
      // printf( "NO VIEW SELECTED\n" );
    }

    switch (event.type) {
      case SDL_QUIT: control->done = true; break;

      case SDL_MOUSEMOTION: {
        if (resize) { applyResize(control); }

        if (event.motion.x == 0 || event.motion.x == SCREEN_WIDTH - 1 || event.motion.y == 0 ||
            event.motion.y == SCREEN_HEIGHT - 1) {
          if ((control->dragging) &&
              (control->selected_view == OVER_VIEW))  // Clear boundary when mouse leaves window
                                                      // (after selecting the OVER_VIEW)
          {
            drawDragBoundary(control, true);
          }
          control->dragging        = false;
          control->resize_overview = false;
        }

        if (control->selected_view != view) {
          // Moved out of selected view (clear the boundary in the overview)
          if (control->selected_view == OVER_VIEW) drawDragBoundary(control, true);
          control->dragging = false;
        }

        if ((control->dragging) && (control->selected_view == view)) {
          // Reduce the number of refreshes
          control->mouse_now.x = mouse_x;
          control->mouse_now.y = mouse_y;

          if (control->selected_view == OVER_VIEW) {
            // Draw a boundary in the overview window
            drawDragBoundary(control, false);
          }
          else if ((control->selected_view == TIME_VIEW) || (control->selected_view == COMM_VIEW)) {
            double xnew = pixel2val(control->mouse_now.x, SCREEN_WIDTH, *p_xmin, *p_xmax);
            double xold = pixel2val(control->mouse_last.x, SCREEN_WIDTH, *p_xmin, *p_xmax);
            double ynew = pixel2val(control->mouse_now.y,
                                    getViewHeight(scene, control->selected_view), *p_ymin, *p_ymax);
            double yold = pixel2val(control->mouse_last.y,
                                    getViewHeight(scene, control->selected_view), *p_ymin, *p_ymax);
            *p_xmin += xold - xnew;
            *p_xmax += xold - xnew;
            *p_ymin += yold - ynew;
            *p_ymax += yold - ynew;
            control->redraw          = true;
            control->draw_overview   = true;
            control->terminal_status = true;
            scene->quick             = true;
          }
          control->mouse_last.x = mouse_x;
          control->mouse_last.y = mouse_y;
        }

        if (control->resize_overview) {
          changeHeights(scene, control->selected_view, mouse_y);
          control->redraw        = true;
          scene->quick           = true;
          control->draw_overview = true;
        }
      } break;

      case SDL_MOUSEBUTTONUP: {
        scene->quick = false;  // Turn off quick drawing when mouse button is up
        if ((control->selected_view == OVER_VIEW) && (control->dragging))
          drawDragBoundary(control, true);

        if (control->resize_overview) {
          changeHeights(scene, control->selected_view, mouse_y);
          control->redraw        = true;
          control->draw_overview = true;
        }
        control->resize_overview = false;

        // Dragging with any button is permitted (not necessarily implemented)
        if (control->dragging) {
          if (control->selected_view == OVER_VIEW) {
            control->mouse_now.x = mouse_x;
            control->mouse_now.y = mouse_y;
            if ((control->mouse_now.x != control->mouse_down.x) &&
                (control->mouse_now.y != control->mouse_down.y)) {
              setMouseBounds(scene, control);
            }
          }
          control->redraw          = true;
          control->terminal_status = true;
        }
        control->dragging = false;
      } break;

      case SDL_MOUSEBUTTONDOWN: {
        if (resize) { applyResize(control); }

        control->mouse_down.x = mouse_x;
        control->mouse_down.y = mouse_y;

        control->prompt = false;  // Clear the prompt

        int64_t offset       = getViewVerticalOffset(scene, view);
        double  scale        = (*p_xmax - *p_xmin) / SCREEN_WIDTH;
        control->mouse_x_min = (mouse_x - 0.5) * scale + *p_xmin;
        control->mouse_x_max = control->mouse_x_min + scale;
        control->mouse_y_min =
            (mouse_y - offset) * (*p_ymax - *p_ymin) / getViewHeight(scene, view) + *p_ymin;

        // Ctrl-click (print entries)
        if (((control->ctrl) || (control->alt)) &&
            ((event.button.button == SDL_BUTTON_LEFT) ||
             (event.button.button == SDL_BUTTON_MIDDLE) ||
             (event.button.button == SDL_BUTTON_RIGHT)) &&
            (view != OVER_VIEW)) {
          // Ctrl-shift click (print entries)
          if (control->ctrl && control->shift) { control->print_entries = true; }

          // Otherwise ctrl-click (snap markers to left, right, or both ends of a sample)
          else if (control->ctrl) {
            if (event.button.button == SDL_BUTTON_RIGHT) { control->snap_right = true; }
            if (event.button.button == SDL_BUTTON_LEFT) { control->snap_left = true; }
            if (event.button.button == SDL_BUTTON_MIDDLE) {
              control->snap_left  = true;
              control->snap_right = true;
            }
            control->redraw = true;
          }
        }

        if ((view == OVER_VIEW) || (view & DIV_VIEW_MASK) ||
            (event.button.button == SDL_BUTTON_LEFT)) {
          if (!control->dragging) {
            control->dragging     = true;
            control->mouse_last.x = mouse_x;
            control->mouse_last.y = mouse_y;
            control->mouse_now.x  = mouse_x;
            control->mouse_now.y  = mouse_y;
          }
          if (view & DIV_VIEW_MASK) { control->resize_overview = true; }
        }

        double zoom_ratio = ZOOM_RATIO;
        switch (event.button.button) {
          case SDL_BUTTON_RIGHT:
          case SDL_BUTTON_MIDDLE:
            if ((view != OVER_VIEW) && !control->ctrl && !control->alt && !control->shift) {
              control->redraw              = SDL_BUTTON_RIGHT == event.button.button;
              control->draw_sample_summary = true;
            }
            // fallthrough
          case SDL_BUTTON_LEFT:
            if (view == TIME_VIEW) {
              // Set markers
              if (control->shift) {
                updateMarker(event, scene->y_min, scene->y_max, mouse_y, getViewHeight(scene, view),
                             &scene->marker_top, &scene->marker_bottom);
              }
              if (control->alt) {
                updateMarker(event, scene->x_min, scene->x_max, mouse_x, SCREEN_WIDTH,
                             &scene->marker_left, &scene->marker_right);
              }
              if (!control->alt && !control->shift) {
                break;  // No markers
              }

              if (control->ctrl)
                printLine("Selected PEs [%ld : %ld]",
                          scene_data->pe_map[(int64_t)MAX(0, floor(scene->marker_top))],
                          scene_data->pe_map[(int64_t)MIN(scene_data->npes - 1,
                                                          ceil(scene->marker_bottom) - 1)]);

              else if (control->shift)
                printLine("Selected times [%2.7lf : %2.7lf] (diff = %lf)",
                          scene->marker_left / TIME_RESOLUTION,
                          scene->marker_right / TIME_RESOLUTION,
                          (scene->marker_right - scene->marker_left) / TIME_RESOLUTION);
              control->draw_markers = true;
            }
            break;
          // Scroll wheel zoom
          case SDL_BUTTON_WHEELUP:
            zoom_ratio = 1. / ZOOM_RATIO;
            // fallthrough
          case SDL_BUTTON_WHEELDOWN:
            if ((view == COMM_VIEW) || (view == TIME_VIEW)) {
              // Zoom in/out x-axis (alt-scroll is horizontal zoom)
              if (control->alt || ((!control->alt) && (!control->shift))) {
                double xmin       = *p_xmin;
                double xmax       = *p_xmax;
                double x          = (double)mouse_x * (xmax - xmin) / SCREEN_WIDTH + xmin;
                double new_p_xmin = x - zoom_ratio * (x - xmin);
                double new_p_xmax = zoom_ratio * (xmax - xmin) + (new_p_xmin);
                if ((new_p_xmax) - (new_p_xmin) > 2 * MIN_TIME_STEP) {
                  *p_xmin = MAX(-(scene_data->limits->max_time - scene_data->limits->min_time),
                                new_p_xmin);
                  *p_xmax = MIN(2 * (scene_data->limits->max_time - scene_data->limits->min_time),
                                new_p_xmax);
                }
              }
              // Zoom in/out (y-axis) (shift-scroll is vertical zoom)
              if (control->shift || ((!control->alt) && (!control->shift))) {
                double ymin        = *p_ymin;
                double ymax        = *p_ymax;
                double pes_in_view = ymax - ymin;
                // Limit zooming to avoid over/underflow issues)
                if (!control->shift) {
                  // Adjust vertical zoom to slow down as fewer PEs are in view
                  double adjustment = 1. / pes_in_view * 20;
                  zoom_ratio        = (adjustment + zoom_ratio) / (1. + adjustment);
                }
                // Limit vertical zoom when zoomed far in
                if (!((!control->shift) &&
                      (((zoom_ratio < 1.0) && (ymin + 1 > ymax)) ||
                       ((zoom_ratio > 1.0) && (ymax - ymin > scene_data->npes * 3))))) {
                  double y = (((double)mouse_y - (double)getViewVerticalOffset(scene, view)) *
                                  (ymax - ymin) / getViewHeight(scene, view) +
                              ymin);
                  double new_p_ymin = MAX(-scene_data->npes, y - zoom_ratio * (y - ymin));
                  double new_p_ymax =
                      MIN(2 * scene_data->npes, zoom_ratio * (ymax - ymin) + (new_p_ymin));
                  if ((new_p_ymax) - (new_p_ymin) > 3 * y_inc) {
                    *p_ymin = new_p_ymin;
                    *p_ymax = new_p_ymax;
                  }
                }
              }
              control->redraw          = true;
              control->terminal_status = true;
            }
            break;

          default: break;
        }       // END event.button.button
      } break;  // END MOUSE BUTTON DOWN EVENTS

      case SDL_VIDEORESIZE:
        control->prompt = false;  // Clear the prompt
        // printf("Resize: %d x %d\n", SCREEN_HEIGHT, SCREEN_WIDTH);
        // printf("    to: %d x %d\n", event.resize.h, event.resize.w);
        SCREEN_WIDTH  = MAX(MIN_SCREEN_WIDTH, event.resize.w);
        SCREEN_HEIGHT = MAX(MIN_TOTAL_SCREEN_HEIGHT, event.resize.h);
        resizeHeights(scene);
        resize = true;
        break;  // END VIDEO RESIZE EVENT

        // Key strokes
      case SDL_KEYUP:  // Catch shift
        if (resize) { applyResize(control); }
        switch (event.key.keysym.sym) {
          case SDLK_RSHIFT:
          case SDLK_LSHIFT: control->shift = false; break;
          case SDLK_LCTRL:
          case SDLK_RCTRL: control->ctrl = false; break;
          case SDLK_LALT:
          case SDLK_RALT: control->alt = false; break;
          default: break;
        }
        break;
      case SDL_KEYDOWN: {
        if (resize) { applyResize(control); }
        // Keystoke behavior for resync prompt
        if (control->prompt) {
          switch (event.key.keysym.sym) {
            case SDLK_s: setSyncParameters(control, SYNC_LAST_STARTUP); break;
            case SDLK_r: setSyncParameters(control, SYNC_RIGHT_MARKER); break;
            case SDLK_l: setSyncParameters(control, SYNC_LEFT_MARKER); break;
            case SDLK_u: setSyncParameters(control, SYNC_USER_RIGHT); break;
            default: control->prompt = false; break;
          }
          printLine(" ");
        }

        // Standard keystroke behavior...
        else {
          switch (event.key.keysym.sym) {
            case SDLK_RSHIFT:
            case SDLK_LSHIFT: control->shift = true; break;
            case SDLK_LCTRL:
            case SDLK_RCTRL: control->ctrl = true; break;
            case SDLK_LALT:
            case SDLK_RALT:
              control->alt = true;
              break;

              // All incremental zooming and panning keys
            case SDLK_DELETE:
            case SDLK_i:
            case SDLK_INSERT:
            case SDLK_o:
            case SDLK_END:
            case SDLK_HOME:
            case SDLK_LEFT:
            case SDLK_RIGHT:
            case SDLK_UP:
            case SDLK_DOWN:
              switch (event.key.keysym.sym) {
                case SDLK_DELETE:
                case SDLK_i:
                  if ((*p_xmax) - (*p_xmin) > 2 * MIN_TIME_STEP) {
                    (*p_xmin) += x_inc;
                    (*p_xmax) -= x_inc;
                  }
                  break;
                case SDLK_INSERT:
                case SDLK_o:
                  (*p_xmin) -= x_inc;
                  (*p_xmax) += x_inc;
                  break;
                case SDLK_END:
                  if ((*p_ymax) - (*p_ymin) > 3 * y_inc) {
                    (*p_ymin) += y_inc;
                    (*p_ymax) -= y_inc;
                  }
                  break;
                case SDLK_HOME:
                  (*p_ymin) -= y_inc;
                  (*p_ymax) += y_inc;
                  break;
                case SDLK_LEFT:
                  (*p_xmin) -= x_inc;
                  (*p_xmax) -= x_inc;
                  break;
                case SDLK_RIGHT:
                  (*p_xmin) += x_inc;
                  (*p_xmax) += x_inc;
                  break;
                case SDLK_UP:
                  (*p_ymin) -= y_inc;
                  (*p_ymax) -= y_inc;
                  break;
                case SDLK_DOWN:
                  (*p_ymin) += y_inc;
                  (*p_ymax) += y_inc;
                  break;
                default: break;
              }

              *p_ymin = MAX(-scene_data->npes, *p_ymin);
              *p_ymax = MIN(2 * scene_data->npes, *p_ymax);
              *p_xmin =
                  MAX(-(scene_data->limits->max_time - scene_data->limits->min_time), *p_xmin);
              *p_xmax =
                  MIN(2 * (scene_data->limits->max_time - scene_data->limits->min_time), *p_xmax);
              control->redraw          = true;
              control->terminal_status = true;
              break;

            case SDLK_PAGEUP: scene->power *= POWER_SCALE;  // Fall through
            case SDLK_PAGEDOWN:
              if (event.key.keysym.sym == SDLK_PAGEDOWN) scene->power /= POWER_SCALE;
              printLine("Color scale: %lf", scene->power);
              control->redraw        = true;
              control->draw_overview = true;
              break;

            case SDLK_EQUALS: scene->point_size++;  // Fall through
            case SDLK_MINUS:
              if (event.key.keysym.sym == SDLK_MINUS)
                scene->point_size = MAX(1, scene->point_size - 1);
              control->redraw = true;
              printLine("Point depth: %ld", MIN(MAX_POINT_SIZE, scene->point_size));
              break;

            case SDLK_d:
              scene->decimate = scene->decimate ? false : true;
              printLine("Decimation is %s", scene->decimate ? "ON" : "OFF");
              control->redraw = true;
              break;

            case SDLK_s:
              if (event.key.keysym.mod & (KMOD_LSHIFT | KMOD_RSHIFT)) {
                control->prompt = true;
                printLine(
                    "Resync scene to left marker, right marker, startup,"
                    " user sync, or cancel? (l/r/s/u/any other key):");
              }
              else {
                snapToPEs(scene, scene_data);
                control->print_summary = true;
                control->redraw        = true;
              }
              break;

            case SDLK_l:
              scene->line_mode = (scene->line_mode + 1) % N_LINE_MODES;
              control->redraw  = true;
              if (scene->line_mode == LINE_MODE)
                printLine("Line mode");
              else if (scene->line_mode == START_POINT_MODE)
                printLine("Start point mode");
              else if (scene->line_mode == STOP_POINT_MODE)
                printLine("Stop point mode");
              break;

            case SDLK_e:
              scene->show_status = scene->show_status ? false : true;
              control->redraw    = true;
              break;

            case SDLK_t:
              scene->show_threads    = scene->show_threads ? false : true;
              control->redraw        = true;
              control->draw_overview = true;
              break;

            case SDLK_BACKSPACE:
            case SDLK_z:
              if ((event.key.keysym.mod & (KMOD_LCTRL | KMOD_RCTRL)) ||
                  (event.key.keysym.sym == SDLK_BACKSPACE)) {
                // START: UNDO/REDO
                redo_undo = true;
                // Ctrl-Shift-Z
                if (control->shift) {
                  // redo
                  if (scene_data->curr_param_cnt < scene_data->max_param_cnt)
                    scene_data->curr_param_cnt++;
                  else
                    printLine("No further changes to redo\n");
                }
                else {
                  // undo
                  if (scene_data->curr_param_cnt > scene_data->min_param_cnt)
                    scene_data->curr_param_cnt--;
                  else
                    printLine("No further changes to undo\n");
                }
                index                    = scene_data->curr_param_cnt % MAX_SCENE_HISTORY_DEPTH;
                *scene                   = scene_data->scene_history[index];
                control->redraw          = true;
                control->draw_overview   = true;
                control->terminal_status = true;
                setTitle(scene, scene_data->title);

                break;  // END: UNDO/REDO
              }

              // Zoom to markers. z and alt-z zooms to horizontal markers,
              // shift-z zooms to vertical markers.
              if ((control->shift)) {
                scene->y_min = scene->marker_top;
                scene->y_max = scene->marker_bottom;
              }
              if ((control->alt) || (!control->alt && !control->shift)) {
                scene->x_min = scene->marker_left;
                scene->x_max = scene->marker_right;
              }
              control->redraw = true;
              if (scene->x_min >= scene->x_max) scene->x_max = scene->x_min + MIN_TIME_STEP;
              if (scene->y_min >= scene->y_max) scene->y_max = scene->y_min + MIN_PE_STEP;
              control->terminal_status = true;
              break;

            case SDLK_q:
              if ((event.key.keysym.mod & KMOD_SHIFT) || (event.key.keysym.mod & KMOD_ALT))
                control->done = true;
              break;

            case SDLK_h:
              if (event.key.keysym.mod & KMOD_ALT) {
                showHistogram(scene->last_opcode >> 8, scene->last_opcode & 0xff, scene, scene_data,
                              data);
              }
              else if (event.key.keysym.mod & KMOD_SHIFT) {
                visHelp();
              }
              else {
                printKeys();
                printMouse();
              }
              break;

              // Write parameters to file
            case SDLK_w: {
              char *base  = NULL;
              char *title = strdup(scene_data->title);
              if (scene_data->parameter_file_out)
                base = scene_data->parameter_file_out;
              else {
                replaceSlash(title, '_');
                replaceLeadingDots(title, '_');
                base = basename(title);
              }
              if (event.key.keysym.mod & KMOD_SHIFT) {
                printSceneData(scene_data);
                printScene(scene);

                if (SUCCESS != writeParameters(base, scene))
                  fprintf(stderr, "ERROR: Failed to write parameters\n");
              }
              else {
                writeBMPScreenshot(base);
              }
              free(title);
            } break;
            case SDLK_r: {
              bool changed = resetScene(scene, scene_data, control->selected_view, control->shift);
              if (changed) {
                control->redraw          = true;
                control->draw_markers    = true;
                control->draw_overview   = true;
                control->terminal_status = true;
                setTitle(scene, scene_data->title);
              }
            } break;

            // FILTERS:
            // Start filter cases that fall through (a couple
            // special cases break out of switch statement).
            case SDLK_p:
              if (event.key.keysym.sym == SDLK_p) {
                if (event.key.keysym.mod & KMOD_CTRL) {
                  // Ctrl-p
                  printSceneData(scene_data);
                  printScene(scene);
                  break;
                }
                else {
                  if (event.key.keysym.sym == SDLK_p) {
                    tmp_filter = P2P_OTHER_FILTER | PUT_FILTER | GET_FILTER;
                  }
                }
              }
              // fallthrough

            case SDLK_PERIOD:
              if (event.key.keysym.sym == SDLK_PERIOD) tmp_filter = CONTROL_FILTER;  // fallthrough
            case SDLK_n:
              if (event.key.keysym.sym == SDLK_n) tmp_filter = NO_FILTER;  // fallthrough
            case SDLK_b:
              if (event.key.keysym.sym == SDLK_b) tmp_filter = SYNC_FILTER;  // fallthrough
            case SDLK_y:
              if (event.key.keysym.sym == SDLK_y) tmp_filter = REDUCTION_FILTER;  // fallthrough
            case SDLK_k:
              if (event.key.keysym.sym == SDLK_k) tmp_filter = COLLECTIVE_FILTER;  // fallthrough
            case SDLK_f:
              if (event.key.keysym.sym == SDLK_f) tmp_filter = PUT_FILTER;  // fallthrough
            case SDLK_g:
              if (event.key.keysym.sym == SDLK_g) tmp_filter = GET_FILTER;  // fallthrough
            case SDLK_a:
              if (event.key.keysym.sym == SDLK_a) tmp_filter = ATOMIC_FILTER;  // fallthrough
            case SDLK_j:
              if (event.key.keysym.sym == SDLK_j) tmp_filter = JOB_FILTER;  // fallthrough
            case SDLK_u:
              if (event.key.keysym.sym == SDLK_u) tmp_filter = USER_FILTER;

              // Custom filter
              if ((control->alt) && (event.key.keysym.sym == SDLK_f)) {
                // Toggle filter for custom opcode
                scene->filter ^= CUSTOM_FILTER;
                if (scene->filter & CUSTOM_FILTER)
                  printf("\nCustom filter opcode: %s\n",
                         opcodeName(scene->last_opcode >> 8, scene->last_opcode & 0xff));
              }
              else if ((control->ctrl) && (!control->shift) && (event.key.keysym.sym == SDLK_f)) {
                // Toggle filter for custom module
                scene->filter ^= CUSTOM_MODULE_FILTER;
                if (scene->filter & CUSTOM_MODULE_FILTER) {
                  printf("\nCustom filter module: %ld\n", scene->last_opcode >> 8);
                }
              }
              else if (control->shift) {
                // Invert selected filter
                scene->filter &= ~CUSTOM_FILTER;
                scene->filter ^= tmp_filter;
              }
              else {
                scene->filter = tmp_filter;
              }

              // Control logic for drawing cases above (i.e. new filter values, mode change, etc.)
              if (tmp.filter != scene->filter) {
                control->redraw        = true;
                control->draw_overview = true;
                setTitle(scene, scene_data->title);
              }
              break;

            case SDLK_0:
              // Toggle filter for custom module (show module 0 which is the application module by
              // convention)
              scene->filter ^= CUSTOM_MODULE_FILTER;
              scene->last_opcode = 0;
              if (scene->filter & CUSTOM_MODULE_FILTER)
                printf("\nCustom filter module: %ld\n", scene->last_opcode >> 8);
              control->redraw        = true;
              control->draw_overview = true;
              break;

            case SDLK_SPACE:
              if (++scene->color_mode >= NUM_COLOR_MODES) { scene->color_mode = COLOR_0; }
              printLine("Multicolor mode %s (%d)", scene->color_mode ? "ON" : "OFF",
                        scene->color_mode);
              control->redraw        = true;
              control->draw_overview = true;
              break;

            case SDLK_m:
              scene->mode = (scene->mode & COMM_MODE) | ((scene->mode & MODE_MASK) + 1) % N_MODES;
              control->redraw        = true;
              control->draw_overview = true;
              setTitle(scene, scene_data->title);
              break;

            case SDLK_x:
              scene->mode ^= COMM_MODE;
              int32_t prev_height = scene->view_screen_height;
              resetHeights(scene);
              int32_t new_height = scene->view_screen_height;

              setTitle(scene, scene_data->title);
              control->redraw = true;
              if (prev_height != new_height) control->draw_overview = true;
              break;

            case SDLK_c:
              if (event.key.keysym.mod & (KMOD_LSHIFT | KMOD_RSHIFT))
                scene->color_map = (scene->color_map - 1 + N_CM) % N_CM;
              else
                scene->color_map = (scene->color_map + 1 + N_CM) % N_CM;
              switch (scene->color_map) {
                case CM_BW: printLine("Color mode = Black --> White"); break;
                case CM_WB: printLine("Color mode = White --> Black"); break;
                case CM_HEAT: printLine("Color mode = Heat"); break;
              }
              control->redraw        = true;
              control->draw_overview = true;
              break;

              // Compute analysis functions
            case SDLK_9:
            case SDLK_8:
            case SDLK_7:
            case SDLK_6:
            case SDLK_5:
            case SDLK_4:
              event_cnt = 0;
              // fallthrough
            case SDLK_1:
            case SDLK_2:
            case SDLK_3: {
              int func = event.key.keysym.sym - SDLK_0;
              scene->analysis_function =
                  (scene->analysis_function == func) ? (DEFAULT_FUNCTION) : func;
              control->redraw = true;
            } break;

            case SDLK_v:
              printf("\nVersion: %s\n", VIS_VERSION);
              fflush(stdout);
              break;

            default: break;
          }  // END KEYSTROKE SWITCH
        }
      }       // END SDL_KEYDOWN BLOCK
      break;  // BREAK SDL_KEYDOWN CASE
      default: break;
    }  // END EVENT SWITCH
    scene->comm_y_min = *p_ymin;
    scene->comm_y_max = *p_ymax;
    scene->y_min      = *p_ymin;
    scene->y_max      = *p_ymax;

  }  // END IF STATEMENT WITH SDL_WaitEvent()

  // Make sure parameters are valid before returning
  // boundParameters( scene );
  scene->point_size = MAX(1, MIN(scene->point_size, MAX_POINT_SIZE));
  scene->power      = MIN(1000.0, MAX(0.0001, scene->power));

  // Check if tmp (scene passed to this function) is the same as scene
  // going out with the redraw set to true. If so, don't redraw.

  if ((control->redraw) && (!control->resync) && (!resize) && (!control->draw_sample_summary) &&
      (!control->draw_overview)) {  // && (!control->snap_left) && (!control->snap_right)) {
    if (0 == memcmp(&tmp, scene, sizeof(scene_t))) { control->redraw = false; }
  }

  if ((control->redraw) && (!redo_undo) && (!resize)) {
    scene_data->curr_param_cnt++;
    scene_data->max_param_cnt = scene_data->curr_param_cnt;
    if ((STRAGGLER_FUNCTION == scene->analysis_function) && (event_cnt > 0)) {
      // Reset analysis function to default
      scene->analysis_function = DEFAULT_FUNCTION;
    }
    event_cnt++;
  }
}
