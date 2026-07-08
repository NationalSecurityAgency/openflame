#ifndef MPP_UTILV4_PROFILE_H
#define MPP_UTILV4_PROFILE_H

#include <vprof.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef vprof_t mpp_profile_t;

#define MPP_MODULE_ID 0xfe

#define MPP_PROFILE_MAKE_VAL(X)   #X
#define MPP_PROFILE_MAKE_STR(X)   MPP_PROFILE_MAKE_VAL(X)

// Profiling interface
void mpp_profile_start_fcn(mpp_profile_t *sample);
void mpp_profile_start_detail_fcn(mpp_profile_t *sample, int detail);
void mpp_profile_stop_fcn(mpp_profile_t *sample, int opcode, int32_t other_pe,
                          uint64_t data, bool is_raw_sample);
void mpp_profile_stop_named_fcn(mpp_profile_t *sample, int opcode,
                                const char *name, int32_t other_pe,
                                uint64_t data);
void mpp_profile_flush(void);
void mpp_profile_purge(void);

static inline void mpp_profile_start(mpp_profile_t *sample) {
  mpp_profile_start_fcn(sample);
}

static inline mpp_profile_t mpp_profile_new(void) {
  mpp_profile_t new_sample;
  mpp_profile_start(&new_sample);
  return new_sample;
}

static inline mpp_profile_t mpp_profile_new_detail(int detail) {
  mpp_profile_t new_sample;
  mpp_profile_start_detail_fcn(&new_sample, detail);
  return new_sample;
}

#define mpp_profile_stop(sample, opcode, other_pe, data)                       \
  mpp_profile_stop_named(sample, opcode, VPROF_MAKE_STR(opcode), other_pe, data)

static inline void mpp_profile_stop_named(mpp_profile_t *sample, int opcode,
                                          const char *name, int32_t other_pe,
                                          uint64_t data) {
  mpp_profile_stop_named_fcn(sample, opcode, name, other_pe, data);
}

#define mpp_profile_stop_user(sample, usr_opcode, other_pe, data) \
  mpp_profile_stop_named(sample, PROF_OP_USER(usr_opcode), MPP_PROFILE_MAKE_STR(usr_opcode), other_pe, data)

// we give users two classes of opcodes (32 values):
#define PROF_OP_CLASS_USER_0      0xb
#define PROF_OP_CLASS_USER_1      0xc
#define PROF_OP_USER(X)           ((PROF_OP_CLASS_USER_0 << 4) + ((X) & 0x1f))
#define PROF_CONTROL_COUNT        25      // this is how many INIT / FIN to expect

enum {
  // profiling control
  PROF_OP_INIT             = 0xa0,
  PROF_OP_WRITE            = 0xa1,
  PROF_OP_FIN              = 0xa2,

  // synchronization
  PROF_OP_BARRIER          = 0x90,
  PROF_OP_QUIET            = 0x91,
  PROF_OP_FENCE            = 0x92,
  PROF_OP_TEST             = 0x93,
  PROF_OP_WAIT             = 0x94,

  // atomics
  PROF_OP_A_SWAP           = 0x80,
  PROF_OP_A_ADD            = 0x81,
  PROF_OP_A_FADD           = 0x82,
  PROF_OP_A_CSWAP          = 0x83,
  PROF_OP_A_FETCH          = 0x84,
  PROF_OP_A_SET            = 0x85,

  // point-to-point (get/put)
  PROF_OP_GET              = 0x70,
  PROF_OP_PUT              = 0x71,

  // reductions
  PROF_OP_R_ADD_LNG        = 0x60,
  PROF_OP_R_ADD_DBL        = 0x61,
  PROF_OP_R_XOR_LNG        = 0x62,
  PROF_OP_R_MAX_LNG        = 0x63,
  PROF_OP_R_MIN_LNG        = 0x64,
  PROF_OP_R_MAX_DBL        = 0x65,
  PROF_OP_R_MIN_DBL        = 0x66,
  PROF_OP_R_OR_LNG         = 0x67,
  PROF_OP_R_AND_LNG        = 0x68,

  // collectives
  PROF_OP_BCAST            = 0x50,
  PROF_OP_A2A              = 0x51,
  PROF_OP_ALLOC            = 0x52,
  PROF_OP_FREE             = 0x53,

  // job-related
  PROF_OP_JOB_NEXT         = 0x40,
  PROF_OP_JOB_EUREKA       = 0x41,
};

#ifdef __cplusplus
}
#endif 

#endif // End: ndef MPP_UTILV4_PROFILE_H

