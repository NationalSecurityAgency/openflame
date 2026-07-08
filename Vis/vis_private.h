#pragma once
#include <SDL/SDL.h>
#include <bitops.h>
#include <libgen.h>
#include <loom.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include "vis.h"
#include "vprof_module.h"

extern SDL_Surface  *screen;
extern unsigned int *pnt;
extern int32_t       SCREEN_WIDTH;
extern int32_t       SCREEN_HEIGHT;
extern bool          swap_bytes;

#define SUCCESS         0
#define TIME_RESOLUTION 1.0e9

// Only supporting up to 4096 threads to limit data structure size
#define THREAD_ID_MASK 0xfff
#define MAX_THREAD_ID  0xfff

#define IS_CLASS(MODULE, OPCODE, CLASS) (PROF_OP_CLASS(MODULE, OPCODE) == (CLASS))
#define MAX_FILENAME_LEN                256
#define MAX_NODE_NAME_LEN               64
#define ALLOCATE_CHUNK                  128

#define MIN(A, B) (((A) <= (B)) ? (A) : (B))
#define MAX(A, B) (((A) > (B)) ? (A) : (B))

#define THREAD_MASK_WORDS    ((MAX_THREAD_ID + 63) / 64)
#define SET_ID_BIT(mask, id) ((mask[(id) / 64]) |= (1uL << ((id)&0x3f)))

#define point(x, y) pnt[(x) + (y)*SCREEN_WIDTH]
#define PIXEL_SCALE ((SCREEN_HEIGHT >= 1080) ? 2 : 1)

#define MAX_HEAP_SIZE         (1 << 24)
#define MAX_HEAP_ITEMS_PER_PE 4096
#define HEAP_NAME             sample
#define sample_HEAP_ENTRY     profile_t
#define sample_HEAP_INIT \
  (profile_t) { .start = 0, .stop = -1 }
#define sample_HEAP_COMPARE(A, B) ((A.stop - A.start) < (B.stop - B.start))
#include <flat-heap.h>

#define MAX_SCENE_HISTORY_DEPTH 128

#define MAX_LOOM_THREADS   24
#define MAX_WORKSPACE_SIZE (1 << 28)

#define ALLOC_FAILED   (-1)
#define INVALID_PARAMS (-2)
#define FOPEN_FAILED   (-3)
#define FREAD_FAILED   (-4)
#define FWRITE_FAILED  (-5)
#define INVALID_OFFSET (-6)

#define NAN_DOUBLE (nan("char-sequence"))

// TERMINAL COLORS
#define REDC    "\x1B[31m"
#define GREENC  "\x1B[32m"
#define YELLOWC "\x1B[33m"
#define BLUEC   "\x1B[34m"
#define MAGC    "\x1B[35m"
#define CYANC   "\x1B[36m"
#define WHITEC  "\x1B[37m"
#define RESET   "\033[0m"

// SCALING
#define POWER_SCALE   1.15
#define PAN_RATIO     0.1
#define ZOOM_RATIO    1.25
#define POWER_DEFAULT 2.6

// TIME CONSTANTS
#define EPS_COMM_TIME   ((TIME_RESOLUTION)*0.25e-6)  // 0.25 usec
#define LOOK_AHEAD_TIME ((TIME_RESOLUTION)*10.0)     // 10 seconds if not HAVE_HEAP
#define MAX_COMM_TIME   ((TIME_RESOLUTION)*1.0)  // Look ahead 1 sec for atomics and P2P operation
#define MIN_TIME_STEP   (1.0)                    // 1.0/TIME_RESOLUTION sec
#define MIN_PE_STEP     (1.0 / (1 << 16))

// FILTERS
#define CUSTOM_FILTER        0x10000uL
#define CUSTOM_MODULE_FILTER 0x20000uL
#define STANDARD_FILTER_MASK 0xffffuL
#define FILTER_OPCODE_SHIFT  32

#define NO_FILTER         0x3ffuL
#define P2P_OTHER_FILTER  0x001uL
#define PUT_FILTER        0x002uL
#define GET_FILTER        0x004uL
#define SYNC_FILTER       0x008uL
#define ATOMIC_FILTER     0x010uL
#define REDUCTION_FILTER  0x020uL
#define COLLECTIVE_FILTER 0x040uL
#define JOB_FILTER        0x080uL
#define CONTROL_FILTER    0x100uL
#define USER_FILTER       0x200uL

// MISC
#define MAX_ENTRIES       5
#define SYNC_LAST_STARTUP 0
#define SYNC_LEFT_MARKER  1
#define SYNC_RIGHT_MARKER 2
#define SYNC_USER_LEFT    3
#define SYNC_USER_RIGHT   4

// ANALYSIS FUNCTIONS
enum {
  DEFAULT_FUNCTION    = (-1),
  BANDWIDTH_FUNCTION  = 1,  // NOTE: Values should correspond to number key used to run the function
  SAMPLE_CNT_FUNCTION = 2,
  AVG_MSG_FUNCTION    = 3,
  STRAGGLER_FUNCTION  = 4,
};

// COLORS
#define BACKGROUND_COLOR  0x606080
#define EMPTY_COLOR       0xffffff
#define NODE_DIV_COLOR    0x3f3f3f
#define PE_DIV_COLOR      0x5f5f5f
#define THREAD_DIV_COLOR  0xbfbfbf
#define DIV_COLOR         0xafafcf
#define NAN_COLOR         0x9090b0
#define BLACK_COLOR       0x000000
#define GRAY_COLOR        0x7f7f7f
#define LEFT_MARKER_XOR   0xafff00
#define RIGHT_MARKER_XOR  0xffaf00
#define TOP_MARKER_XOR    0x6fafff
#define BOTTOM_MARKER_XOR 0x6fffaf
#define BOUNDARY_XOR      0xffaf00
#define DRAG_XOR          0x8faf00
#define ZERO_COLOR        BLACK_COLOR  // Vertical bar in overview
#define INVALID_COLOR     0xffffffff

// WINDOW MODES
#define N_MODES       3
#define OPCODE_MODE   0
#define OTHER_PE_MODE 1
#define DATA_MODE     2
#define MODE_MASK     0x7f
#define COMM_MODE     0x80  // Not in the cycle of modes

typedef enum color_mode_e {
  COLOR_0 = 0,  // Base color mode
  COLOR_1,
  COLOR_2,
  COLOR_3,
  COLOR_4,
  NUM_COLOR_MODES,
} color_mode_e;

// COLOR MODES
#define N_CM    3
#define CM_BW   0
#define CM_WB   1
#define CM_HEAT 2

// POINT MODES
#define N_LINE_MODES       3
#define LINE_MODE          0
#define START_POINT_MODE   1
#define STOP_POINT_MODE    2
#define DEFAULT_POINT_SIZE (PIXEL_SCALE > 1 ? 4 : 3)
#define MAX_POINT_SIZE     (PIXEL_SCALE > 1 ? 15 : 10)

// WINDOW SPLITS
#define DIV_HEIGHT              4
#define MIN_SCREEN_HEIGHT       20
#define MIN_SCREEN_WIDTH        20
#define TIME_HEIGHT_FRAC        0.25
#define VIEW_HEIGHT_FRAC        0.25
#define MIN_TOTAL_SCREEN_HEIGHT (MIN_SCREEN_HEIGHT * 3 + DIV_HEIGHT * 2)
#define OVERVIEW_X_SLACK        0.08
#define OVERVIEW_Y_SLACK        0.18
#define OPCODE_SLACK            0.4
#define PE_SLACK                0.05
#define VIEW_LIMIT              300
#define TIME_VIEW               0
#define COMM_VIEW               1
#define OVER_VIEW               2
#define NO_VIEW                 (-1)
#define DIV_VIEW_MASK           0x10
#define DIV_VIEW_0              0x10
#define DIV_VIEW_1              0x11
#define DIV_VIEW_2              0x12
#define PE_PIX_THRESH           20

/**
 * Define the half-open interval [start, stop), where start and stop are integers.
 */
typedef struct bounds_t {
  int64_t start; /*!< Start of the interval */
  int64_t stop;  /*!< End of the interval*/
} bounds_t;

typedef struct file_t {
  uint64_t id;
  char     name[MAX_FILENAME_LEN];
} file_t;

/**
 * Data structure identifying the node a PE lives on.
 */
typedef struct node_t {
  int64_t pe_index; /*!< Index of the PE on the node */
  int64_t id;       /*!< Logical index of the node */
  char   *name;     /*!< Hostname of the node */
} node_t;

/**
 * Maximums and minimum values of various parameters.
 */
typedef struct limits_t {
  double   min_time;
  double   max_time;
  int64_t  min_opcode;
  int64_t  max_opcode;
  uint64_t min_opcode_offset;
  uint64_t max_opcode_offset;
  int64_t  max_pe;
  int64_t  max_tid;
  int64_t  max_pes_per_node;
  uint64_t min_p2p;
  uint64_t max_p2p;
  uint64_t min_data[NUM_OPCODE_CLASSES];
  uint64_t max_data[NUM_OPCODE_CLASSES];
  uint64_t min_opcode_data[PROFILE_NUM_OPCODES];
  uint64_t max_opcode_data[PROFILE_NUM_OPCODES];
  uint64_t thread_masks[PROFILE_NUM_OPCODES][THREAD_MASK_WORDS];
  int64_t  thread_counts[PROFILE_NUM_OPCODES];
  uint64_t opcode_present[PROFILE_NUM_OPCODES];
  uint64_t opcode_offset[PROFILE_NUM_OPCODES];
} limits_t;

typedef struct comm_t {
  double   x_min;
  double   x_max;
  double   global_max;
  uint64_t filter;
} comm_t;

typedef struct point_t {
  int64_t x;
  int64_t y;
} point_t;

typedef uint8_t opcode_t;
typedef uint8_t module_t;

typedef struct op_data_t {
  double   time;
  double   sort_time;
  int64_t  cnt;
  uint64_t data;
  module_t module;
  opcode_t opcode;
} op_data_t;

typedef struct op_data_array_t {
  op_data_t data[PROFILE_NUM_OPCODES];
} op_data_array_t;

typedef struct op_pe_data_t {
  int64_t   pe;
  op_data_t data;
} op_pe_data_t;

typedef struct summary_scene_t {
  double       x_min;
  double       x_max;
  double       y_max;
  double       y_min;
  uint64_t     filter;
  int32_t      mode;
  color_mode_e color_mode;
} summary_scene_t;

typedef struct summary_t {
  int64_t         cnt;
  uint64_t        data;
  double          time;
  int64_t         npes;
  int64_t         num_hosts;
  double          window_time;
  summary_scene_t summary_scene;
  op_data_array_t op;
} summary_t;

typedef struct scene_t {
  double       power;  /// image scaling power
  double       x_min;  /// first time on left of screen (could be negative)
  double       x_max;  /// last time on right of screen
  double       y_max;
  double       y_min;
  double       comm_x_min;
  double       comm_x_max;
  double       comm_y_min;
  double       comm_y_max;
  double       over_x_min;  /// Overview min time on left of screen
  double       over_x_max;  /// Overview max time on right of screen
  double       over_y_min;  /// Overview min PE value at top of overview
  double       over_y_max;  /// Overview max PE value at bottom of overview
  double       marker_left;
  double       marker_right;
  double       marker_top;
  double       marker_bottom;
  uint64_t     filter;       /// Opcode filter mask
  int64_t      last_opcode;  /// Last selected opcode
  int64_t      last_module;  /// Last selected module
  int64_t      old_marker_left;
  int64_t      old_marker_right;
  int64_t      old_marker_top;
  int64_t      old_marker_bottom;
  int64_t      old_bound_left;
  int64_t      old_bound_right;
  int64_t      old_bound_top;
  int64_t      old_bound_bottom;
  int64_t      last_start;
  int64_t      point_size;
  int32_t      mode;
  color_mode_e color_mode;
  int32_t      color_map;
  int32_t      line_mode;
  int32_t      time_screen_height;
  int32_t      comm_screen_height;
  int32_t      view_screen_height;
  int32_t      analysis_function;
  bool         decimate;
  bool         quick;
  bool         show_status;
  bool         show_threads;
} scene_t;

typedef struct control_t {
  double  mouse_x_min;
  double  mouse_x_max;
  double  mouse_y_min;
  point_t mouse_down;
  point_t mouse_now;
  point_t mouse_last;
  int64_t sync_point;
  bool    redraw;
  bool    resync;
  bool    prompt;
  bool    shift;
  bool    ctrl;
  bool    alt;
  bool    done;
  bool    print_entries;
  bool    print_summary;
  bool    draw_overview;
  bool    draw_markers;
  bool    draw_sample_summary;
  bool    dragging;
  bool    resize_overview;
  bool    terminal_status;
  bool    snap_right;
  bool    snap_left;
  int32_t selected_view;
} control_t;

typedef struct scene_data_t {
  summary_t       summary;
  summary_scene_t straggler_scene;
  int64_t         npes;
  limits_t       *limits;
  double          analysis_value;
  comm_t          last_comm_data;
  int64_t         min_param_cnt;
  int64_t         max_param_cnt;
  int64_t         curr_param_cnt;
  scene_t        *scene_history;
  node_t         *node_map;
  int64_t        *pe_map;     // npes long and contains map from row of data to PE index
                              // in the run
  int64_t      *pe_nsamples;  // npes long and contains number of samples in each pe file
  char         *parameter_file_in;
  char         *parameter_file_out;
  float        *comm_data;  // npes x (max_pe + 1) with comm rate between PEs
  char         *title;
  op_pe_data_t *pe_data[PROFILE_NUM_OPCODES];
  profile_t   **sample_heaps;
  profile_t     selected_sample;
  bool          opcode_present[PROFILE_NUM_OPCODES];
} scene_data_t;

typedef struct sample_data_t {
  profile_t sample;
  int64_t   pe;
} sample_data_t;

typedef profile_t sample_heap_t;

// Helpers
static inline double
pixel2val(double pix, double size, double min, double max)
{
  double scale = max - min;
  return ((pix / size) * scale) + min;
}

static inline bool
hasSummarySceneChanged(const scene_t *scene, summary_scene_t summary_scene)
{
  bool ret = true;
  if ((scene->x_min == summary_scene.x_min) && (scene->x_max == summary_scene.x_max) &&
      (scene->y_min == summary_scene.y_min) && (scene->y_max == summary_scene.y_max) &&
      (scene->filter == summary_scene.filter) && (scene->mode == summary_scene.mode) &&
      (scene->color_mode == summary_scene.color_mode)) {
    ret = false;
  }
  return ret;
}

/**
 * @brief Check opcode is an "INIT" operation.
 *
 * @param module  Module id
 * @param opcode  The opcode in question
 *
 * @return bool  Returns true if the provided module,opcode pair is an "INIT" operation.
 */
static inline bool
isInitOpcode(module_t module, opcode_t opcode)
{
  return (module == VPROF_MODULE_ID) && (opcode == VPROF_SYNC_START);
}

/**
 * @brief Check opcode is a "FIN" operation.
 *
 * @param module  Module id
 * @param opcode  The opcode in question
 *
 * @return bool  Returns true if the provided module,opcode pair is a "FIN" operation.
 */
static inline bool
isFinOpcode(module_t module, opcode_t opcode)
{
  return (module == VPROF_MODULE_ID) && (opcode == VPROF_SYNC_END);
}

// vis_analysis.c
void RecomputeSummary(const scene_t *scene, scene_data_t *scene_data, const profile_t **data);
LOOMIFY_PARALLEL(, RecomputeSummary, const scene_t *, scene, scene_data_t *, scene_data,
                 const profile_t **, data)
void setAnalysisText(char *text, size_t max_text_len, const scene_t *scene,
                     const scene_data_t *scene_data);
void Analyze(scene_t *scene, scene_data_t *scene_data, const profile_t **data);
LOOMIFY_PARALLEL(, Analyze, scene_t *, scene, scene_data_t *, scene_data, const profile_t **, data)

// vis_color.c
uint32_t opcodeColor(module_t module, opcode_t opcode, color_mode_e color_mode);
uint32_t scaledColor(double val, double min, double max, double power, int32_t mode);

// vis_draw.c

// Drawing functions (single threaded)
void drawDragBoundary(const control_t *control, bool clear);
void drawBoundary(scene_t *scene, bool erase);
void drawMarkers(scene_t *scene, bool erase);
void drawText(SDL_Surface *textImage, const char *string, int x, int y, int y_upper_bound,
              int scale);
void drawSampleDetail(SDL_Surface *textImage, const scene_t *scene, const scene_data_t *scene_data,
                      profile_t data, int x, int y, int64_t pe, int64_t mapped_pe, int scale);
void drawCommDetail(SDL_Surface *textImage, const scene_t *scene, const scene_data_t *scene_data,
                    const control_t *control, int scale);

// Drawing functions (multi-threaded/thread-safe)
void DrawOverview(scene_t *overview, const scene_t *scene, const scene_data_t *scene_data,
                  const profile_t **data);
LOOMIFY_PARALLEL(, DrawOverview, scene_t *, overview, const scene_t *, scene, const scene_data_t *,
                 scene_data, const profile_t **, data)
void DrawScene(scene_t *scene, scene_data_t *scene_data, const profile_t **data);
LOOMIFY_PARALLEL(, DrawScene, scene_t *, scene, scene_data_t *, scene_data, const profile_t **,
                 data)

// vis_event.c
void getEvent(scene_t *scene, control_t *control, scene_data_t *scene_data, const profile_t **data);

// vis_font.c
int getFontHeight(int scale);
int getFontWidth(int scale);
int getFontSurface(SDL_Surface **font, int scale);

// vis_init.c
void    initScreen(char *title);
int64_t initScene(scene_t *scene, scene_data_t *scene_data, int64_t npes, limits_t *limits,
                  char *parameter_file_in);
int64_t initControl(control_t *control);
int64_t initSceneData(scene_data_t *scene_data, int64_t npes, limits_t *limits, node_t *node_map,
                      int64_t *pe_map, int64_t *pe_nsamples, char *title, char *param_in,
                      char *param_out);

void InitHeaps(sample_heap_t **sample_heaps, const profile_t **data, const int64_t *pe_nsamples,
               int64_t npes);
LOOMIFY_PARALLEL(, InitHeaps, sample_heap_t **, sample_heaps, const profile_t **, data,
                 const int64_t *, pe_nsamples, int64_t, npes)

void destroySceneData(scene_data_t *scene_data);

// vis_io.c
void ScanFilesAndLoadData(profile_t **data, file_t *filelist, node_t *node_map, int64_t *pe_map,
                          int64_t *pe_nsamples, limits_t *limits, int64_t npes, int64_t pe_stride,
                          int64_t sample_limit, int64_t sample_offset, bool interpolate);
LOOMIFY_PARALLEL(, ScanFilesAndLoadData, profile_t **, data, file_t *, filelist, node_t *, node_map,
                 int64_t *, pe_map, int64_t *, pe_nsamples, limits_t *, limits, int64_t, npes,
                 int64_t, pe_stride, int64_t, sample_limit, int64_t, sample_offset, bool,
                 interpolate)

// vis_view.c
int32_t getCommViewVerticalOffset(const scene_t *scene);
int32_t getTimeViewVerticalOffset(const scene_t *scene);
int32_t getOverViewVerticalOffset(const scene_t *scene);
int32_t getViewVerticalOffset(const scene_t *scene, int32_t view);
int32_t getViewHeight(const scene_t *scene, int32_t view);
int32_t getView(const scene_t *scene, int x, int y);
int64_t getVerticalOffsetAndColor(const scene_t *scene, const scene_data_t *scene_data,
                                  profile_t sample, double *vspace, uint32_t *color);
void    resetHeights(scene_t *scene);
void    resizeHeights(scene_t *scene);
void    changeHeights(scene_t *scene, int32_t div, int mouse_y);
void    setTitle(const scene_t *scene, const char *session_title);
void    refreshView(const scene_t *scene, int32_t view);
bool    resetScene(scene_t *scene, const scene_data_t *scene_data, int32_t selected_view,
                   bool keep_markers);

// vis_print.c
void printKeys(void);
void printMouse(void);
void printLine(const char *fmt, ...)
#ifdef __GNUC__
    __attribute__((format(printf, 1, 2)))
#endif
    ;
void printEntries(const control_t *control, const scene_data_t *scene_data, const profile_t **data,
                  int64_t filter, int64_t last_opcode);
void printScene(const scene_t *scene);
void printSceneData(const scene_data_t *scene_data);
void printSummary(const scene_t *scene, scene_data_t *scene_data, const profile_t **data);
void printHeap(sample_heap_t *H);

// vis_params.c
void    replaceSlash(char *path, char c);
void    replaceLeadingDots(char *path, char c);
int64_t readParameters(char *fname, scene_t *scene);
int64_t writeParameters(char *basename, scene_t *scene);
void    writeBMPScreenshot(char *basename);

// vis_util.c
bounds_t getLoomBounds(int64_t start, int64_t end);
int64_t  parsePE(char *basename);
int64_t  searchBack(const profile_t *pe_data, int64_t nsamples, int64_t last_start, double x_min);
bool     opcodeFilter(int64_t filter, int64_t last_opcode, module_t module, opcode_t opcode);
int64_t  getMappedPEUnderMouse(const control_t *control, const scene_data_t *scene_data);
sample_data_t getSampleUnderMouse(const control_t *control, scene_t *scene,
                                  const scene_data_t *scene_data, const profile_t **data);
