/**
 * @file vis_color.c
 * @brief Functions for getting color of samples
 */

#include "vis_private.h"

enum colors {
  /// Reds
  REDS,
  /// Yellows
  YELLOWS,
  /// Oranges
  ORANGES,
  /// Greens
  GREENS,
  /// Cyans
  CYANS,
  /// Blues
  BLUES,
  /// Deep blues
  DEEP_BLUES,
  /// Purples
  PURPLES
};

#define SHADES_PER_COLOR 4
#define COLOR_BANDS      6

static const uint32_t colors[8][SHADES_PER_COLOR] = {
  { 0xf80000, 0xe00000, 0xca0000, 0xb60000 },  // REDS
  { 0xffbf00, 0xffaf00, 0xff9f00, 0xff8f00 },  // YELLOWS
  { 0xf8a100, 0xe09100, 0xca8300, 0xb67600 },  // ORANGES
  { 0x00a200, 0x009200, 0x008200, 0x007200 },  // GREENS
  { 0x00afaf, 0x009898, 0x007f7f, 0x006868 },  // CYANS
  { 0x0960a5, 0x085a95, 0x085587, 0x074f79 },  // BLUES
  { 0x0000d0, 0x0000b8, 0x0000a0, 0x000088 },  // DEEP_BLUES
  { 0x8404b0, 0x72049f, 0x57048f, 0x460369 }   // PURPLES
};

static const uint32_t multicolor_colors[16] = {
  0xf80000,  // RED
  0xe09100,  // ORANGE
  0xffcf00,  // YELLOW
  0x00a200,  // GREEN
  0x00afaf,  // CYAN
  0x0960a5,  // BLUE
  0x0000d0,  // DEEP_BLUE
  0x7404a5,  // PURPLE
  // Now darker shades in the same order
  0xca0000,  // RED
  0xca8300,  // ORANGE
  0xff9f00,  // YELLOW
  0x008200,  // GREEN
  0x007f7f,  // CYAN
  0x085587,  // BLUE
  0x0000a0,  // DEEP_BLUE
  0x5f0487   // PURPLE
};

static double pal[COLOR_BANDS + 1][3] = { { 0, 0, 0.25 }, { 0, 0, 1 }, { 0, 1, 1 }, { 0, 1, 0 },
                                          { 1, 1, 0 },    { 1, 0, 0 }, { 1, 1, 1 } };

/**
 * @brief Color for opcode
 *
 * @param [in] module  Module value
 * @param [in] opcode  Opcode value
 * @param [in] mode    Color mode
 *
 * @return uint32_t  Color for given opcode
 */
uint32_t
opcodeColor(module_t module, opcode_t opcode, color_mode_e color_mode)
{
  uint32_t color = 0;
  uint32_t op_id = module + opcode;

  switch (color_mode) {
    case COLOR_1: color = multicolor_colors[op_id & 0xf]; break;
    case COLOR_2: color = multicolor_colors[((op_id & 0xf) + ((op_id & 0xf0) >> 4)) & 0xf]; break;
    case COLOR_3: color = multicolor_colors[((op_id & 0xf) - ((op_id & 0xf0) >> 4)) & 0xf]; break;
    case COLOR_4: color = multicolor_colors[((op_id + 1) * 3 - ((op_id & 0xf0) >> 4)) & 0xf]; break;
    default:
      if (module == MPP_MODULE_ID) {
        // Set color for various classes of opcodes
        // Syncs (Red)
        if (IS_CLASS(module, opcode, PROF_OP_CLASS_SYNC)) {
          color = colors[REDS][opcode % SHADES_PER_COLOR];
        }
        // Point-to-points (NOTE: don't scale for speed)
        else if (IS_CLASS(module, opcode, PROF_OP_CLASS_P2P)) {
          color = colors[DEEP_BLUES][opcode % SHADES_PER_COLOR];
        }
        // Atomics (Green)
        else if (IS_CLASS(module, opcode, PROF_OP_CLASS_ATOMIC)) {
          color = colors[GREENS][opcode % SHADES_PER_COLOR];
        }
        // Other Control (Yellow)
        else if (IS_CLASS(module, opcode, PROF_OP_CLASS_CONTROL)) {
          color = colors[YELLOWS][opcode % SHADES_PER_COLOR];
        }
        // Reductions
        else if (IS_CLASS(module, opcode, PROF_OP_CLASS_REDUCTION)) {
          color = colors[CYANS][opcode % SHADES_PER_COLOR];
        }
        // Collective (Blue)
        else if (IS_CLASS(module, opcode, PROF_OP_CLASS_COLLECTIVE)) {
          color = colors[BLUES][opcode % SHADES_PER_COLOR];
        }
        // Job ("Orange")
        else if (IS_CLASS(module, opcode, PROF_OP_CLASS_JOB)) {
          color = colors[ORANGES][(opcode % SHADES_PER_COLOR)];
        }
        // User (Purple)
        else if (IS_CLASS(module, opcode, PROF_OP_CLASS_USER_0) ||
                 IS_CLASS(module, opcode, PROF_OP_CLASS_USER_1)) {
          color = colors[PURPLES][(opcode % SHADES_PER_COLOR)];
        }
        // Everything else (Grayscale)
        else {
          color = (((256 - opcode) / 4) << 16) + (((256 - opcode) / 4) << 8) +
                  ((256 - opcode) / 4) + 0x404040;
        }
      }
      else {
        // Everything Purple
        color = colors[PURPLES][(opcode % SHADES_PER_COLOR)];
      }
  }

  // Writing data to disk (always black)
  if ((module == VPROF_MODULE_ID) && (opcode == VPROF_WRITE)) { color = BLACK_COLOR; }
  else if (module == VPROF_MODULE_ID)
    color = colors[YELLOWS][opcode % SHADES_PER_COLOR];

  return color;
}

/**
 * @brief Scaled color for value in range
 *
 * @param val        Value of sample
 * @param min        Min value of all samples
 * @param max        Max value of all samples
 * @param power      Degree of scaling
 * @param color_map  Color map for scaling
 *
 * @return  Scaled color value
 */
uint32_t
scaledColor(double val, double min, double max, double power, int32_t color_map)
{
  uint32_t color = BACKGROUND_COLOR;
  double   amp   = pow((val - min) / (max - min), power);
  switch (color_map) {
    case CM_BW:
      color = (uint32_t)(225.0 * amp);  // don't allow almost white
      color = (color << 16) + (color << 8) + color;
      break;
    case CM_WB:
      color = (uint32_t)(225.0 - 225.0 * amp);  // don't allow almost white
      color = (color << 16) + (color << 8) + color;
      break;
    case CM_HEAT: {
      if ((!(amp >= 1)) && (!(amp < 1)))  // nan
      {
        color = NAN_COLOR;
        break;
      }
      int64_t r, g, b;
      int     band_number;

      amp *= COLOR_BANDS;
      band_number = (int)amp;
      amp -= band_number;
      amp *= 255.0;

      if (band_number >= COLOR_BANDS) {
        band_number = COLOR_BANDS - 1;
        amp         = 255.0;
      }
      if (band_number < 0) {
        band_number = 0;
        amp         = 255.0;
      }
      r = amp * pal[band_number + 1][0] + (256 - amp) * pal[band_number][0];
      g = amp * pal[band_number + 1][1] + (256 - amp) * pal[band_number][1];
      b = amp * pal[band_number + 1][2] + (256 - amp) * pal[band_number][2];

      if (r < 0) r = 0;
      if (g < 0) g = 0;
      if (b < 0) b = 0;

      if (r > 255) r = 255;
      if (g > 255) g = 255;
      if (b > 255) b = 255;

      // don't allow almost white
      if ((r > 200) && (g > 200) && (b > 200)) r = g = b = 200;

      color = (uint32_t)((r << 16) + (g << 8) + b);
    } break;
    default: break;
  }
  return color;
}
