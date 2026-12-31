#include "audio_activity.h"
#include <math.h>

uint32_t rs_audio_activity64(const float left[64], const float right[64]) {
    if (!left || !right) return 0;
    const float *channels[] = {left, right};
    uint32_t mask = 0;
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned i = 0; i < 64; i += 4)
            if (fabsf(channels[c][i]) > 9.999999717180685e-10f) {
                mask |= 1u << c;
                break;
            }
    return mask;
}
