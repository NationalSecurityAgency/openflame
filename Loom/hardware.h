// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_HARDWARE_H
#define LOOM_HARDWARE_H

#include <stdbool.h>
#include <stdint.h>

// Initialize hardware view; may be called redundantly.  The available
// hardware is restricted by LOOM_CPU_SET or LOOM_LOCALITY_SET if either is
// valid, and by the process CPU mask otherwise.  The calling thread is
// then bound to the available hardware (which is a no-op if neither
// environment variable is valid).  Returns zero on success.
int loom_hw_create(void);

// Clean up allocations in the hardware view
int loom_hw_destroy(void);

// Module's best guess for number of loom threads to maximize performance
int loom_hw_default_threads(void);

// Number of distinct hardware levels this module understands
// (such as PU, CORE, SOCKET, NODE)
int loom_hw_depth(void);

// Given level in [0, loom_hw_depth()), return the number of available
// hardware components at that level
int loom_hw_at_level(int level);

// Bind thread_id of thread_count at given level of hierarchy
int loom_hw_bind(int level, int thread_id, int thread_count);

// Restore original process binding, if we have touched it
int loom_hw_restore_binding(void);

// Get OS ID for CPU on which the calling thread is executing
int loom_hw_get_executing_cpu_os_id(void);

// Return a strict upper bound on CPU ID numbers (both kinds) 
int loom_hw_cpu_id_limit(void);

// Get OS and/or logical IDs for current thread; return count.
// Either 'os' or 'logical', or both, can be NULL.
int loom_hw_get_thread_binding(int **os, int **logical);

// Get the available OS and/or logical IDs for the process, ignoring
// loom environment variables; return count.
int loom_hw_get_available(int **os, int **logical);

// Save the current thread binding (if data != NULL) in an opaque way;
// return 0 on failure, else the required size of data[] in bytes.
int loom_hw_save_affinity(char data[]);

// Restore a saved thread binding
int loom_hw_restore_affinity(const char data[]);

// Bind the current thread to the CPUs given in little-endian form
// in the mask[], using OS or logical numbering
int loom_hw_bind_to_mask(bool logical, const uint64_t mask[]);

// Parse hex string of arbitrary length: little endian, low bit is CPU0
// Realloc mask and populate, if mask != NULL
// Set count to the total number of bits in hex, if count != NULL
// Set weight to the Hamming weight of the mask, if weight != NULL
// Return 0 on success, 1 on error
int loom_parse_hex(uint64_t **mask, int *count, int *weight, const char *hex);

#endif
