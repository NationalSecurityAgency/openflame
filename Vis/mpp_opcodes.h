#pragma once

#include <mpp_utilV4_profile.h>
#include <stdint.h>

// we give users two classes of opcodes (32 values):
#define PROF_OP_CLASS_USER_0 0xb
#define PROF_OP_CLASS_USER_1 0xc

// profiling control
#define PROF_OP_CLASS_CONTROL 0xa

// synchronization
#define PROF_OP_CLASS_SYNC 0x9
#define PROF_OP_USER_SYNC  0x9f  // user-defined op within each class

// atomics
#define PROF_OP_CLASS_ATOMIC 0x8

// point-to-point (get/put)
#define PROF_OP_CLASS_P2P 0x7

// reductions
#define PROF_OP_CLASS_REDUCTION 0x6

// collectives
#define PROF_OP_CLASS_COLLECTIVE 0x5

// job-related
#define PROF_OP_CLASS_JOB 0x4

static inline const char *
mppOpcodeName(uint8_t opcode)
{
  static const char *opstr;

  switch (opcode) {
    case PROF_OP_A2A: opstr = "ALL_TO_ALL"; break;
    case PROF_OP_A_SWAP: opstr = "ATOMIC_SWAP"; break;
    case PROF_OP_A_ADD: opstr = "ATOMIC_ADD"; break;
    case PROF_OP_A_FADD: opstr = "ATOMIC_FADD"; break;
    case PROF_OP_A_CSWAP: opstr = "ATOMIC_CSWAP"; break;
    case PROF_OP_A_FETCH: opstr = "ATOMIC_FETCH"; break;
    case PROF_OP_A_SET: opstr = "ATOMIC_SET"; break;
    case PROF_OP_ALLOC: opstr = "ALLOC"; break;
    case PROF_OP_FREE: opstr = "FREE"; break;
    case PROF_OP_BARRIER: opstr = "BARRIER"; break;
    case PROF_OP_QUIET: opstr = "QUIET"; break;
    case PROF_OP_FENCE: opstr = "FENCE"; break;
    case PROF_OP_TEST: opstr = "TEST"; break;
    case PROF_OP_WAIT: opstr = "WAIT"; break;
    case PROF_OP_BCAST: opstr = "BCAST"; break;
    case PROF_OP_PUT: opstr = "PUT"; break;
    case PROF_OP_GET: opstr = "GET"; break;
    case PROF_OP_R_ADD_LNG: opstr = "REDUCE_ADD_LNG"; break;
    case PROF_OP_R_ADD_DBL: opstr = "REDUCE_ADD_DBL"; break;
    case PROF_OP_R_XOR_LNG: opstr = "REDUCE_XOR_LNG"; break;
    case PROF_OP_R_MAX_LNG: opstr = "REDUCE_MAX_LNG"; break;
    case PROF_OP_R_MIN_LNG: opstr = "REDUCE_MIN_LNG"; break;
    case PROF_OP_R_MAX_DBL: opstr = "REDUCE_MAX_DBL"; break;
    case PROF_OP_R_OR_LNG: opstr = "REDUCE_OR_LNG"; break;
    case PROF_OP_R_AND_LNG: opstr = "REDUCE_AND_LNG"; break;
    case PROF_OP_R_MIN_DBL: opstr = "REDUCE_MIN_DBL"; break;
    case PROF_OP_INIT: opstr = "PROFILE_INIT"; break;
    case PROF_OP_WRITE: opstr = "PROFILE_WRITE"; break;
    case PROF_OP_FIN: opstr = "PROFILE_FIN"; break;
    case PROF_OP_JOB_NEXT: opstr = "JOB_NEXT"; break;
    case PROF_OP_JOB_EUREKA: opstr = "JOB_EUREKA"; break;

    default: opstr = "UNDEFINED"; break;
  }
  return opstr;
}
