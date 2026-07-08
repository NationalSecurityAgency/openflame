/**
 * @mainpage vpvis
 *
 * An application for interactive visualization of trace files
 * produced by the vprof library.
 *
 * vpvis is the application which loads trace data and opens the
 * visualizer. It is possible to write other applications to load data
 * and launch the visualizer. See \ref vis.h for details of the public
 * interface for the visualizer core.
 *
 * @file   vpvis.c
 * @brief  Command line tool for loading data and launching visualizer.
 */

#include <argp.h>
#include <stdlib.h>
#include "vis.h"

const char *argp_program_version = VIS_VERSION;
static char doc_args[]           = "data_directory [data_directory...]";
static char doc[]                = "A visualization tool for vprof trace data";

static struct argp_option option_list[] = {
  { "npes", 'n', "INTEGER", 0, "Number of PE files to load per data directory (default: all files)",
    0 },
  { "pe-stride", 'k', "INTEGER", 0, "Stride when loading PE files (default: 1)", 0 },
  { "sample-limit", 'm', "INTEGER", 0, "Max samples to load per PE (default: all samples)", 0 },
  { "sample-offset", 's', "INTEGER", 0,
    "Number of samples to skip (or starting sample index) for each PE (default: 0)", 0 },
  { "nthreads", 't', "INTEGER", 0, "Number of threads (default: number of cores)", 0 },
  { "height", 'H', "INTEGER", 0, "Window height (default: 1080)", 0 },
  { "width", 'W', "INTEGER", 0, "Window width (default: 1920)", 0 },
  { "input-params", 'i', "PATH", 0, "Load scene from parameter input parameter file", 0 },
  { "output-params", 'o', "PATH", 0,
    "Base path of parameter file to save scene (use 'Shift W' to save scene)", 0 },
  { "byte-swap", 'b', NULL, 0,
    "Byte swap the elements of the data structures (use for dealing with different endianness)",
    0 },
  { "summary-only", 'S', NULL, 0, "Print summary data for each opcode and exit", 0 },
  { "doc", 'd', NULL, 0, "Print documentation of keystroke and mouse actions", 0 },
  { "no-interpolation", 'x', NULL, 0,
    "Turn off interpolation of time that accounts for variation in the PE clocks ", 0 },
  { 0 }
};

static error_t
parser(int key, char *value, struct argp_state *state)
{
  option_t *option = (option_t *)state->input;

  switch (key) {
    case 'n': option->nfiles = strtoll(value, NULL, 0); break;
    case 'k': option->pe_stride = strtoll(value, NULL, 0); break;
    case 'm': option->sample_limit = strtoll(value, NULL, 0); break;
    case 's': option->sample_offset = strtoll(value, NULL, 0); break;
    case 't': option->nthreads = strtoll(value, NULL, 0); break;
    case 'H': option->height = strtoll(value, NULL, 0); break;
    case 'W': option->width = strtoll(value, NULL, 0); break;
    case 'i': option->in_param = value; break;
    case 'o': option->out_param = value; break;
    case 'x': option->interpolate = false; break;
    case 'b': option->swap_bytes = true; break;
    case 'S': option->summary_only = true; break;
    case 'd': visHelp(); break;

    case ARGP_KEY_INIT:
      option->data_dirs   = NULL;
      option->n_data_dirs = 0;
      break;
    case ARGP_KEY_ARG:
      option->data_dirs = realloc(option->data_dirs, (option->n_data_dirs + 1) * sizeof(char *));
      option->data_dirs[option->n_data_dirs++] = value;
      break;
    case ARGP_KEY_END:
      if (option->n_data_dirs < 1) { argp_usage(state); }
      break;
    case ARGP_KEY_NO_ARGS: break;
    case ARGP_KEY_SUCCESS: break;
    case ARGP_KEY_FINI: break;
    default: return ARGP_ERR_UNKNOWN;
  }

  return 0;
}

int
main(int argc, char **argv)
{
  setenv("ARGP_HELP_FMT", "long-opt-col=7,opt-doc-col=34,rmargin=112", 0);
  option_t option = { .nfiles      = -1,
                      .pe_stride   = 1,
                      .interpolate = true,
                      .swap_bytes  = false,
                      .data_dirs   = NULL,
                      .in_param    = NULL,
                      .out_param   = NULL };

  struct argp argp = { .options = option_list, .parser = parser, .args_doc = doc_args, .doc = doc };

  argp_parse(&argp, argc, argv, 0, 0, &option);

  vis(&option);

  return 0;
}
