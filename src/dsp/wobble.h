#ifndef RETRO_WOBBLE_H
#define RETRO_WOBBLE_H
#include <stddef.h>
#include "wobble_wave.h"

typedef struct retro_wobble retro_wobble;
/* Original normalized metadata inputs. stereo_phase is a phase offset [0,.4];
   lfo_noise is the external bipolar [-1,1] perturbation input. The original
   macro/Flux graph lives outside this kernel. Calls on one instance serialize. */
typedef struct {
    float wow_depth, flutter_depth, wow_rate, flutter_rate;
    float stereo_phase, mix, lfo_noise, noise_scale, enable;
} retro_wobble_params;

retro_wobble_params retro_wobble_defaults(void);
retro_wobble *retro_wobble_create(void);
void retro_wobble_destroy(retro_wobble *dsp);
int retro_wobble_set(retro_wobble *dsp, const retro_wobble_params *params);
/* Select recovered v2 depth metadata (.6/.12 and .15/.03), maximum Wow
 * depth, gain-compensation operation order, post-warp StereoPhase, waveform
 * smoothing and reversible enable fades. Default
 * off preserves legacy study behavior. Does not select a macro scheduler. */
int retro_wobble_set_v2_controls(retro_wobble *dsp, int enabled);
/* Optional native context activity for the v2-control path. Default active.
 * Supply 0 for a silent context, 1 for active; changes take effect at the next
 * sample and restart the 64-frame control interval. Silent drain blocks force
 * zero input. Full reset preserves the selected activity. No detector is inferred. */
int retro_wobble_set_input_activity(retro_wobble *dsp, int active);
/* Allocation is confined to create/prepare/destroy, never audio processing. */
int retro_wobble_prepare(retro_wobble *dsp, float sample_rate);
/* Study full reset clears delay history as well as native phase/smoothing. */
void retro_wobble_reset(retro_wobble *dsp);
/* Optional v2 waveform controls. Active synced Shapes use recovered Warp/Morph
 * smoothing; free Shapes retain immediate controls. NULL restores Legacy Sine. */
int retro_wobble_set_waveform(retro_wobble *dsp, const retro_wobble_wave_params *params);
/* Optional synced study path on the existing delay engine. Position is in
 * whole notes; numerator is whole notes/second (BPM / 240). Setter anchors
 * transport at the next rendered sample. NULL restores free rates. This
 * composes recovered sync math, not complete v2 model/host lifecycle parity. */
typedef struct {
    unsigned layers;
    float note_period[2], latency_samples;
    double position, numerator;
} retro_wobble_transport;
int retro_wobble_set_transport(retro_wobble *dsp, const retro_wobble_transport *transport);
void retro_wobble_reset_phase(retro_wobble *dsp);
void retro_wobble_reset_smoothing(retro_wobble *dsp);
void retro_wobble_process(retro_wobble *dsp, const float *left, const float *right,
                          float *out_left, float *out_right, size_t frames);
#endif
