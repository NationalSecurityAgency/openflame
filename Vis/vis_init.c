/**
 * @file vis_init.c
 * @brief Initialization and destruction functions
 */

#include "vis_private.h"

// Initializers

void
initScreen(char *title)
{
  SDL_Init(SDL_INIT_VIDEO);
  SDL_WM_SetCaption(title, NULL);
  atexit(SDL_Quit);
  screen = SDL_SetVideoMode(SCREEN_WIDTH, SCREEN_HEIGHT, 32, SDL_SWSURFACE | SDL_RESIZABLE);
  if (NULL == screen) {
    fprintf(stderr, "ERROR: Failed to create SDL screen in %s (%s)\n", __func__, SDL_GetError());
    exit(1);
  }
  pnt = screen->pixels;
  SDL_EnableKeyRepeat(SDL_DEFAULT_REPEAT_DELAY, SDL_DEFAULT_REPEAT_INTERVAL);
  if (SDL_MUSTLOCK(screen)) SDL_LockSurface(screen);
}

int64_t
initScene(scene_t *scene, scene_data_t *scene_data, int64_t npes, limits_t *limits,
          char *parameter_file_in)
{
  int64_t retval = SUCCESS;
  scene_t tmp;

  if (NULL != parameter_file_in) {
    if (SUCCESS == readParameters(parameter_file_in, &tmp)) {
      memcpy(scene, &tmp, sizeof(scene_t));
      printf("\nLoaded parameters:");
      printScene(scene);
    }
    else {
      fprintf(stderr, "WARNING: Failed to read parameters from file \"%s\"\n", parameter_file_in);
      initScene(scene, scene_data, npes, limits, NULL);
    }
    int32_t sc_h = MAX(MIN_TOTAL_SCREEN_HEIGHT,
                       getViewVerticalOffset(scene, OVER_VIEW) + scene->view_screen_height);
    if (sc_h > 1200)
      resetHeights(scene);
    else
      SCREEN_HEIGHT = sc_h;

    // Screen width is not saved in scene (set to default)
    screen = SDL_SetVideoMode(MAX(MIN_SCREEN_WIDTH, SCREEN_WIDTH),
                              MAX(MIN_TOTAL_SCREEN_HEIGHT, SCREEN_HEIGHT), 32,
                              SDL_SWSURFACE | SDL_RESIZABLE);
    pnt    = screen->pixels;
  }
  else  // Defaults if no parameter file is loaded...
  {
    scene->point_size = DEFAULT_POINT_SIZE;
    scene->mode       = OPCODE_MODE;
    scene->line_mode  = LINE_MODE;
    scene->color_map  = CM_HEAT;
    scene->color_mode = COLOR_1;
    // Use COLOR_0 if we detect that mpp_util module was used
    for (int i = 0; i < VPROF_NUM_OPCODES; ++i) {
      if (limits->opcode_present[MPP_MODULE_ID * VPROF_NUM_OPCODES + i]) {
        scene->color_mode = COLOR_0;
        break;
      }
    }

    scene->filter            = NO_FILTER;
    scene->last_opcode       = -1;
    scene->marker_left       = 0.0;
    scene->marker_right      = limits->max_time;
    scene->old_marker_left   = -1;
    scene->old_marker_right  = -1;
    scene->marker_top        = 0.0;
    scene->marker_bottom     = npes;
    scene->old_marker_top    = -1;
    scene->old_marker_bottom = -1;
    scene->old_bound_left    = -1;
    scene->old_bound_right   = -1;
    scene->old_bound_top     = -1;
    scene->old_bound_bottom  = -1;
    scene->decimate          = true;
    scene->quick             = false;
    scene->analysis_function = DEFAULT_FUNCTION;
    scene->show_status       = true;
    scene->show_threads      = limits->max_tid ? true : false;
    scene->power             = POWER_DEFAULT;
    scene->x_min             = limits->min_time;
    scene->x_max             = limits->max_time;
    scene->y_min             = 0.0;
    scene->y_max             = npes;
    scene->comm_x_min        = 0.0;
    scene->comm_x_max        = limits->max_pe + 1;
    scene->comm_y_min        = 0.0;
    scene->comm_y_max        = npes;
    scene->last_start        = 0;
    // Set view height to starting size
    resetHeights(scene);
  }
  return retval;
}

int64_t
initControl(control_t *control)
{
  int64_t retval               = SUCCESS;
  point_t zero                 = { .x = 0, .y = 0 };
  control->redraw              = true;
  control->resync              = false;
  control->prompt              = false;
  control->shift               = false;
  control->ctrl                = false;
  control->done                = false;
  control->print_entries       = false;
  control->print_summary       = false;
  control->draw_overview       = true;
  control->draw_markers        = true;
  control->draw_sample_summary = false;
  control->dragging            = false;
  control->resize_overview     = false;
  control->mouse_down          = zero;
  control->mouse_now           = zero;
  control->mouse_last          = zero;
  control->sync_point          = SYNC_LAST_STARTUP;
  control->selected_view       = TIME_VIEW;
  return retval;
}

int64_t
initSceneData(scene_data_t *scene_data, int64_t npes, limits_t *limits, node_t *node_map,
              int64_t *pe_map, int64_t *pe_nsamples, char *title, char *param_in, char *param_out)
{
  // NOTE: scene_data->pe_data should be an array of NULL when calling initSceneData()

  int64_t retval             = SUCCESS;
  comm_t  comm0              = { .x_min = 0.0, .x_max = 0.0, .filter = NO_FILTER };
  scene_data->last_comm_data = comm0;
  scene_data->npes           = npes;
  scene_data->limits         = malloc(sizeof(*limits));

  if (NULL == scene_data->limits) {
    fprintf(stderr, "ERROR: Failed to allocate limits\n");
    exit(1);
  }

  memcpy(scene_data->limits, limits, sizeof(*limits));

  size_t module_offset = (MPP_MODULE_ID << 4);
  scene_data->limits->min_p2p =
      MAX(0, MIN((uint64_t)scene_data->limits->min_data[module_offset + PROF_OP_CLASS_P2P],
                 scene_data->limits->min_data[module_offset + PROF_OP_CLASS_P2P] * 0.90909));
  scene_data->limits->max_p2p =
      MAX(scene_data->limits->max_data[module_offset + PROF_OP_CLASS_P2P] + 1,
          scene_data->limits->max_data[module_offset + PROF_OP_CLASS_P2P] * 1.1);

  // Check limits for safety
  if (scene_data->limits->min_p2p >= scene_data->limits->max_p2p) scene_data->limits->min_p2p = 0;
  if (scene_data->limits->min_opcode == scene_data->limits->max_opcode)
    scene_data->limits->max_opcode += 1;

  summary_t summary           = { .summary_scene = { .filter = NO_FILTER } };
  scene_data->summary         = summary;
  scene_data->straggler_scene = summary.summary_scene;

  size_t comm_items     = scene_data->npes * (scene_data->limits->max_pe + 1);
  size_t comm_item_size = sizeof(*scene_data->comm_data);
  size_t comm_size      = comm_items * comm_item_size;
  scene_data->comm_data = (float *)calloc(comm_items, comm_item_size);

  if (scene_data->comm_data == NULL) {
    fprintf(stderr, "WARNING: Failed to allocate comm_data in %s; max PE index is %ld\n", __func__,
            scene_data->limits->max_pe);
    retval = ALLOC_FAILED;
  }
  else {
    printf("Allocated %0.4lf GiB for communication map\n", (double)comm_size / (1 << 30));
  }

  for (int64_t i = scene_data->limits->min_opcode; i < scene_data->limits->max_opcode + 1; ++i) {
    scene_data->pe_data[i] = (op_pe_data_t *)calloc(scene_data->npes, sizeof(op_pe_data_t));
    if (NULL == scene_data->pe_data[i]) {
      printLine("ERROR: Failed to allocate PE data for analysis\n");
      exit(1);
    }
  }

  scene_data->node_map           = node_map;
  scene_data->pe_map             = pe_map;
  scene_data->pe_nsamples        = pe_nsamples;
  scene_data->title              = title;
  scene_data->parameter_file_in  = param_in;
  scene_data->parameter_file_out = param_out;

  scene_data->scene_history = (scene_t *)malloc(sizeof(scene_t) * MAX_SCENE_HISTORY_DEPTH);
  if (scene_data->scene_history == NULL) {
    fprintf(stderr, "ERROR: Failed to allocate scene_history in %s\n", __func__);
    exit(1);
  }

  scene_data->min_param_cnt  = 0;
  scene_data->max_param_cnt  = 0;
  scene_data->curr_param_cnt = 0;
  scene_data->sample_heaps   = NULL;  // Initialize separately with InitHeaps()
  return retval;
}

void
InitHeaps(sample_heap_t **sample_heaps, const profile_t **data, const int64_t *pe_nsamples,
          int64_t npes)
{
  bounds_t bounds = getLoomBounds(0, npes);

  int64_t heap_capacity =
      MAX(1, MIN(MAX_HEAP_ITEMS_PER_PE, MAX_HEAP_SIZE / (sizeof(sample_heap_t) * npes)));
  int64_t i, j;
  int64_t threshold = 0;  // Worst score is 0 length sample
  // Allocate space for items
  for (i = bounds.start; i < bounds.stop; ++i) {
    // sample_heaps[i] = sample_heap_init( heap_capacity );
    sample_heap_create(&sample_heaps[i], heap_capacity, NULL);

    for (j = 0; j < pe_nsamples[i]; ++j) {
      profile_t sample   = data[i][j];
      int64_t   duration = sample.stop - sample.start;

      // Have a better sample to insert
      if (threshold < duration) {
        profile_t *out = sample_heap_insert(sample_heaps[i], sample);
        threshold      = out->stop - out->start;
      }
    }

    sample_heap_sort(sample_heaps[i]);
    // printHeap(sample_heaps[i]);
  }
}

// Destroyers

void
destroySceneData(scene_data_t *scene_data)
{
  free(scene_data->limits);
  free(scene_data->comm_data);
  free(scene_data->scene_history);
  for (int64_t s = 0; s < PROFILE_NUM_OPCODES; ++s) {
    free(scene_data->pe_data[s]);
  }

  int64_t i;
  if (NULL != scene_data->sample_heaps) {
    for (i = 0; i < scene_data->npes; ++i) {
      sample_heap_destroy(scene_data->sample_heaps[i], NULL);
    }
    free(scene_data->sample_heaps);
  }
}
