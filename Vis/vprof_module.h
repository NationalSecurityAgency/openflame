#pragma once

#include <vprof.h>
#include "mpp_opcodes.h"

typedef vprof_t profile_t;
#define MPP_MODULE_ID                 0xfe
#define PROFILE_NUM_OPCODES           VPROF_NUM_MODULES_AND_OPCODES
#define PROFILE_NUM_MODULES           VPROF_NUM_MODULES
#define PROF_OP_CLASS(MODULE, OPCODE) ((OPCODE >> 4) & 0xf)  /// Just high nibble of opcode
#define NUM_OPCODE_CLASSES            VPROF_NUM_MODULES * 16  /// High nibble of opcode in each module

#define MAX_OPCODE_NAME_LENGTH 64

// Helpers
static inline uint8_t
getOpcode(profile_t sample)
{
  return sample.opcode;
}

static inline uint8_t
getModule(profile_t sample)
{
  return sample.module_id;
}

static inline uint16_t
getThreadID(profile_t sample)
{
  return sample.thread_id;
}

/**
 * @brief Initialize the module data
 *
 * @param [in] info_path    Path to info file
 * @param [in] opcode_path  Path to opcode map file
 * @param [in] module_path  Path to module map file
 */
void initModule(const char *info_path, const char *opcode_path, const char *module_path);

/**
 * @brief Get the name of a module
 *
 * @param [in] module  The module id
 *
 * @return const char* Returns a string containing the module name (or NULL if none is assigned)
 */
const char *moduleName(uint8_t module);

/**
 * Get the name of an opcode.
 *
 * @param [in] module  The module id
 * @param [in] opcode  The opcode value
 *
 * @return Returns a pointer to the opcode name.
 */
const char *opcodeName(uint8_t module, uint8_t opcode);

/**
 * Get the name of a opcode class.
 *
 * @param [in] module  The module id
 * @param [in] opcode  The opcode value
 *
 * @return Returns a string with the name of the class.
 */
const char *opcodeClassName(uint8_t module, uint8_t opcode);

/**
 * @brief Print module specific data.
 */
void printModuleData(void);
