#pragma once

#include <bitops.h>
#include <stddef.h>
#include <stdint.h>

typedef struct bcast_t {
  int64_t n_leaders;
  int my_leader;
  int *perm;
  int *leaders;
} bcast_t;

void broadcast_vprof_init(uint8_t module_id, int base_detail);

void xpmem_warmup(uint8_t *buf, int64_t nbytes);

bcast_t bcast_create(void);

void bcast_destroy(bcast_t *bcast);

void bcast(void *data, size_t byte_count, int root);

void test_broadcast(void (*broadcastmem)(void *, size_t, int), const char *prefix,
                    void *data, size_t data_size, int root, size_t msg_size, brand_t *br);
