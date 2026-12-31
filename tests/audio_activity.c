#include "audio_activity.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void) {
    float left[64] = {0}, right[64] = {0};
    assert(rs_audio_activity64(left, right) == 0);
    for (unsigned i = 0; i < 64; ++i) {
        left[i] = 1;
        assert(rs_audio_activity64(left, right) == (i % 4 == 0 ? 1u : 0u));
        left[i] = 0; right[i] = -1;
        assert(rs_audio_activity64(left, right) == (i % 4 == 0 ? 2u : 0u));
        right[i] = 0;
    }
    left[0] = 1e-9f; right[4] = -1e-9f;
    assert(rs_audio_activity64(left, right) == 0);
    left[0] = nextafterf(left[0], INFINITY);
    assert(rs_audio_activity64(left, right) == 1);
    right[4] = -INFINITY;
    assert(rs_audio_activity64(left, right) == 3);
    left[0] = NAN;
    assert(rs_audio_activity64(left, right) == 2);
    assert(rs_audio_activity64(NULL, right) == 0);
    return 0;
}
