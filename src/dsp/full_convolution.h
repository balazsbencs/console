#ifndef RS_FULL_CONVOLUTION_H
#define RS_FULL_CONVOLUTION_H
#include <stddef.h>
typedef struct rs_full_convolution rs_full_convolution;
/* Copies both complete, finite planar impulse responses. Allocation and FFT
 * planning happen here only. Inputs/IRs are at the same sample rate. */
rs_full_convolution *rs_full_convolution_create(const float *left, const float *right, size_t frames);
void rs_full_convolution_destroy(rs_full_convolution *state);
void rs_full_convolution_reset(rs_full_convolution *state);
/* Stereo diagonal FIR, no added buffering latency. Arbitrary frame partitions
 * and corresponding input/output in-place buffers are supported. */
void rs_full_convolution_process(rs_full_convolution *state,
    const float *left, const float *right, float *out_left, float *out_right, size_t frames);
size_t rs_full_convolution_length(const rs_full_convolution *state);
#endif
