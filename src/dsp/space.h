#ifndef RETRO_SPACE_H
#define RETRO_SPACE_H
#include <stddef.h>
typedef struct retro_space retro_space;
/* Physical filter Hz and predelay 0..300 ms; other continuous controls are normalized. */
typedef struct {
    float enable, decay, dampen_hz, soften_hz, level, stereo_detune;
    float stereo_mode, dual_mono, feedbacks, allpass, reverb_mode;
    float pre_delay_ms, pre_wobble_noise, pre_wobble_amount;
} retro_space_params;
retro_space_params retro_space_defaults(void);
retro_space *retro_space_create(void);
void retro_space_destroy(retro_space *s);
int retro_space_set(retro_space *s,const retro_space_params *p);
enum {
    RETRO_SPACE_CLASSIC = 0,
    RETRO_SPACE_TYPE_COUNT = 1
#define SPACE_MODE(...) + 1
#include "space_modes.inc"
#undef SPACE_MODE
};
const char *retro_space_type_name(unsigned type);
int retro_space_prepare_convolution(retro_space *s);
/* Optional complete captured FIR, copied/FFT-prepared outside processing. Requires
 * prepare + prepare_convolution, matching capture/host rate, stretch 1 and decay 1
 * (except fixed-decay modes). No native resampling/fade equivalence is implied.
 * Installs one type; other types retain the existing study path. Prepare clears it.
 * Changing rate/stretch/decay requires clearing and preparing a new compatible FIR.
 * No additional convolution latency. Not safe concurrently with processing. */
int retro_space_prepare_full_ir(retro_space *s, unsigned type, const float *left,
                               const float *right, size_t frames, float capture_rate);
/* Native numeric loader preparation from decoded48k stereo samples; applies
 * current stretch/decay, fade, resampling and normalization before full FIR.
 * Outside audio only. WAV decoding/makeup/async swaps are caller obligations. */
int retro_space_prepare_native_ir(retro_space *s, unsigned type, const float *left,
    const float *right, size_t frames);
/* Adds the configured capture makeup after native numeric normalization. */
int retro_space_prepare_native_capture(retro_space *s, unsigned type, const float *left,
                                      const float *right, size_t frames);
/* Transfer a fresh capture prepared at the same rate. The staging object owns
 * the retired convolution after this call and must be destroyed off audio. */
void retro_space_adopt_capture(retro_space *s, retro_space *staging, unsigned type);
void retro_space_clear_full_ir(retro_space *s);
size_t retro_space_full_ir_length(const retro_space *s, unsigned type);
int retro_space_set_type(retro_space *s, unsigned type);
int retro_space_set_stretch(retro_space *s, float stretch);
int retro_space_prepare(retro_space *s,float rate);
void retro_space_reset(retro_space *s);
void retro_space_reset_smoothing(retro_space *s);
/* Stereo in-place processing; controls latch on a64frame study cadence. */
void retro_space_process(retro_space *s,float *left,float *right,size_t frames);
/* Optional wet stage runs before the dry/wet sum, with the original input as sidechain. */
typedef void (*retro_space_wet_stage)(void *, float *, float *, float, float);
void retro_space_process_wet_stage(retro_space *s, float *left, float *right, size_t frames,
                                   retro_space_wet_stage stage, void *context);
#endif
