#ifndef RS_PATCHBAY_H
#define RS_PATCHBAY_H
/* Native five-slot digit order: Wobble, Distort, Digital, Space, Loss. */
typedef struct {
    unsigned code, slot[5], previous[6], next[6];
} rs_patchbay;
int rs_patchbay_valid(unsigned code);
/* Invalid input leaves the routing plan unchanged. No DSP history resets. */
int rs_patchbay_set(rs_patchbay *state, unsigned code);
/* Resource Echo routing keeps slot four outside the feedback loop. */
unsigned rs_patchbay_loop_order(const rs_patchbay *state, unsigned slots[4]);

typedef struct {
    rs_patchbay routing;
    unsigned requested;
    int length, remaining, applied;
} rs_patchbay_transition;
int rs_patchbay_prepare(rs_patchbay_transition *state, float rate, float anti_click_ms, unsigned order);
int rs_patchbay_request(rs_patchbay_transition *state, unsigned order);
/* Tick before rendering one 64-frame batch; returns one on actual rewire. */
int rs_patchbay_tick(rs_patchbay_transition *state);
void rs_patchbay_gains(const rs_patchbay_transition *state, float gains[64]);

#endif
