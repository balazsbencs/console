#include "patchbay.h"
#include <math.h>
int rs_patchbay_valid(unsigned code) {
    unsigned mask = 0;
    for (unsigned i = 0; i < 5; ++i) {
        unsigned digit = code % 10; code /= 10;
        if (digit < 1 || digit > 5 || (mask & (1u << digit))) return 0;
        mask |= 1u << digit;
    }
    return code == 0;
}
int rs_patchbay_set(rs_patchbay *s, unsigned code) {
    if (!s || !rs_patchbay_valid(code)) return 0;
    rs_patchbay plan = {.code = code};
    for (unsigned i = 5; i > 0; --i) { plan.slot[i - 1] = code % 10; code /= 10; }
    unsigned before = 0;
    for (unsigned i = 0; i < 5; ++i) {
        plan.previous[plan.slot[i]] = before;
        plan.next[before] = plan.slot[i];
        before = plan.slot[i];
    }
    plan.previous[0] = before;
    *s = plan;
    return 1;
}
unsigned rs_patchbay_loop_order(const rs_patchbay *s, unsigned slots[4]) {
    if (!s || !slots || !rs_patchbay_valid(s->code)) return 0;
    unsigned count = 0;
    for (unsigned i = 0; i < 5; ++i) if (s->slot[i] != 4) slots[count++] = s->slot[i];
    return count;
}
int rs_patchbay_prepare(rs_patchbay_transition *s, float rate, float ms, unsigned order) {
    if (!s || !isfinite(rate) || rate < 1000 || rate > 1536000 || !isfinite(ms) || ms < 0 || ms > 1000 ||
        !rs_patchbay_valid(order)) return 0;
    *s = (rs_patchbay_transition){.requested = order, .applied = 1,
        .length = (int)ceilf((rate * ms) / 128000.0f)};
    return rs_patchbay_set(&s->routing, order);
}
int rs_patchbay_request(rs_patchbay_transition *s, unsigned order) {
    if (!s || !rs_patchbay_valid(order)) return 0;
    s->requested = order;
    if (order != s->routing.code && s->applied) {
        s->applied = 0;
        s->remaining = s->length - s->remaining + 1;
    }
    return 1;
}
int rs_patchbay_tick(rs_patchbay_transition *s) {
    if (!s) return 0;
    if (s->remaining > 0) --s->remaining;
    if (!s->applied && s->remaining <= 0) {
        int changed = s->routing.code != s->requested;
        (void)rs_patchbay_set(&s->routing, s->requested);
        s->applied = 1; s->remaining = s->length;
        return changed;
    }
    return 0;
}
void rs_patchbay_gains(const rs_patchbay_transition *s, float gains[64]) {
    if (!s || !gains) return;
    float a = 1, b = 1;
    if (s->remaining > 0 && s->length > 0) {
        a = (float)s->remaining / (float)s->length;
        b = (float)(s->remaining - 1) / (float)s->length;
        if (s->applied) { a = 1.0f - a; b = 1.0f - b; }
    }
    for (unsigned i = 0; i < 64; ++i)
        gains[i] = ((float)(i + 1) * .015625f) * (b - a) + a;
}
