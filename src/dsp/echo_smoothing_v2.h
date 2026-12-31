#ifndef RS_ECHO_SMOOTHING_V2_H
#define RS_ECHO_SMOOTHING_V2_H
/* Native 0x502b10 supplied-context smoother. State requires 22 floats;
 * controls require 15 floats. The caller owns preparation and control mapping. */
float rs_echo_smoothing_v2_tick(float input, float state[22], const float controls[15]);
#endif
