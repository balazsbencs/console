#include "graph_wake.h"
#include <assert.h>
#include <math.h>
int main(void) {
    rs_graph_gain_term terms[] = {{0.25f,0,0},{0.5f,1,0},{0.5f,0,1}};
    assert(rs_graph_gain_product(terms,3) == -0.125f);
    uint8_t marked = 0;
    assert(!rs_graph_gain_drive(0,0,4,&marked));
    assert(rs_graph_gain_drive(0,0,-1,&marked));
    assert(!rs_graph_gain_drive(1,1,-1,&marked));
    marked = 0;
    assert(rs_graph_gain_drive(0,1,4,&marked));
    marked = 0;
    assert(rs_graph_gain_drive(NAN,0,4,&marked));
    uint8_t cached = 1;
    assert(rs_graph_gain_notify(&cached,1,7,7) == RS_GRAPH_GAIN_NOTIFY_TIMESTAMP);
    assert(cached == 1);
    assert(rs_graph_gain_notify(&cached,1,8,7) == RS_GRAPH_GAIN_NOTIFY_DRIVE);
    assert(cached == 0);
    cached = 1;
    assert(rs_graph_gain_notify(&cached,0,8,7) == RS_GRAPH_GAIN_NOTIFY_NONE);
    assert(cached == 0);
    rs_graph_port_clock clock = {-1,0};
    assert(rs_graph_port_begin(&clock,64) == RS_GRAPH_PORT_PULL);
    assert(rs_graph_port_begin(&clock,64) == RS_GRAPH_PORT_CYCLE_ZERO_ACTIVE);
    rs_graph_port_end(&clock);
    assert(rs_graph_port_begin(&clock,64) == RS_GRAPH_PORT_REPLAY);
    assert(rs_graph_port_begin(&clock,128) == RS_GRAPH_PORT_PULL);
    assert(!rs_graph_link_activity(-0.0f));
    assert(rs_graph_link_activity(NAN));
    /* Native cAudioConnectionGain 64-sample ramp + driver mark + port merge. */
    rs_graph_gain_conn gc;
    assert(rs_graph_gain_conn_prepare(&gc, 48000.0f, 1));
    rs_graph_gain_conn_reset(&gc, 1.0f);
    float l[64], r[64], dl[64], dr[64];
    for (unsigned i = 0; i < 64; ++i) { l[i] = 1.0f; r[i] = -0.5f; dl[i] = 0.25f; dr[i] = 0.75f; }
    /* Steady gain 1.0 passes through and clears driver_marked. */
    assert(rs_graph_gain_conn_process64(&gc, 1.0f, 1.0f, l, r) == 1.0f);
    assert(gc.driver_marked == 0 && l[0] == 1.0f && r[63] == -0.5f);
    /* Mid-stream switch to 0.0 ramps smoothly every 2 samples. */
    assert(rs_graph_gain_conn_process64(&gc, 0.0f, 1.0f, l, r) == 1.0f);
    assert(l[0] == l[1] && l[2] < l[0] && l[63] > 0.0f && l[63] < 1.0f);
    /* Repeated zero-target batches eventually snap to 0 and mark driver for continuation. */
    float out_act = 1.0f;
    for (unsigned b = 0; b < 200 && out_act != 0.0f; ++b) {
        for (unsigned i = 0; i < 64; ++i) { l[i] = 1.0f; r[i] = -0.5f; }
        out_act = rs_graph_gain_conn_process64(&gc, 0.0f, 1.0f, l, r);
    }
    assert(out_act == 0.0f && gc.driver_marked == 1);
    /* Silent input clears driver_marked and resets previous to 0. */
    assert(rs_graph_gain_conn_process64(&gc, 0.0f, 0.0f, l, r) == 0.0f);
    assert(gc.driver_marked == 0 && gc.previous == 0.0f);
    /* Port merge: inactive dst takes active src, active + active sums. */
    float ml[64], mr[64];
    float ma = rs_graph_port_merge64(ml, mr, 0.0f, dl, dr, 1.0f);
    assert(ma == 1.0f && ml[0] == 0.25f && mr[63] == 0.75f);
    ma = rs_graph_port_merge64(ml, mr, ma, dl, NULL, 1.0f);
    assert(ma == 1.0f && ml[0] == 0.5f && mr[63] == 1.0f);
    return 0;
}
