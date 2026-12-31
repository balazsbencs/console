#ifndef RS_ECHO_DELAY_V2_H
#define RS_ECHO_DELAY_V2_H
/* Native two-stage delay-time smoother. Seconds domain; explicit caller
 * latency is in samples. No graph65-sample tap adjustment is applied here. */
typedef struct {float pole[2],feedback,feed,rate;} rs_echo_delay_v2;
void rs_echo_delay_v2_prepare(rs_echo_delay_v2 *s,float rate,float seconds,float latency);
float rs_echo_delay_v2_tick(rs_echo_delay_v2 *s,float seconds,float latency);
#endif
