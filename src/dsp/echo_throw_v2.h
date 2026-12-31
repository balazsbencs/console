#ifndef RS_ECHO_THROW_V2_H
#define RS_ECHO_THROW_V2_H
#include <stdint.h>
typedef struct {
 float rate,dt;int stage;uint8_t gate,pad[3];float hold,release,mute;
 uint8_t entered,active,rising,pad2;
 float duck,duck_target,duck_step,send,send_target,send_step,ret,ret_target,ret_step;
} rs_echo_throw_v2;
typedef struct {float base_send,throw_send,return_gain,release_scale,hold_seconds;
 uint8_t throw_only,pad[3];float duck_release;} rs_echo_throw_controls_v2;
/* Original control tick only. Caller advances send/return ramps at audio rate. */
void rs_echo_throw_v2_tick(rs_echo_throw_v2 *s,const rs_echo_throw_controls_v2 *p,float trip,int gate);

/* Caller policy recovered at 0x4ff028: rate is audio rate, control_dt is
 * 64/rate. Gate requires two consecutive positive control observations. */
void rs_echo_throw_v2_prepare(rs_echo_throw_v2 *s,float rate);
void rs_echo_throw_v2_control(rs_echo_throw_v2 *s,float trip,int gate,
 int *previous_gate,int throw_only,float gain,float repeats,float level,float release);
void rs_echo_throw_v2_audio_tick(rs_echo_throw_v2 *s);

#endif
