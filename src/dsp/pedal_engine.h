#ifndef RS_PEDAL_ENGINE_H
#define RS_PEDAL_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Shared C11 Chroma-Console-inspired 4-slot stereo pedal DSP engine.
 * Designed to run identically in the macOS Apple Silicon CLAP prototype
 * and on an Electrosmith Daisy Seed (STM32H750, 48 kHz, 64-frame blocks).
 */

typedef enum {
    RS_PEDAL_CHAR_OFF = 0,
    RS_PEDAL_CHAR_TUBE = 1,
    RS_PEDAL_CHAR_IRON = 2,
    RS_PEDAL_CHAR_TAPE = 3,
    RS_PEDAL_CHAR_CRUNCH = 4,
    RS_PEDAL_CHAR_HEAVY = 5,
    RS_PEDAL_CHAR_COUNT = 6
} rs_pedal_char_mode;

typedef enum {
    RS_PEDAL_MOVE_OFF = 0,
    RS_PEDAL_MOVE_WOW = 1,
    RS_PEDAL_MOVE_VIBRATO = 2,
    RS_PEDAL_MOVE_DOUBLER = 3,
    RS_PEDAL_MOVE_WARPED = 4,
    RS_PEDAL_MOVE_TREMOLO = 5,
    RS_PEDAL_MOVE_COUNT = 6
} rs_pedal_move_mode;

typedef enum {
    RS_PEDAL_DIFF_OFF = 0,
    RS_PEDAL_DIFF_ROOM = 1,
    RS_PEDAL_DIFF_HALL = 2,
    RS_PEDAL_DIFF_ECHO = 3,
    RS_PEDAL_DIFF_COLLAGE = 4,
    RS_PEDAL_DIFF_REVERSE = 5,
    RS_PEDAL_DIFF_COUNT = 6
} rs_pedal_diff_mode;

typedef enum {
    RS_PEDAL_TEXT_OFF = 0,
    RS_PEDAL_TEXT_CASSETTE = 1,
    RS_PEDAL_TEXT_BROKEN = 2,
    RS_PEDAL_TEXT_BITCOLOR = 3,
    RS_PEDAL_TEXT_VINYL = 4,
    RS_PEDAL_TEXT_INTERFERENCE = 5,
    RS_PEDAL_TEXT_COUNT = 6
} rs_pedal_text_mode;

typedef enum {
    RS_PEDAL_SLOT_CHAR = 0,
    RS_PEDAL_SLOT_MOVE = 1,
    RS_PEDAL_SLOT_DIFF = 2,
    RS_PEDAL_SLOT_TEXT = 3,
    RS_PEDAL_SLOT_COUNT = 4
} rs_pedal_slot;

/* 24 permutations of the 4 slots (0..23). Index 0 is default: Char->Move->Diff->Text. */
enum { RS_PEDAL_ORDER_COUNT = 24 };

typedef struct {
    /* 4 slot algorithm selectors (0 = Off, 1..5 = Algorithm) */
    unsigned char_mode;
    unsigned move_mode;
    unsigned diff_mode;
    unsigned text_mode;

    /* Reorderable signal chain permutation index (0..23) */
    unsigned chain_order;

    /* 10 Primary knobs (all normalized 0..1) */
    float char_amount;
    float move_amount;
    float diff_amount;
    float text_amount;
    float mix;
    float tilt;        /* 0.5 = flat, <0.5 = warm/dark, >0.5 = bright */
    float drift;       /* Global flux / instability */
    float sens;        /* Input sensitivity / drive trim (0.5 = unity) */
    float echo_time;   /* Diffusion delay time / predelay */
    float out_level;   /* Output level (0.5 = unity) */

    /* 10 ALT (Secondary) knobs (all normalized 0..1) */
    float char_alt;    /* Character focus / tone */
    float move_alt;    /* Movement rate */
    float diff_alt;    /* Diffusion decay / feedback */
    float text_alt;    /* Texture tone / wear / crush rate */
    float width_alt;   /* Stereo width (0 = mono, 0.5 = normal, 1 = wide) */
    float filter_alt;  /* Master HP/LP sweep (0.5 = open, <0.5 = LP, >0.5 = HP) */
    float noise_alt;   /* Vinyl/tape noise floor level */
    float squash_alt;  /* Master dynamics / compression amount */
    float grain_alt;   /* Collage grain density / pitch shimmer */
    float pad_alt;     /* >=0.5 simulates hardware -12 dB line pad + digital makeup */

    /* Performance switches */
    bool capture;      /* Freeze / loop last captured audio */
    bool bypass;       /* Global bypass */
} rs_pedal_params;

typedef struct rs_pedal_engine rs_pedal_engine;

rs_pedal_params rs_pedal_defaults(void);
void rs_pedal_order_slots(unsigned order_index, unsigned slots[RS_PEDAL_SLOT_COUNT]);
const char *rs_pedal_order_name(unsigned order_index);

rs_pedal_engine *rs_pedal_create(void);
void rs_pedal_destroy(rs_pedal_engine *engine);
bool rs_pedal_prepare(rs_pedal_engine *engine, float sample_rate, bool oversampling);
void rs_pedal_reset(rs_pedal_engine *engine);
bool rs_pedal_set(rs_pedal_engine *engine, const rs_pedal_params *params);

/* Processes arbitrary frame counts in internal 64-frame Daisy-matching chunks. */
void rs_pedal_process(rs_pedal_engine *engine,
                      const float *in_left, const float *in_right,
                      float *out_left, float *out_right,
                      size_t frames);

#endif
