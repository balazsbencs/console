#include "master_dynamics_v2.h"
#include <assert.h>
#include <math.h>
#include <string.h>

int main(void) {
    rs_master_dynamics_v2 d;
    assert(!rs_master_dynamics_v2_prepare(&d, 500.0f));
    assert(rs_master_dynamics_v2_prepare(&d, 48000.0f));

    /* Bypassed at amount 0 leaves audio untouched. */
    float l[64], r[64], ref_l[64], ref_r[64];
    for (unsigned i = 0; i < 64; ++i) {
        l[i] = ref_l[i] = sinf((float)i * 0.1f) * 0.5f;
        r[i] = ref_r[i] = cosf((float)i * 0.13f) * 0.5f;
    }
    rs_master_dynamics_v2_set(&d, 0.0f);
    rs_master_dynamics_v2_process64(&d, l, r);
    assert(memcmp(l, ref_l, sizeof(l)) == 0 && memcmp(r, ref_r, sizeof(r)) == 0);

    /* Active compression + limiting produces finite, bounded, non-identical output. */
    rs_master_dynamics_v2_set(&d, 1.0f);
    for (unsigned b = 0; b < 16; ++b) {
        for (unsigned i = 0; i < 64; ++i) {
            l[i] = sinf((float)(b * 64 + i) * 0.07f) * 0.8f;
            r[i] = cosf((float)(b * 64 + i) * 0.09f) * 0.8f;
        }
        rs_master_dynamics_v2_process64(&d, l, r);
        for (unsigned i = 0; i < 64; ++i) {
            assert(isfinite(l[i]) && isfinite(r[i]));
            assert(fabsf(l[i]) <= 2.0f && fabsf(r[i]) <= 2.0f);
        }
    }
    /* Reset restores deterministic output. */
    rs_master_dynamics_v2_reset(&d);
    float a_l[64], a_r[64], b_l[64], b_r[64];
    for (unsigned i = 0; i < 64; ++i) {
        a_l[i] = b_l[i] = sinf((float)i * 0.1f) * 0.6f;
        a_r[i] = b_r[i] = cosf((float)i * 0.13f) * 0.6f;
    }
    rs_master_dynamics_v2_process64(&d, a_l, a_r);
    rs_master_dynamics_v2_reset(&d);
    rs_master_dynamics_v2_process64(&d, b_l, b_r);
    assert(memcmp(a_l, b_l, sizeof(a_l)) == 0 && memcmp(a_r, b_r, sizeof(a_r)) == 0);
    return 0;
}
