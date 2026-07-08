#pragma once

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
  uint32_t sum0;
  uint32_t sum1;
} uf_check_t;

size_t     fletcher64_align_bytes(void);
uf_check_t fletcher64(const uint64_t *ptr, int64_t word_count, uf_check_t partial);
uf_check_t fletcher64mem(const void *ptr, int64_t byte_count, uf_check_t partial);
