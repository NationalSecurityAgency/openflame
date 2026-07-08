/**
 * @file vis_util.c
 * @brief Utility functions
 */

#include <errno.h>
#include <limits.h>
#include "vis_private.h"

/**
 * Split the interval [start, stop) evenly among loom_warp_size() threads.
 *
 * @param start   First value of interval to split into loom_warp_size() segments.
 * @param stop    End of half-open interval to split into loom_warp_size() segments.
 *
 * @return bounds The bounds_t struct represents the interval that
 *                 this thread should work on
 */
bounds_t
getLoomBounds(int64_t start, int64_t stop)
{
  int64_t  n      = stop - start;
  int64_t  id     = loom_thread_id();
  int64_t  ws     = (int64_t)loom_warp_size();
  int64_t  each   = n / ws;
  int64_t  nextra = n - each * ws;
  int64_t  min    = MAX(0, (id * each) + MAX(0, nextra - (ws - id)));
  int64_t  max    = min + each + (id >= (ws - nextra) ? 1 : 0);
  bounds_t bounds;
  bounds.start = min + start;
  bounds.stop  = max + start;
  return bounds;
}

/**
 * Parse the PE number from the name of a file.
 *
 * We are assuming that the filename has been created like this:
 *  sprintf( fname, "%d.%s.gz", pe_num, hostname );
 * and we want to extract the PE number.
 *
 * @param basename  Name of the file
 *
 * @return Returns the PE number of the filename or -1 if no PE number if found.
 */
int64_t
parsePE(char *basename)
{
  // Parse PE number from file name ( <id>.<nodename>.gz )
  char *endptr = NULL;
  errno        = 0;
  int64_t id   = strtoll(basename, &endptr, 10);

  if (((errno == ERANGE) && (id == LLONG_MAX || id == LLONG_MIN)) || (errno != 0 && id == 0)) {
    fprintf(stderr, "ERROR: strtoll failed for %s (%s)\n", basename, strerror(errno));
    exit(1);
  }

  if (endptr == basename) {
    // Nothing parsed
    return -1;
  }

  if (*endptr != '.') {
    // Not necessarily an error...
    fprintf(stderr, "WARNING: Number not followed with a '.' in %s\n", basename);
  }

  return id;
}

int64_t
searchBack(const profile_t *pe_data, int64_t nsamples, int64_t last_start, double x_min)
{
  int64_t s = 0;
  for (s = MIN(nsamples - 1, last_start); s >= 0; --s) {
    double sample_stop = (double)pe_data[s].stop;
    // NOTE: Assume samples are sorted by start time
    if (sample_stop < x_min) return s;
  }
  return 0;
}

int64_t
getMappedPEUnderMouse(const control_t *control, const scene_data_t *scene_data)
{
  int64_t pe = (int64_t)control->mouse_y_min;
  if ((pe < 0) || (pe >= scene_data->npes)) {
    printLine("Not a valid PE");
    return -1;
  }
  return scene_data->pe_map[pe];
}

sample_data_t
getSampleUnderMouse(const control_t *control, scene_t *scene, const scene_data_t *scene_data,
                    const profile_t **data)
{
  int64_t       filter      = scene->filter;
  int64_t       s           = 0;
  sample_data_t sample_data = { .sample = { 0 } };

  double pe_scale       = scene->y_max - scene->y_min;
  double pix_per_pe     = getViewHeight(scene, TIME_VIEW) / pe_scale;
  double time_scale     = scene->x_max - scene->x_min;
  double time_tolerance = 2 * time_scale / (double)SCREEN_WIDTH;

  int64_t max_pe = (int64_t)control->mouse_y_min;
  // printf("points %ld, pix_per_pe %lf, PEs per point %lf\n", scene->point_size, pix_per_pe,
  // scene->point_size / pix_per_pe);
  int64_t pes_per_point = ceil((double)scene->point_size / pix_per_pe);
  int64_t min_pe        = MAX(0, max_pe - (int64_t)pes_per_point);

  for (int64_t pe = max_pe; pe >= min_pe; --pe) {
    if ((pe < 0) || (pe >= scene_data->npes)) { continue; }

    double   vspace = 0;
    uint32_t color  = 0;

    // Get color and vertical spacing of sample
    if (0 != getVerticalOffsetAndColor(scene, scene_data, sample_data.sample, &vspace, &color)) {
      printf("RETURNING FROM PE %ld\n", pe);
      return sample_data;
    }
    double target_ymin = control->mouse_y_min;

    for (s = 0; s < scene_data->pe_nsamples[pe]; ++s) {
      profile_t tmp = data[pe][s];

      double sample_start =
          (scene->line_mode == STOP_POINT_MODE) ? (double)tmp.stop : (double)tmp.start;
      double sample_stop =
          (scene->line_mode == START_POINT_MODE) ? (double)tmp.start : (double)tmp.stop;

      // NOTE: Time tolerance should be bigger as point size gets larger, but points grow to the
      // left (so tolerance is only adjusted to the left)
      if ((sample_stop >= control->mouse_x_min - time_tolerance) &&
          (sample_start <= control->mouse_x_max + time_tolerance * scene->point_size / 2)) {
        if (0 != getVerticalOffsetAndColor(scene, scene_data, tmp, &vspace, &color)) continue;
        double ymin = pe + vspace - 2 / pix_per_pe;
        double ymax = (double)MAX(ymin + 4 / pix_per_pe,
                                  ymin + (scene->point_size / pix_per_pe) + 4 / pix_per_pe);

        if ((ymax > target_ymin) && (ymin < target_ymin)) {
          uint8_t module = getModule(tmp);
          uint8_t opcode = getOpcode(tmp);
          // Apply the filter...
          if (!opcodeFilter(filter, scene->last_opcode, module, opcode)) continue;

          const char *name = moduleName(module);
          if (name) { printLine("Set filter opcode: %s::%s", name, opcodeName(module, opcode)); }
          else {
            printLine("Set filter opcode: %d::%s", module, opcodeName(module, opcode));
          }
          int64_t mapped_pe = getMappedPEUnderMouse(control, scene_data);
          if (mapped_pe < 0) continue;
          sample_data.pe     = mapped_pe;
          sample_data.sample = data[pe][s];

          scene->last_opcode = ((int64_t)module << 8) | opcode;
          return sample_data;
        }
      }
    }
  }
  return sample_data;
}