#include "vprof_module.h"
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/**
 * Structure containing opcode metadata.
 */
typedef struct metadata_t {
  char opcode_names[PROFILE_NUM_OPCODES][MAX_OPCODE_NAME_LENGTH];
  char module_names[PROFILE_NUM_MODULES][MAX_OPCODE_NAME_LENGTH];
} metadata_t;

static metadata_t metadata;

/**
 * Get a line from a file pointer.
 *
 * @param [out] line  String containing a line of the file.
 * @param [in]  io    A file pointer with lines to parse
 *
 * @return Returns the number of characters in the line with a terminating '\0'.
 */
static size_t
getLine(char **line, FILE *io)
{
  size_t i = 0;
  int    character;

  while ((character = fgetc(io)) != '\n' && character != EOF) {
    *line        = realloc(*line, i + 1);
    (*line)[i++] = character;
  }

  if (i > 0 || character == '\n') {
    *line        = realloc(*line, i + 1);
    (*line)[i++] = '\0';
  }

  return i;
}

/**
 * Read a lines from a file.
 *
 * @param [out] _line  Pointer to a list of strings to be populated with lines.
 * @param [in]  path   Path of the file to read lines from.
 *
 * @return Returns the number of lines read from the file.
 */
static size_t
readLines(char ***_line, const char *path)
{
  FILE  *io    = fopen(path, "r");
  size_t count = 0;
  char **line  = calloc(1, sizeof(char *));

  while (getLine(&line[count], io)) {
    count += 1;
    line        = realloc(line, (count + 1) * sizeof(char *));
    line[count] = NULL;
  }

  fclose(io);
  *_line = line;

  return count;
}

/**
 * Parse metadata file
 *
 * @param [out] md          Metadata struct to populate
 * @param [in] info_path    Path to the metadata file
 * @param [in] opcode_path  Path to opcode map file
 * @param [in] module_path  Path to opcode map file
 *
 * @return Returns true if parsing was successful, false otherwise.
 */
static bool
parseMetadata(metadata_t *md, const char *info_path, const char *opcode_path,
              const char *module_path)
{
  struct stat s;
  if (0 == stat(info_path, &s)) {
    printf("Job Info:\n");
    char **line  = NULL;
    size_t count = readLines(&line, info_path);
    for (size_t i = 0; i < count; ++i) {
      printf("  %s\n", line[i]);
      free(line[i]);
    }
    free(line);
  }

  if (0 == stat(opcode_path, &s)) {
    char **line  = NULL;
    size_t count = readLines(&line, opcode_path);
    for (size_t i = 0; i < count; ++i) {
      char name[MAX_OPCODE_NAME_LENGTH] = { 0 };
      int  opcode;
      int  module;
      if (strlen(line[i]) > MAX_OPCODE_NAME_LENGTH - 1) {
        continue;  // Skip over lines that approach the max length
      }
      int ret = sscanf(line[i], "%d %d %s\n", &module, &opcode, name);
      if (3 == ret) {
        if (opcode > PROFILE_NUM_OPCODES) {
          fprintf(stderr, "ERROR: invalid opcode %d\n", opcode);
          continue;
        }
        strncpy(md->opcode_names[(module << 8) | opcode], name, MAX_OPCODE_NAME_LENGTH);
      }
      else {
        fprintf(stderr, "ERROR: fscanf failed to parse any items (ret %d - %s)\n", ret,
                strerror(errno));
      }
      free(line[i]);
    }
    free(line);
  }

  if (0 == stat(module_path, &s)) {
    char **line  = NULL;
    size_t count = readLines(&line, module_path);
    for (size_t i = 0; i < count; ++i) {
      char name[MAX_OPCODE_NAME_LENGTH] = { 0 };
      int  module;
      if (strlen(line[i]) > MAX_OPCODE_NAME_LENGTH - 1) {
        continue;  // Skip over lines that approach the max length
      }
      int ret = sscanf(line[i], "%d %s\n", &module, name);
      if (2 == ret) {
        if (module > PROFILE_NUM_MODULES) {
          fprintf(stderr, "ERROR: invalid module %d\n", module);
          continue;
        }
        strncpy(md->module_names[module], name, MAX_OPCODE_NAME_LENGTH);
      }
      else {
        fprintf(stderr, "ERROR: fscanf failed to parse any items (ret %d - %s)\n", ret,
                strerror(errno));
      }
      free(line[i]);
    }
    free(line);
  }

  return true;
}

void
initModule(const char *info_path, const char *opcode_path, const char *module_path)
{
  parseMetadata(&metadata, info_path, opcode_path, module_path);
}

const char *
moduleName(uint8_t module)
{
  if (metadata.module_names[module][0] != 0) { return (const char *)metadata.module_names[module]; }
  return NULL;
}

const char *
opcodeName(uint8_t module, uint8_t opcode)
{
  static const char *opstr = "UNDEFINED";

  uint16_t idx = ((uint16_t)module << 8) | opcode;

  if (metadata.opcode_names[idx][0] != 0) { opstr = metadata.opcode_names[idx]; }
  else {
    return "UNDEFINED";
  }
  return opstr;
}

const char *
opcodeClassName(uint8_t module, uint8_t opcode)
{
  (void)opcode;
  return moduleName(module);
}

void
printModuleData(void)
{
  printf("\n\n              METADATA\n");
  printf("-------------------------------------\n");
  printf("%9s  %26s\n", "opcode", "name");
  printf("   ----------------------------------\n");
  for (int64_t i = 0; i < PROFILE_NUM_OPCODES; ++i) {
    if (metadata.opcode_names[i][0] != 0) printf("%9ld: %26s\n", i, metadata.opcode_names[i]);
  }
}