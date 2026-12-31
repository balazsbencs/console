#include "curves.h"
#include <math.h>

float retro_scale_fit3(float x, float low, float high, float middle) {
    float range = high - low;
    if (range == 0.0f) return low;
    float ratio = (middle - low) / range;
    float denom = (ratio + ratio + -1.0f) * x + 1.0f - ratio;
    if (denom == 0.0f) return low;
    return ((ratio * x) / denom) * range + low;
}
float retro_scale_log(float x, float low, float high) {
    return expf(logf(high / low) * x) * low;
}
float retro_log_normalize(float value, float low, float high) {
    if (!(value > 0.0f) || !(low > 0.0f) || !(high > 0.0f) || high == low) return 0.0f;
    float x = logf(value / low) / logf(high / low);
    return !(x > 0.0f) ? 0.0f : x > 1.0f ? 1.0f : x;
}
