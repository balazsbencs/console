#include "magnetic_v2.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void) {
    enum { N = 2048 };
    float a[2][N], b[2][N];
    rs_magnetic_v2 *s = rs_magnetic_v2_create(); assert(s);
    rs_magnetic_v2_params p = rs_magnetic_v2_defaults();
    p.depth = .4f; p.wear_depth = .3f; p.enabled = 1; p.filter_xfade = .5f;
    assert(rs_magnetic_v2_set(s, &p)); assert(rs_magnetic_v2_prepare(s, 48000));
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < N; ++i)
        a[c][i] = b[c][i] = sinf((float)i * .071f) * .3f;
    assert(rs_magnetic_v2_process(s, a[0], a[1], N, 1));
    rs_magnetic_v2_reset(s);
    for (unsigned i = 0; i < N;) {
        unsigned n = i % 53 + 1; if (n > N-i) n = N-i;
        assert(rs_magnetic_v2_process(s, b[0]+i, b[1]+i, n, 1)); i += n;
    }
    assert(!memcmp(a, b, sizeof(a)));
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < N; ++i) assert(isfinite(a[c][i]));
    rs_magnetic_v2_destroy(s); return 0;
}
