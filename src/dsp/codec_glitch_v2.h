#ifndef RS_CODEC_GLITCH_V2_H
#define RS_CODEC_GLITCH_V2_H
#include <stddef.h>
#include <stdint.h>
typedef struct {uint32_t rng;int active;size_t repeat_length;} rs_codec_glitch_decision_v2;
/* Normalized packet-size control and physical variance, current amount and externally
 * derived transient probability. Decisions occur at packet boundaries. */
int rs_codec_glitch_decide_v2(rs_codec_glitch_decision_v2 *s,float amount,float transient,float packet_control,float variance,size_t packet_frames,size_t capacity);
/* Stereo packet audio state. Buffer capacity, packet/crossfade frame counts and
 * envelope coefficients are supplied after native parameter preparation. */
typedef struct rs_codec_glitch_audio_v2 rs_codec_glitch_audio_v2;
typedef struct {float amount,mix,packet_control,variance,transient_scale,fast_feed,fast_feedback,slow_feed,slow_feedback;size_t packet_frames,crossfade_frames;} rs_codec_glitch_params_v2;
rs_codec_glitch_audio_v2 *rs_codec_glitch_audio_v2_create(size_t capacity,uint32_t left_seed,uint32_t right_seed);
void rs_codec_glitch_audio_v2_destroy(rs_codec_glitch_audio_v2 *s);
int rs_codec_glitch_audio_v2_set(rs_codec_glitch_audio_v2 *s,const rs_codec_glitch_params_v2 *p);
void rs_codec_glitch_audio_v2_reset(rs_codec_glitch_audio_v2 *s);
void rs_codec_glitch_audio_v2_process(rs_codec_glitch_audio_v2 *s,float *left,float *right,size_t frames);

int rs_codec_glitch_prepare_v2(rs_codec_glitch_params_v2 *p,float rate,float packet_ms,size_t capacity);
uint32_t rs_codec_glitch_seed_v2(int seed);
#endif
