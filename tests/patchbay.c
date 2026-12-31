#include "patchbay.h"
#include <assert.h>
#include <string.h>
static unsigned count;
static void permutations(unsigned code, unsigned used, unsigned depth) {
    if (depth < 5) {
        for (unsigned i = 1; i <= 5; ++i) if (!(used & (1u << i)))
            permutations(code * 10 + i, used | (1u << i), depth + 1);
        return;
    }
    rs_patchbay plan; assert(rs_patchbay_set(&plan, code));
    unsigned cursor = 0;
    for (unsigned i = 0; i < 5; ++i) {
        assert(plan.previous[plan.slot[i]] == cursor);
        assert(plan.next[cursor] == plan.slot[i]); cursor = plan.slot[i];
    }
    assert(plan.previous[0] == cursor && plan.next[cursor] == 0);
    unsigned loop[4]; assert(rs_patchbay_loop_order(&plan, loop) == 4);
    for (unsigned i = 0; i < 4; ++i) assert(loop[i] != 4);
    rs_patchbay saved = plan;
    assert(!rs_patchbay_set(&plan, 12344)); assert(!memcmp(&plan, &saved, sizeof(plan)));
    ++count;
}
int main(void) {
    permutations(0, 0, 0); assert(count == 120);
    rs_patchbay_transition t; float gains[64];
    assert(rs_patchbay_prepare(&t, 32000, 8, 12345) && t.length == 2);
    assert(rs_patchbay_request(&t, 54321));
    assert(!rs_patchbay_tick(&t)); rs_patchbay_gains(&t, gains);
    assert(gains[0] == .9921875f && gains[63] == .5f && t.routing.code == 12345);
    assert(!rs_patchbay_tick(&t)); rs_patchbay_gains(&t, gains);
    assert(gains[0] == .4921875f && gains[63] == 0);
    assert(rs_patchbay_tick(&t)); rs_patchbay_gains(&t, gains);
    assert(gains[0] == .0078125f && gains[63] == .5f && t.routing.code == 54321);
    rs_patchbay_transition saved = t;
    assert(!rs_patchbay_request(&t, 12344) && !memcmp(&saved, &t, sizeof(t)));
    assert(!rs_patchbay_valid(0) && !rs_patchbay_valid(123450) && !rs_patchbay_valid(1234));
    assert(!rs_patchbay_set(0,12345)); return 0;
}
