#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MASK01_64  UINT64_C(0x5555555555555555)
#define MASK02_64  UINT64_C(0x3333333333333333)
#define MASK04_64  UINT64_C(0x0f0f0f0f0f0f0f0f)

static inline uint64_t
uint64_popcnt(uint64_t x)
{
  x = (x & MASK01_64) + ((x >> 1) & MASK01_64);
  x = (x & MASK02_64) + ((x >> 2) & MASK02_64);
  x = (x + (x >> 4)) & MASK04_64;
  x += (x >> 8);
  x += (x >> 16);
  x += (x >> 32);
  return x & 0xff;
}

int
loom_parse_hex(uint64_t **mask, int *count, int *weight, const char *hex)
{
  if (hex == NULL)
    return 1;
  if (hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X'))
    hex += 2;

  int nibbles = strlen(hex);
  if (count != NULL)
    *count = 4 * nibbles;
  if (weight != NULL)
    *weight = 0;

  // Align hex to 16 characters for destructive parsing
  int words = (nibbles + 15) / 16;
  nibbles = 16 * words;
  char work[nibbles+1];
  snprintf(work, nibbles + 1, "%*s", nibbles, hex);

  if (mask != NULL)
    *mask = realloc(*mask, words * sizeof(uint64_t));

  for (int i = 0, j = nibbles - 16; i < words; i += 1, j -= 16) {
    char *next;
    work[j + 16] = '\0';
    uint64_t v = strtoul(&work[j], &next, 16);
    if (next != &work[j + 16])
      return 1;

    if (mask != NULL)
      (*mask)[i] = v;
    if (weight != NULL)
      *weight += uint64_popcnt(v);
  }

  return 0;
}

#if defined(TEST)
int
main(int argc, char *argv[])
{
  uint64_t *mask = NULL;
  int count = 0, weight = 0;

  printf("rc     = %u\n", loom_parse_hex(&mask, &count, &weight, getenv("LOOM_CPU_SET")));
  printf("count  = %u\n", count);
  printf("weight = %d\n", weight);
  printf("mask   =" );
  for (int i = 0; i < (count + 63) / 64; i++)
    printf(" %016lx", mask[i]);
  printf("\n");

  return 0;
}
#endif
