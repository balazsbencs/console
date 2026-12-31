#ifndef RETRO_GRAPH_WAKE_H
#define RETRO_GRAPH_WAKE_H
#include <stddef.h>
#include <stdint.h>
/* Isolated native graph scheduling primitives, not a whole-graph scheduler. */
typedef struct {
    float value;
    uint8_t invert;
    uint8_t polarity_switch;
} rs_graph_gain_term;
float rs_graph_gain_product(const rs_graph_gain_term *terms, size_t count);
/* Returns whether to dispatch a downstream driver and marks the shared link.
 * driver_index == -1 always admits a zero-gain driver. Other indices suppress
 * stable zero only after the previous processed gain also reaches zero. */
int rs_graph_gain_drive(float current, float previous, int driver_index,
                        uint8_t *link_marked);
typedef enum {
    RS_GRAPH_GAIN_NOTIFY_NONE = 0,
    RS_GRAPH_GAIN_NOTIFY_DRIVE = 1,
    RS_GRAPH_GAIN_NOTIFY_TIMESTAMP = 2
} rs_graph_gain_notification;
/* Timestamp notifications preserve the expression cache. Other notifications
 * invalidate it and wake downstream only if the input remains active. */
rs_graph_gain_notification rs_graph_gain_notify(uint8_t *cached,
    uint8_t input_active, int changed_key, int timestamp_key);
typedef enum {
    RS_GRAPH_PORT_PULL = 0,
    RS_GRAPH_PORT_REPLAY = 1,
    RS_GRAPH_PORT_CYCLE_ZERO_ACTIVE = 2
} rs_graph_port_action;
typedef struct {
    int32_t timestamp;
    uint8_t evaluating;
} rs_graph_port_clock;
/* Caller initializes timestamp to an invalid stamp before its first pull. */
rs_graph_port_action rs_graph_port_begin(rs_graph_port_clock *clock,
                                         int32_t timestamp);
void rs_graph_port_end(rs_graph_port_clock *clock);
/* Returned activity is the link's next active flag. Silence does not erase
 * sample memory. Wake-up requires the external graph driver's mark path. */
uint8_t rs_graph_link_activity(float activity);

/* Native cAudioConnectionGain (0x527d30/0x528120) 64-frame stereo ramp +
 * driver mark state. Updates every 2 samples (32 steps per batch) using the
 * native 20 Hz / sample_rate one-pole coefficient. */
typedef struct {
    float previous;
    float coeff;
    int driver_index;
    uint8_t silent_start;
    uint8_t driver_marked;
} rs_graph_gain_conn;

int rs_graph_gain_conn_prepare(rs_graph_gain_conn *c, float sample_rate, int driver_index);
void rs_graph_gain_conn_reset(rs_graph_gain_conn *c, float initial_gain);
/* Applies gain expression value to a 64-sample stereo buffer. Returns output
 * activity (0.0f or nonzero). Updates c->driver_marked according to native
 * zero-gain timestamp continuation semantics. */
float rs_graph_gain_conn_process64(rs_graph_gain_conn *c, float expr_gain,
    float input_activity, float left[64], float right[64]);

/* Merge stereo/mono source into destination 64-sample buffer according to
 * input activity. Returns updated destination activity (0.0f or 1.0f). */
float rs_graph_port_merge64(float dst_left[64], float dst_right[64], float dst_activity,
    const float *src_left, const float *src_right, float src_activity);
#endif
