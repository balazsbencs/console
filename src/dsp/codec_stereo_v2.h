#ifndef RS_CODEC_STEREO_V2_H
#define RS_CODEC_STEREO_V2_H

#include "codec_channel_v2.h"
#include "codec_glitch_v2.h"

typedef struct rs_codec_stereo_v2 rs_codec_stereo_v2;

typedef struct {
    rs_codec_channel_params_v2 channel;
    rs_codec_glitch_params_v2 packet;
    int packet_enabled;
    float makeup, mix;
} rs_codec_stereo_params_v2;

/* Prepare outside processing. Seeds are supplied by the owning model. The
 * 64-frame timestamp is needed when re-arming the main (0) or Echo (2) phase. */
rs_codec_stereo_v2 *rs_codec_stereo_v2_create(float rate, const unsigned phase_seed[2],
                                             const uint32_t packet_seed[2]);
void rs_codec_stereo_v2_destroy(rs_codec_stereo_v2 *s);
unsigned rs_codec_stereo_v2_latency(const rs_codec_stereo_v2 *s);
int rs_codec_stereo_v2_reset(rs_codec_stereo_v2 *s, unsigned phase, uint32_t timestamp);
int rs_codec_stereo_v2_set(rs_codec_stereo_v2 *s, const rs_codec_stereo_params_v2 *params);
/* Applies cGlitch before Codec, then the native aligned wet/dry arithmetic.
 * Amount gating, fades and mode-dependent host latency belong to the rack. */
void rs_codec_stereo_v2_process(rs_codec_stereo_v2 *s, float *left, float *right, size_t frames);

#endif
