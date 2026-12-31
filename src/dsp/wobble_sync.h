#ifndef RETRO_WOBBLE_SYNC_H
#define RETRO_WOBBLE_SYNC_H
/* Native waveform-dependent sync offset; finite physical warp [.01,.99],
 * morph [0,1], shape 0..11 and positive finite filter ratio (10 Hz / oscillator Hz). Returns success. */
int retro_wobble_sync_offset(unsigned shape, float warp, float morph, float filter_ratio, float *output);
/* Native latency arithmetic with supplied BarSync position/rate numerator,
 * sample duration in seconds and LatencyBefore in samples. */
int retro_wobble_sync_correct_position(double position, double numerator,
    float sample_duration, float latency_samples, double *output);
#endif
