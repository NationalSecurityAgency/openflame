/**
 * @file vis_analysis.c
 * @brief Functions for analyzing profile data
 */

#include "vis_private.h"

// Analysis helper functions

static double
tukeysTest(scene_data_t *scene_data, int64_t op, int64_t min_pe, int64_t max_pe)
{
  int64_t k      = 5;
  int64_t npes   = max_pe - min_pe;
  int64_t q1     = npes / 4 + min_pe;
  int64_t q3     = (3 * npes) / 4 + min_pe;
  int64_t mid    = npes / 2 + min_pe;
  int64_t idx    = op;
  uint8_t module = op >> 8;
  uint8_t opcode = op & 0xff;
  double  median = scene_data->pe_data[idx][mid].data.time;
  double  Q1     = scene_data->pe_data[idx][q1].data.time;
  double  Q3     = scene_data->pe_data[idx][q3].data.time;

  if (Q1 == Q3) {
    Q1 -= MIN_TIME_STEP;
    Q3 += MIN_TIME_STEP;
  }

  double lower_bound = Q1 - k * (Q3 - Q1);
  double upper_bound = Q3 + k * (Q3 - Q1);
  // Require at least 15% variation to report
  lower_bound = MIN(lower_bound, median / 1.15);  // Q1 should be negative
  upper_bound = MAX(upper_bound, median * 1.15);  // Q3 should be positive

  for (int64_t i = min_pe; i < max_pe; ++i) {
    double  time = scene_data->pe_data[idx][i].data.time;
    int64_t pe   = scene_data->pe_data[idx][i].pe;
    if ((time < lower_bound) || (time > upper_bound)) {
      printLine("  %s %s time : %0.6lf on PE %ld (host %s, id %ld)\n",
                (time < lower_bound) ? "Low" : "High", opcodeName(module, opcode),
                time / TIME_RESOLUTION, scene_data->pe_map[pe], scene_data->node_map[pe].name,
                scene_data->node_map[pe].id);
    }
  }
  return lower_bound;
}

static int64_t
countUnits(scene_t *scene, scene_data_t *scene_data, const profile_t **data, int64_t start,
           int64_t end)
{
  int64_t s     = 0;
  int64_t units = 0;
  int64_t pe;
  bool    show_p2p     = ((scene->filter & (P2P_OTHER_FILTER | PUT_FILTER | GET_FILTER)) > 0);
  bool    show_atomics = ((scene->filter & (ATOMIC_FILTER)) > 0);

  for (pe = start; pe < end; ++pe) {
    if ((pe < 0) || (pe >= scene_data->npes)) continue;

    // Look back in time until we go out of bounds
    int64_t new_start = 0;
    int64_t new_stop  = scene_data->pe_nsamples[pe];

    new_start = searchBack(data[pe], scene_data->pe_nsamples[pe], scene->last_start, scene->x_min);

    for (s = new_start; s < new_stop; ++s) {
      double sample_stop = (double)data[pe][s].stop;

      // Stop looking through samples once we have stop times that are sufficiently beyond the edge
      // of our scene (in time)
      if (sample_stop > (scene->x_max + MAX_COMM_TIME)) { break; }

      double sample_start = (double)data[pe][s].start;
      if ((sample_start > scene->x_max) || (sample_stop < scene->x_min)) { continue; }

      module_t module = getModule(data[pe][s]);

      if (module == MPP_MODULE_ID) {
        // The following opcode classes only makes sense for mpp_util module
        opcode_t opcode = getOpcode(data[pe][s]);

        if (show_p2p) {
          if (((PROF_OP_BCAST == opcode) || IS_CLASS(module, opcode, PROF_OP_CLASS_P2P)) &&
              opcodeFilter(scene->filter, scene->last_opcode, module, opcode)) {
            units += data[pe][s].data;
          }
        }
        else if (show_atomics) {
          if (IS_CLASS(module, opcode, PROF_OP_CLASS_ATOMIC) &&
              opcodeFilter(scene->filter, scene->last_opcode, module, opcode) &&
              ((scene->filter & ATOMIC_FILTER) > 0)) {
            units += 1;
          }
        }
      }
    }
  }

  return units;
}

/**
 * Gather summary of samples in view by opcode for a particular PE.
 *
 * @param S           Op data pointer that should be filled in (one for each thread)
 * @param scene       The current scene
 * @param scene_data  Scene data
 * @param data        The profile data
 * @param pe          The PE to be summarized
 * @param filter      Custom opcode filter (usually set to scene->filter)
 *
 * @return Returns a structure of opcode summary data.
 */
static void
SummarizeSamplesInViewForPE(op_data_array_t *S, const scene_t *scene,
                            const scene_data_t *scene_data, const profile_t **data, int64_t pe,
                            uint64_t filter)
{
  int64_t s;
  int32_t height     = getViewHeight(scene, TIME_VIEW);
  int32_t y_offset   = getViewVerticalOffset(scene, TIME_VIEW);
  double  time_scale = scene->x_max - scene->x_min;
  double  pe_scale   = scene->y_max - scene->y_min;
  double  pix_per_pe = (double)height / pe_scale;

  memset(S->data, 0, sizeof(S->data));

  for (s = 0; s < scene_data->pe_nsamples[pe]; ++s) {
    profile_t sample       = data[pe][s];
    double    vspace       = 0;
    double    sample_stop  = (double)sample.stop;
    double    sample_start = (double)sample.start;
    module_t  module       = getModule(sample);
    opcode_t  opcode       = getOpcode(sample);
    uint32_t  index        = ((uint16_t)module << 8) | opcode;

    if (!opcodeFilter(filter, scene->last_opcode, module, opcode)) continue;

    uint32_t color;
    if (0 != getVerticalOffsetAndColor(scene, scene_data, sample, &vspace, &color)) continue;

    int64_t ymin  = y_offset + (int64_t)ceil(((double)(pe + vspace) - scene->y_min) * pix_per_pe);
    double  dxmin = (((sample_start - scene->x_min) / time_scale) * SCREEN_WIDTH);
    double  dxmax = (((sample_stop - scene->x_min) / time_scale) * SCREEN_WIDTH);

    if ((ymin >= y_offset) && (ymin <= (y_offset + height)) && (dxmin < SCREEN_WIDTH) &&
        (dxmax > 0)) {
      S->data[index].time += sample_stop - sample_start;
      S->data[index].cnt++;
      S->data[index].data += sample.data;
    }
  }
}

/**
 * Gather information for some subset of the PEs (looks at all samples).
 *
 * @param [out] summary    Populated summary data structure for each thread
 * @param [in] scene       The current scene
 * @param [in] scene_data  Scene data
 * @param [in] data        The profile data
 * @param [in] pe_bounds   The interval of PEs that the thread should summarize
 */
static void
SummarizeSamplesInView(summary_t *summary, const scene_t *scene, const scene_data_t *scene_data,
                       const profile_t **data, bounds_t pe_bounds)
{
  summary_scene_t summary_scene = { .x_min      = scene->x_min,
                                    .x_max      = scene->x_max,
                                    .y_min      = scene->y_min,
                                    .y_max      = scene->y_max,
                                    .filter     = scene->filter,
                                    .mode       = scene->mode,
                                    .color_mode = scene->color_mode };

  summary->summary_scene = summary_scene;

  op_data_array_t *op_data_scratch = calloc(1, sizeof(*op_data_scratch));
  if (0 != Loom_Reduce_Integer(NULL == op_data_scratch, LOOM_OP_ADD)) {
    printf("ERROR: Thread failed to allocate scratch\n");
    free(op_data_scratch);
    return;
  }

  for (int64_t s = 0; s < PROFILE_NUM_OPCODES; ++s) {
    // Doesn't have to be in order (could sort by most common)
    summary->op.data[s].opcode = s & 0xff;
    summary->op.data[s].module = s >> 8;
  }
  for (int64_t pe = pe_bounds.start; pe < pe_bounds.stop; ++pe) {
    SummarizeSamplesInViewForPE(op_data_scratch, scene, scene_data, data, pe, scene->filter);
    for (int64_t s = 0; s < PROFILE_NUM_OPCODES; ++s) {
      summary->op.data[s].time += op_data_scratch->data[s].time;
      summary->op.data[s].cnt += op_data_scratch->data[s].cnt;
      summary->op.data[s].data += op_data_scratch->data[s].data;
    }
  }
  free(op_data_scratch);
  Loom_Barrier();
}

#define SET_BIT(mask, idx) ((mask[(idx) / 64]) |= (1uL << ((idx)&0x3f)))
#define GET_BIT(mask, idx) (((mask[(idx) / 64]) >> ((idx)&0x3f)) & 1)

/**
 * Aggregate summary information.
 *
 * @param [out] agg_summary  Allocated summary data structure.
 * @param [in] summary   A summary_t struct with thread data to be aggregated.
 *    NOTE: All threads should come in with the same summary.summary_scene.
 */
static void
AggregateSummary(summary_t *agg_summary, summary_t *summary)
{
  agg_summary->summary_scene = summary->summary_scene;
  agg_summary->cnt           = 0;
  agg_summary->time          = 0;
  agg_summary->data          = 0;
  memset(agg_summary->op.data, 0, sizeof(agg_summary->op.data));

  // Check which opcodes need to be reduced by doing 64 opcodes in a single reduction (optimization
  // for multithreaded reductions)
  uint64_t *opcode_mask = calloc(sizeof(*opcode_mask), PROFILE_NUM_OPCODES / 64);
  if (NULL == opcode_mask) {
    fprintf(stderr, "Failed to allocate opcode_mask\n");
    return;
  }

  for (int m = 0; m < PROFILE_NUM_OPCODES; ++m) {
    if (summary->op.data[m].cnt) { SET_BIT(opcode_mask, m); }
  }
  Loom_Barrier();

  for (int m = 0; m < PROFILE_NUM_OPCODES / 64; ++m) {
    opcode_mask[m] = Loom_Reduce_Integer(opcode_mask[m], LOOM_OP_OR);
  }

  for (int i = 0; i < PROFILE_NUM_OPCODES; ++i) {
    // Check if this opcode was used before doing the reduction
    if (GET_BIT(opcode_mask, i)) {
      // NOTE: all threads should have same opcode
      if (loom_thread_id() == 0) {
        agg_summary->op.data[i].opcode = summary->op.data[i].opcode;
        agg_summary->op.data[i].module = summary->op.data[i].module;
      }
      agg_summary->op.data[i].time = Loom_Reduce_Floating(summary->op.data[i].time, LOOM_OP_ADD);
      agg_summary->op.data[i].cnt  = Loom_Reduce_Integer(summary->op.data[i].cnt, LOOM_OP_ADD);
      agg_summary->op.data[i].data = Loom_Reduce_Integer(summary->op.data[i].data, LOOM_OP_ADD);
      if (loom_thread_id() == 0) {
        agg_summary->cnt += agg_summary->op.data[i].cnt;
        agg_summary->time += agg_summary->op.data[i].time;
        agg_summary->data += agg_summary->op.data[i].data;
      }
    }
  }
  free(opcode_mask);
}

/**
 * @brief Check if summary scene has change. All threads should agree.
 *
 * @param scene
 * @param summary_scene
 * @return true
 * @return false
 */
static bool
HasSummarySceneChanged(const scene_t *scene, summary_scene_t summary_scene)
{
  bool ret = hasSummarySceneChanged(scene, summary_scene) ? 1 : 0;
  Loom_Reduce_Integer((uint64_t)ret, LOOM_OP_MAX);
  return ret;
}

#define MS_SORTTYPE    op_pe_data_t
#define MS_SORTKEY     data.time
#define MS_SORTKEYTYPE double
#include "multisort.h"
#undef MS_SORTKEYTYPE

static void
RecomputeStraggler(const scene_t *scene, scene_data_t *scene_data, const profile_t **data)
{
  int64_t  min_pe    = MAX(0L, ceil(scene->y_min));
  int64_t  max_pe    = MIN(scene_data->npes, floor(scene->y_max));
  bounds_t pe_bounds = getLoomBounds(min_pe, max_pe);

  if (HasSummarySceneChanged(scene, scene_data->straggler_scene)) {
    for (int64_t i = 0; i < PROFILE_NUM_OPCODES; ++i) {
      scene_data->opcode_present[i] = false;
    }

    summary_scene_t summary_scene = { .x_min      = scene->x_min,
                                      .x_max      = scene->x_max,
                                      .y_min      = scene->y_min,
                                      .y_max      = scene->y_max,
                                      .filter     = scene->filter,
                                      .mode       = scene->mode,
                                      .color_mode = scene->color_mode };
    // Save the scene used when computing the straggler stats
    Loom_Barrier();
    scene_data->straggler_scene = summary_scene;
    Loom_Barrier();

    op_data_array_t *op_data_scratch = calloc(1, sizeof(*op_data_scratch));
    if (0 != Loom_Reduce_Integer(NULL == op_data_scratch, LOOM_OP_ADD)) {
      printf("ERROR: Thread failed to allocate scratch\n");
      free(op_data_scratch);
      return;
    }

    for (int64_t pe = pe_bounds.start; pe < pe_bounds.stop; ++pe) {
      SummarizeSamplesInViewForPE(op_data_scratch, scene, scene_data, data, pe, scene->filter);
      for (int64_t s = scene_data->limits->min_opcode; s < scene_data->limits->max_opcode + 1;
           ++s) {
        if (op_data_scratch->data[s].cnt > 0) {
          scene_data->opcode_present[s]   = true;
          scene_data->pe_data[s][pe].pe   = pe;
          scene_data->pe_data[s][pe].data = op_data_scratch->data[s];
        }
      }
    }
    free(op_data_scratch);
  }
  Loom_Barrier();
}

void
RecomputeSummary(const scene_t *scene, scene_data_t *scene_data, const profile_t **data)
{
  int64_t  min_pe    = MAX(0L, floor(scene->y_min));
  int64_t  max_pe    = MIN(scene_data->npes, ceil(scene->y_max));
  bounds_t pe_bounds = getLoomBounds(min_pe, max_pe);

  if (HasSummarySceneChanged(scene, scene_data->summary.summary_scene)) {
    // Should be recomputing this only when view is redrawn
    summary_t *summary = calloc(1, sizeof(*summary));
    if (NULL == summary) {
      fprintf(stderr, "ERROR: Failed to allocate summary");
      exit(1);
    }
    SummarizeSamplesInView(summary, scene, scene_data, data, pe_bounds);  // Updates summary scene
    AggregateSummary(&scene_data->summary, summary);
    scene_data->summary.window_time = (MIN(scene_data->limits->max_time, scene->x_max) -
                                       MAX(scene_data->limits->min_time, scene->x_min));
    scene_data->summary.npes        = max_pe - min_pe;

    // Assume processes are in order by node
    int64_t node_count    = 1;
    char   *hostname_prev = scene_data->node_map[min_pe].name;
    for (int64_t pe = min_pe + 1; pe < max_pe; ++pe) {
      char *hostname_curr = scene_data->node_map[pe].name;
      if (0 != strcmp(hostname_curr, hostname_prev)) { node_count++; }
      hostname_prev = hostname_curr;
    }
    scene_data->summary.num_hosts = node_count;
    free(summary);
  }
}

// Analysis API

void
setAnalysisText(char *text, size_t max_text_len, const scene_t *scene,
                const scene_data_t *scene_data)
{
  // Protect the bounds for accessing pe_map[]
  int64_t min_pe = MIN(scene_data->npes, MAX(0L, (int64_t)floor(scene->y_min)));
  int64_t max_pe = MIN(scene_data->npes, MAX(0L, (int64_t)ceil(scene->y_max)));

  if (((int64_t)ceil(scene->y_max) - 1 < 0) ||
      ((int64_t)floor(scene->y_min) > scene_data->npes - 1)) {
    snprintf(text, max_text_len, "No PEs in view");
    return;
  }

  switch (scene->analysis_function) {
    case BANDWIDTH_FUNCTION: {
      // Prefer P2P over atomics
      bool show_p2p     = ((scene->filter & (P2P_OTHER_FILTER | PUT_FILTER | GET_FILTER)) > 0);
      bool show_atomics = ((scene->filter & (ATOMIC_FILTER)) > 0);
      if (show_p2p || show_atomics) {
        char  *unitstr = show_p2p ? "GB" : "atomics";
        char  *op      = show_p2p ? "Bandwidth:" : "Atomic rate:";
        double scale   = show_p2p ? 1.0e9 : 1.0;
        snprintf(text, max_text_len,
                 "%s %.4lf %s/sec over %.4lf sec across %ld PEs (PE %ld to PE %ld)", op,
                 (double)scene_data->analysis_value * TIME_RESOLUTION / scale, unitstr,
                 (scene->x_max - scene->x_min) / TIME_RESOLUTION, max_pe - min_pe,
                 scene_data->pe_map[min_pe], max_pe - 1 >= 0 ? scene_data->pe_map[max_pe - 1] : -1);
      }
      else {
        snprintf(text, max_text_len, "No P2P or Atomic samples displayed");
      }
    } break;
    case SAMPLE_CNT_FUNCTION: {
      char *op = "Sample count:";
      snprintf(text, max_text_len, "%s %.0lf samples across %ld PEs (PE %ld to PE %ld)", op,
               scene_data->analysis_value, max_pe - min_pe, scene_data->pe_map[min_pe],
               max_pe - 1 >= 0 ? scene_data->pe_map[max_pe - 1] : -1);
    } break;
    case AVG_MSG_FUNCTION: {
      char *op = "Average message size:";
      snprintf(text, max_text_len, "%s %.0lf bytes across %ld PEs (PE %ld to PE %ld)", op,
               scene_data->analysis_value, max_pe - min_pe, scene_data->pe_map[min_pe],
               max_pe - 1 >= 0 ? scene_data->pe_map[max_pe - 1] : -1);
    } break;
    case STRAGGLER_FUNCTION: {
      char   *op = "Straggler:";
      int64_t pe = (int64_t)scene_data->analysis_value;
      if (pe < 0) { snprintf(text, max_text_len, "No significant stragglers found\n"); }
      else {
        int64_t     mapped_pe = (int64_t)scene_data->pe_map[pe];
        const char *name      = scene_data->node_map[pe].name;
        snprintf(text, max_text_len, "%s PE %ld (host %s, id %ld)", op, mapped_pe, name,
                 scene_data->node_map[pe].id);
      }
    } break;

    default:
      snprintf(text, max_text_len, "PEs %ld : %ld, [%.5lf : %.5lf] (%g sec)",
               scene_data->pe_map[min_pe], scene_data->pe_map[max_pe - 1],
               scene->x_min / TIME_RESOLUTION, scene->x_max / TIME_RESOLUTION,
               (scene->x_max - scene->x_min) / TIME_RESOLUTION);
      break;
  }
}

/**
 * A function that is called to compute analysis functions on the data
 *
 * @param [in,out] scene       Current scene (may be updated to zoom to PE window)
 * @param [in,out] scene_data  Data computed for current scene
 * @param [in] data            Profile data
 *
 * @return Returns a value based on the analysis function. NOTE: All threads should return the
 * same value.
 */
void
Analyze(scene_t *scene, scene_data_t *scene_data, const profile_t **data)
{
  double ret = 0.0;
  switch (scene->analysis_function) {
    // analysis_function is associated with a keystroke
    case BANDWIDTH_FUNCTION: {
      int64_t  min_pe    = MAX(0L, floor(scene->y_min));
      int64_t  max_pe    = MIN(scene_data->npes, ceil(scene->y_max));
      bounds_t pe_bounds = getLoomBounds(min_pe, max_pe);
      int64_t  bandwidth = countUnits(scene, scene_data, data, pe_bounds.start, pe_bounds.stop);
      int64_t  global_bandwidth = Loom_Reduce_Integer(bandwidth, LOOM_OP_ADD);
      if (loom_thread_id() == 0) { ret = (double)global_bandwidth / (scene->x_max - scene->x_min); }
      Loom_Broadcast(0.0, sizeof(double), (void *)(&ret));
    } break;
    case SAMPLE_CNT_FUNCTION: {
      RecomputeSummary(scene, scene_data, data);
      ret = (double)scene_data->summary.cnt;
    } break;
    case AVG_MSG_FUNCTION: {
      RecomputeSummary(scene, scene_data, data);
      int64_t byte_cnt   = 0;
      int64_t sample_cnt = 0;
      int64_t i;
      // NOTE: if PROFILE_NUM_OPCODES changes, this could be bad, but other
      // instances of PROFILE_NUM_OPCODES could be problematic as well...
      for (i = 0; i < PROFILE_NUM_OPCODES; ++i) {
        if (PROF_OP_CLASS(scene_data->summary.op.data[i].module,
                          scene_data->summary.op.data[i].opcode) == PROF_OP_CLASS_P2P) {
          byte_cnt += scene_data->summary.op.data[i].data;
          sample_cnt += scene_data->summary.op.data[i].cnt;
        }
      }
      ret = (double)byte_cnt / (MAX(1, (double)sample_cnt));
    } break;
    case STRAGGLER_FUNCTION: {
      ret = -1.0;  // -1 means no straggler
      RecomputeStraggler(scene, scene_data, data);

      // Switched ceil and floor for min/max_pe on this function to make sure that edge PEs don't
      // cut out barriers off the screen
      int64_t min_pe = MAX(0L, ceil(scene->y_min));
      int64_t max_pe = MIN(scene_data->npes, floor(scene->y_max));
      int64_t npes   = max_pe - min_pe;
      int64_t median = min_pe + npes / 2;
      int64_t zoomed = -1;
      if (0 == loom_thread_id()) {
        printLine("Analyzing %ld PEs (%ld to %ld inclusive)\n", npes, scene_data->pe_map[min_pe],
                  scene_data->pe_map[max_pe - 1]);
      }
      for (int op = 0; op < PROFILE_NUM_OPCODES; ++op) {
        if (!scene_data->opcode_present[op]) { continue; }

        uint8_t module = op >> 8;
        uint8_t opcode = op & 0xff;

        if (0 == loom_thread_id()) {
          ms_sort_op_pe_data_t(scene_data->pe_data[op] + min_pe, max_pe - min_pe, 0);
        }
        Loom_Barrier();

        // NOTE: All threads here so we can compute the same return value.
        op_pe_data_t min_pe_data = scene_data->pe_data[op][min_pe];
        op_pe_data_t max_pe_data = scene_data->pe_data[op][max_pe - 1];
        op_pe_data_t med_pe_data = scene_data->pe_data[op][median];

        double lower_bound = 0;
        if (0 == loom_thread_id()) {
          printLine("%s:\n", opcodeName(module, opcode));
          printLine(
              "  Min %0.6lf sec (PE %ld)\n  Med %0.6lf sec (PE %ld)\n  Max %0.6lf sec (PE "
              "%ld)\n",
              min_pe_data.data.time / TIME_RESOLUTION, scene_data->pe_map[min_pe_data.pe],
              med_pe_data.data.time / TIME_RESOLUTION, scene_data->pe_map[med_pe_data.pe],
              max_pe_data.data.time / TIME_RESOLUTION, scene_data->pe_map[max_pe_data.pe]);

          lower_bound = tukeysTest(scene_data, op, min_pe, max_pe);
        }

        if (op == PROF_OP_BARRIER) {
          lower_bound = Loom_Reduce_Floating(lower_bound, LOOM_OP_ADD);
          if (min_pe_data.data.time < lower_bound) {
            // Abnormally low barrier time
            zoomed       = scene_data->pe_map[min_pe_data.pe];
            scene->y_min = MAX(0, min_pe_data.pe - 8);
            scene->y_max = MIN(scene_data->npes, min_pe_data.pe + 9);
            ret          = (double)min_pe_data.pe;
          }
        }
      }
      if ((0 <= zoomed) && (0 == loom_thread_id())) {
        printLine("\nZoomed vertically to straggler PE %ld; use ctrl-z (undo) to go back\n",
                  zoomed);
      }
    } break;
    default: break;
  }

  scene_data->analysis_value = ret;
}
