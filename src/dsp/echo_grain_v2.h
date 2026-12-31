#ifndef RS_ECHO_GRAIN_V2_H
#define RS_ECHO_GRAIN_V2_H
#include <stdint.h>
typedef struct {
 uint8_t active,pad[3];
 float rate,offset,phase,duration;
 uint8_t inverted,reserved[3];
 float phase_step,inverse_duration,pan[4];
} rs_echo_grain_v2;
typedef struct {const float *samples; uint32_t mask,head,unwritten;} rs_echo_ring_v2;
/* Exact original supplied-context reader. Output untouched when deactivated,
 * matching original caller's zero-initialized accumulators. Inverted byte is
 * stored by scheduler but not read by this kernel. */
void rs_echo_grain_v2_read(rs_echo_grain_v2 *s,const rs_echo_ring_v2 *l,
 const rs_echo_ring_v2 *r,float *out_l,float *out_r,float delay_l,float delay_r,
 float playback,float max_delay);
/* Native scheduler state layout, supplied normalized random range and controls. */
typedef struct {
 rs_echo_grain_v2 grain[10]; uint32_t random[624]; uint64_t index;
 float random_low,random_high; uint64_t voices;
 float spread_fraction,interval,invert_probability,rate,max_delay,elapsed;
} rs_echo_scheduler_v2;
void rs_echo_scheduler_v2_tick(rs_echo_scheduler_v2 *s,const rs_echo_ring_v2 *l,
 const rs_echo_ring_v2 *r,float *out_l,float *out_r,float dl,float dr,float playback);

#endif
