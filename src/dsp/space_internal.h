#ifndef RETRO_SPACE_INTERNAL_H
#define RETRO_SPACE_INTERNAL_H
#include "space.h"
#include "full_convolution.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
/* Mirror only numerical state/cache layout; no native C++ objects execute in C. */
typedef union {
    _Alignas(16) unsigned char bytes[0x1160];
    uint32_t words[0x1160/4];
    float values[0x1160/4];
} rs_space_native;
typedef struct {
    float delay;
    float gain[2];
} rs_space_ir_tap;

#ifdef RS_REFERENCE_SPACE
#include "reference_space_ir.h"
enum { RS_SPACE_IR_TAPS = RS_SPACE_REF_TAPS };
#else
enum { RS_SPACE_IR_TAPS = 192 };
#endif

struct retro_space {
    rs_space_native native;
    retro_space_params p;
    float rate, stretch, active_stretch, type_gain;
    unsigned remaining;
    bool started;
    unsigned type, active_type, ir_capacity, ir_head, ir_valid;
    float *ir_history;
    rs_full_convolution *full_ir;
    unsigned full_ir_type;
    float full_ir_stretch, full_ir_decay, full_ir_gain;
    bool full_ir_fixed_decay;
    rs_space_ir_tap ir_taps[RS_SPACE_IR_TAPS];
    float ir_stretch, ir_decay, ir_low[2], ir_high[2], ir_low_feed, ir_high_feed;
    float batch[256];
    int32_t batch_int[32];
};
#define SPACE_F(s,o) ((s)->native.values[(o)/4])
#define SPACE_U(s,o) ((s)->native.words[(o)/4])
#define SPACE_B(s,o) ((s)->native.bytes[(o)])
static inline void *rs_space_pointer(const retro_space *s,size_t offset) {
    void *p;memcpy(&p,s->native.bytes+offset,sizeof(p));return p;
}
static inline void rs_space_store_pointer(retro_space *s,size_t offset,void *p) {
    memcpy(s->native.bytes+offset,&p,sizeof(p));
}
/* Allocator/prepare owner supplies these; public lifecycle belongs to space.c. */
int rs_space_prepare_state(retro_space *s,float rate);
void rs_space_free_state(retro_space *s);
void rs_space_clear_state(retro_space *s);
void rs_space_rewind_state(retro_space *s);
#endif
