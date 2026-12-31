#include "space_internal.h"
#include "space_ir_v2.h"
#include <math.h>
#include <stdlib.h>
#include <stdbool.h>
static const size_t offsets[14] = {0x108, 0x140, 0x178, 0x218, 0x2b8, 0x2f0, 0x328,
                                   0x360, 0x398, 0x3d0, 0x408, 0x440, 0x4e0, 0x518};
static float clamp(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float get(retro_space *s, size_t o) {
    SPACE_B(s, o + 0x2c) = 1;
    return SPACE_F(s, o + 0x30);
}
retro_space_params retro_space_defaults(void) {
    return (retro_space_params){1, .8f, 0, 22050, .15f, 0, 0, 0, 1, 1, 1, .01f, 0, 0};
}
int retro_space_set(retro_space *s, const retro_space_params *p) {
    if (!s || !p)
        return 0;
    float v[14];
    memcpy(v, p, sizeof(v));
    for (unsigned i = 0; i < 14; i++) {
        float hi = (i == 2 || i == 3) ? 22050 : i == 11 ? 300 : 1, lo = i == 12 ? -1 : 0;
        if (!isfinite(v[i]) || v[i] < lo || v[i] > hi)
            return 0;
        if ((i == 0 || i == 6 || i == 7 || i == 8 || i == 9 || i == 10) && v[i] != 0 && v[i] != 1)
            return 0;
    }
    if (s->full_ir && !s->full_ir_fixed_decay && p->decay != s->full_ir_decay &&
        (s->type == s->full_ir_type || s->active_type == s->full_ir_type))
        return 0;
    s->p = *p;
    return 1;
}
static void cache(retro_space *s) {
    float v[14];
    memcpy(v, &s->p, sizeof(v));
    for (unsigned i = 0; i < 14; i++) {
        size_t o = offsets[i];
        int scaled = i == 2 || i == 3 || i == 11;
        size_t value = o + (scaled ? 0x9c : 0x30), dirty = o + (scaled ? 0x94 : 0x2c);
        if (SPACE_F(s, value) != v[i])
            SPACE_B(s, dirty) = 0;
        SPACE_F(s, value) = v[i];
        SPACE_B(s, dirty + 1) = 1;
    }
}
static void invalidate_controls(retro_space *s) {
    for (unsigned i = 0; i < 14; i++) {
        size_t o = offsets[i];
        SPACE_B(s, o + ((i == 2 || i == 3 || i == 11) ? 0x94 : 0x2c)) = 0;
    }
}
retro_space *retro_space_create(void) {
    retro_space *s = calloc(1, sizeof(*s));
    if (s) {
        s->p = retro_space_defaults();
        s->stretch = 1;
    }
    return s;
}
int retro_space_set_stretch(retro_space *s, float stretch) {
    if (!s || !isfinite(stretch) || stretch < .5f || stretch > 2)
        return 0;
    if (s->full_ir && stretch != s->full_ir_stretch &&
        (s->type == s->full_ir_type || s->active_type == s->full_ir_type))
        return 0;
    s->stretch = stretch;
    return 1;
}
int retro_space_prepare_convolution(retro_space *s) {
    if (!s || !s->rate)
        return 0;
#ifdef RS_REFERENCE_SPACE
    unsigned capacity = (unsigned)ceil(2.0 * RS_SPACE_REF_LAST_FRAME * s->rate / 48000) + 2;
#else
    unsigned capacity = (unsigned)ceilf(2.4f * s->rate) + 2;
#endif
    float *history = realloc(s->ir_history, 2 * capacity * sizeof(float));
    if (!history)
        return 0;
    s->ir_history = history;
    s->ir_capacity = capacity;
    rs_full_convolution_reset(s->full_ir);
    s->ir_head = s->ir_valid = 0;
    return 1;
}

int retro_space_set_type(retro_space *s, unsigned type) {
    if (!s || type >= RETRO_SPACE_TYPE_COUNT || (type && !s->ir_capacity))
        return 0;
    if (s->full_ir && type == s->full_ir_type &&
        (s->stretch != s->full_ir_stretch || (!s->full_ir_fixed_decay && s->p.decay != s->full_ir_decay)))
        return 0;
    s->type = type;
    return 1;
}

static void reset_ir(retro_space *s) {
    s->ir_head = s->ir_valid = 0;
    rs_full_convolution_reset(s->full_ir);
    memset(s->ir_low, 0, sizeof(s->ir_low));
    memset(s->ir_high, 0, sizeof(s->ir_high));
}

#ifndef RS_REFERENCE_SPACE
static float ir_random(uint32_t *state) {
    *state = *state * 1664525u + 1013904223u;
    return (float)(*state >> 8) * 0x1p-24f;
}

#endif

static const struct {
    const char *name;
    bool fixed_decay, spring;
    float onset, duration, damping, gain_db;
} space_modes[] = {
#define SPACE_MODE(name, file, gain, fixed, onset, duration, damping, spring) \
    {name, fixed, spring, onset, duration, damping, gain},
#include "space_modes.inc"
#undef SPACE_MODE
};
#ifdef RS_REFERENCE_SPACE
_Static_assert(sizeof(reference_space_ir) / sizeof(*reference_space_ir) == RETRO_SPACE_TYPE_COUNT - 1,
               "Space reference table must cover every convolution type");
#endif

const char *retro_space_type_name(unsigned type) {
    if (type >= RETRO_SPACE_TYPE_COUNT)
        return NULL;
    return type ? space_modes[type - 1].name : "Classic";
}

void retro_space_clear_full_ir(retro_space *s) {
    if (!s) return;
    rs_full_convolution_destroy(s->full_ir);
    s->full_ir = NULL;
    s->full_ir_type = 0;
    reset_ir(s);
}

size_t retro_space_full_ir_length(const retro_space *s, unsigned type) {
    return s && s->full_ir_type == type ? rs_full_convolution_length(s->full_ir) : 0;
}

int retro_space_prepare_full_ir(retro_space *s, unsigned type, const float *left,
                               const float *right, size_t frames, float capture_rate) {
    if (!s || !s->rate || !s->ir_capacity || !type || type >= RETRO_SPACE_TYPE_COUNT ||
        !isfinite(capture_rate) || capture_rate != s->rate || s->stretch != 1 ||
        (!space_modes[type - 1].fixed_decay && s->p.decay != 1))
        return 0;
    rs_full_convolution *prepared = rs_full_convolution_create(left, right, frames);
    if (!prepared) return 0;
    rs_full_convolution_destroy(s->full_ir);
    s->full_ir = prepared;
    s->full_ir_type = type;
    s->full_ir_gain = 1;
    s->full_ir_fixed_decay = space_modes[type - 1].fixed_decay;
    s->full_ir_stretch = s->stretch; s->full_ir_decay = s->p.decay;
    reset_ir(s);
    return 1;
}

static int prepare_native_capture(retro_space *s, unsigned type, const float *left,
                                  const float *right, size_t frames, bool use_makeup) {
    if (!s || !s->rate || !s->ir_capacity || !type || type >= RETRO_SPACE_TYPE_COUNT) return 0;
    float end = space_modes[type - 1].fixed_decay ? 1 : .04f + .96f * s->p.decay;
    rs_space_ir_v2 capture = {0};
    if (!rs_space_ir_v2_prepare(&capture, left, right, frames, s->rate, s->stretch, 0, end)) return 0;
    rs_full_convolution *prepared = rs_full_convolution_create(capture.pcm, capture.pcm + capture.frames, capture.frames);
    rs_space_ir_v2_clear(&capture);
    if (!prepared) return 0;
    rs_full_convolution_destroy(s->full_ir); s->full_ir = prepared; s->full_ir_type = type;
    s->full_ir_gain = use_makeup ? powf(10, space_modes[type - 1].gain_db * .05f) : 1;
    s->full_ir_fixed_decay = space_modes[type - 1].fixed_decay;
    s->full_ir_stretch = s->stretch; s->full_ir_decay = s->p.decay;
    reset_ir(s); return 1;
}

int retro_space_prepare_native_ir(retro_space *s, unsigned type, const float *left,
                                  const float *right, size_t frames) {
    return prepare_native_capture(s, type, left, right, frames, false);
}

int retro_space_prepare_native_capture(retro_space *s, unsigned type, const float *left,
                                       const float *right, size_t frames) {
    return prepare_native_capture(s, type, left, right, frames, true);
}

void retro_space_adopt_capture(retro_space *s, retro_space *staging, unsigned type) {
    if (!s || !staging || type >= RETRO_SPACE_TYPE_COUNT)
        return;
    rs_full_convolution *old = s->full_ir;
    s->full_ir = staging->full_ir;
    staging->full_ir = old;
    s->full_ir_type = staging->full_ir_type;
    s->full_ir_fixed_decay = staging->full_ir_fixed_decay;
    s->full_ir_decay = staging->full_ir_decay;
    s->full_ir_stretch = staging->full_ir_stretch;
    s->full_ir_gain = staging->full_ir_gain;
    s->p.decay = staging->p.decay;
    s->stretch = staging->stretch;
    if (!type || !s->active_type)
        s->started = false;
    s->type = s->active_type = type;
    s->type_gain = 1;
    s->ir_stretch = 0;
    s->ir_head = s->ir_valid = 0;
    memset(s->ir_low, 0, sizeof(s->ir_low));
    memset(s->ir_high, 0, sizeof(s->ir_high));
}

static void set_ir_taps(retro_space *s) {
    const unsigned mode = s->active_type - 1;
    const float decay = space_modes[mode].fixed_decay ? 1 : s->p.decay;
    const float end = .04f + .96f * decay;
#ifdef RS_REFERENCE_SPACE
    const rs_space_ir_tap *source = reference_space_ir[mode];
    const float last = source[RS_SPACE_IR_TAPS - 1].delay;
    for (unsigned i = 0; i < RS_SPACE_IR_TAPS; ++i) {
        rs_space_ir_tap *tap = &s->ir_taps[i];
        tap->delay = (float)((double)source[i].delay * s->stretch * s->rate / 48000);
        const float position = (float)source[i].delay / last;
        const float fade = decay >= 1 ? 1 :
            (position > end ? 0 : expf(-4 * position * (1 / end - 1)));
        for (unsigned c = 0; c < 2; ++c)
            tap->gain[c] = source[i].gain[c] * fade;
    }
#else
    const float onset = space_modes[mode].onset;
    const float duration = space_modes[mode].duration;
    uint32_t seed = 41u + mode * 261u;
    for (unsigned i = 0; i < RS_SPACE_IR_TAPS; ++i) {
        const float u = (i + .75f * ir_random(&seed)) / RS_SPACE_IR_TAPS;
        const float position = onset + (duration - onset) * u * u;
        rs_space_ir_tap *tap = &s->ir_taps[i];
        tap->delay = position * s->stretch * s->rate;
        const float fade = u * u > end ? 0 : expf(-space_modes[mode].damping * u * u / end);
        for (unsigned c = 0; c < 2; ++c) {
            const float random = 2 * ir_random(&seed) - 1;
            const float spring = space_modes[mode].spring ? cosf(position * (c ? 421 : 477)) : 1;
            tap->gain[c] = .42f * fade * random * spring;
        }
    }
#endif
}

static void process_ir(retro_space *s, const float input[2], float output[2]) {
    const unsigned head = s->ir_head, capacity = s->ir_capacity;
    float full[2];
    const bool use_full = s->full_ir && s->active_type == s->full_ir_type;
    if (use_full)
        rs_full_convolution_process(s->full_ir, input, input + 1, full, full + 1, 1);
    for (unsigned c = 0; c < 2; ++c) {
        float sum = use_full ? full[c] : 0;
        if (!use_full) {
            float *history = s->ir_history + c * capacity;
            history[head] = input[c];
            for (unsigned i = 0; i < RS_SPACE_IR_TAPS; ++i) {
                const rs_space_ir_tap *tap = &s->ir_taps[i];
                const unsigned whole = (unsigned)tap->delay;
                if (whole > s->ir_valid)
                    break;
                const float fraction = tap->delay - whole;
                const unsigned read = head >= whole ? head - whole : head + capacity - whole;
                const unsigned previous = read ? read - 1 : capacity - 1;
                const float a = history[read];
                const float b = whole < s->ir_valid ? history[previous] : 0;
                sum += tap->gain[c] * (a + fraction * (b - a));
            }
        }
        s->ir_low[c] += s->ir_low_feed * (sum - s->ir_low[c]);
        sum -= s->ir_low[c];
        s->ir_high[c] += s->ir_high_feed * (sum - s->ir_high[c]);
        output[c] = use_full ? s->ir_high[c] * s->full_ir_gain : s->ir_high[c];
    }
    if (++s->ir_head == capacity)
        s->ir_head = 0;
    if (s->ir_valid < capacity - 1)
        ++s->ir_valid;
}

void retro_space_destroy(retro_space *s) {
    if (s) {
        rs_full_convolution_destroy(s->full_ir);
        free(s->ir_history);
        rs_space_free_state(s);
        free(s);
    }
}
void retro_space_reset_smoothing(retro_space *s) {
    if (!s)
        return;
    cache(s);
    float x = SPACE_F(s, 0x4dc) * .001f * s->rate;
    SPACE_F(s, 0x1138) = SPACE_F(s, 0x1134) = x;
    SPACE_B(s, 0x610) = 1;
}
int retro_space_prepare(retro_space *s, float rate) {
    if (!s || !isfinite(rate) || rate < 1000 || rate > 1536000)
        return 0;
    cache(s);
    if (!rs_space_prepare_state(s, rate))
        return 0;
    retro_space_clear_full_ir(s);
    s->rate = rate;
    s->ir_stretch = 0;
    s->active_type = s->type;
    s->type_gain = 1;
    s->started = false;
    reset_ir(s);
    invalidate_controls(s);
    s->remaining = 0;
    return 1;
}
void retro_space_reset(retro_space *s) {
    if (s && s->rate) {
        reset_ir(s);
        s->active_type = s->type;
        s->ir_stretch = 0;
        s->type_gain = 1;
        s->started = false;
        cache(s);
        rs_space_rewind_state(s);
        invalidate_controls(s);
        s->remaining = 0;
    }
}
/* cDelay::SetLength 0x1ba7d0 and numerical Reset 0x1c1670/0x3614b0. */
static void length(retro_space *s, size_t b, int n) {
    int cap = (int)SPACE_U(s, b + 8);
    if (n < 1)
        n = 1;
    if (n > cap)
        n = cap;
    SPACE_U(s, b + 12) = (uint32_t)n;
    float *p = rs_space_pointer(s, b + 16);
    rs_space_store_pointer(s, b + 24, p + n - 1);
    rs_space_store_pointer(s, b + 32, p);
    memset(p, 0, (size_t)n * 4);
}
/* cLFO::Sine 0x135330; preserve quadrant/polynomial rounding. */
static float sine(float phase) {
    float x;
    int neg = phase >= .5f;
    if (phase < .5f)
        x = phase < .25f ? .25f - phase : phase + -.25f;
    else
        x = phase < .75f ? .75f - phase : phase + -.75f;
    x *= x;
    return ((57.34150695800781f * x + -19.564743041992188f) * x + .9988061785697937f) *
           (neg ? -1.0011951923370361f : 1.0011951923370361f);
}
/* The original left/right cubic tails multiply fraction/2 in different orders. */
static float cubic(retro_space *s, unsigned c, float delay) {
    size_t b = 0x5e0 + c * 16;
    float *p = rs_space_pointer(s, b);
    unsigned mask = SPACE_U(s, b + 8), i = SPACE_U(s, b + 12) - (int)delay;
    float f = delay - (float)(int)delay, a = p[(i + 1) & mask], b0 = p[i & mask],
          d = p[(i - 1) & mask], e = p[(i - 2) & mask];
    float q = (b0 * 3 + (e - d * 3)) - a;
    float r = (d * 4 + (b0 * -5 + (a + a))) - e;
    float y = (q * f + r) * f + (d - a);
    return c ? (f * .5f) * y + b0 : (y * f) * .5f + b0;
}
/* cResoXBlock::processAudio 0x35c900: controls advance once per64frames. */
static void begin(retro_space *s) {
    cache(s);
    s->remaining = 64;
    s->batch_int[0] = 0;
    if (!SPACE_B(s, 0x134) && get(s, 0x108) < .5f)
        rs_space_clear_state(s);
    if (!SPACE_B(s, 0x2e4)) {
        float x = get(s, 0x2b8);
        x = (x * .15f) / ((x * -.7f + 1) + -.15f);
        SPACE_F(s, 0x648) = x;
        SPACE_F(s, 0x654) = cosf(x * 1.5707964f);
        SPACE_F(s, 0x658) = sinf(x * 1.5707964f) * .2f;
        if (x == 0)
            rs_space_clear_state(s);
    }
    if (get(s, 0x108) <= .5f || get(s, 0x2b8) <= 0) {
        s->batch_int[0] = 1;
        s->active_type = s->type;
        s->ir_stretch = 0;
        s->type_gain = 1;
        reset_ir(s);
        return;
    }
    if (!s->started || (s->type != s->active_type && s->type_gain == 0)) {
        s->active_type = s->type;
        reset_ir(s);
        rs_space_clear_state(s);
        s->ir_stretch = 0;
        s->started = true;
    }
    if (s->active_type) {
        if (s->ir_stretch != s->stretch || s->ir_decay != s->p.decay) {
            set_ir_taps(s);
            s->ir_stretch = s->stretch;
            s->ir_decay = s->p.decay;
        }
        s->ir_low_feed = 1 - expf(-6.2831855f * fminf(.49f, s->p.dampen_hz / s->rate));
        s->ir_high_feed = s->p.soften_hz >= 22050 ? 1 :
            1 - expf(-6.2831855f * fminf(.49f, s->p.soften_hz / s->rate));
    }
    if (!SPACE_B(s, 0x31c) || !SPACE_B(s, 0x354) || !SPACE_B(s, 0x434) || SPACE_B(s, 0x651) ||
        s->stretch != s->active_stretch) {
        s->active_stretch = s->stretch;
        SPACE_B(s, 0x651) = 0;
        float spread = (get(s, 0x328) == 1 && get(s, 0x408) == 1) ? 1.f : 0.f;
        float det = get(s, 0x2f0) * spread;
        for (unsigned c = 0; c < 2; c++)
            for (unsigned n = 0; n < 12; n++) {
                size_t b = 0x8e0 + c * 0x428 + n * 0x48;
                float note = c ? (float)(23 + n) - det : det + (float)(23 + n);
                float f = (float)((exp2(((double)note + -69.0) / 12.0) * 440.0) / (double)s->rate);
                float len = (1.f / f) * s->active_stretch;
                SPACE_F(s, b + 0x38) = len;
                length(s, b, (int)(len + .5f));
            }
        static const float times[4] = {.0126077095f, .01f, .0077324263f, .0051020407f};
        for (unsigned c = 0; c < 2; c++)
            for (unsigned n = 0; n < 4; n++)
                length(
                    s, 0xc48 + c * 0x428 + n * 0x30,
                    (int)(((spread * .0005215419f) * (c ? .5f : -.5f) + times[n]) * s->rate * s->active_stretch + .5f));
        SPACE_F(s, 0x644) = -1;
    }
    float decay = get(s, 0x140);
    if (decay != SPACE_F(s, 0x644)) {
        SPACE_F(s, 0x644) = decay;
        float db = (decay - 1) * 48;
        for (unsigned c = 0; c < 2; c++)
            for (unsigned n = 0; n < 12; n++) {
                size_t b = 0x8e0 + c * 0x428 + n * 0x48;
                SPACE_F(s, b + 0x3c) = powf(10, (db / (s->rate / SPACE_F(s, b + 0x38))) / 20);
            }
    }
    float target = get(s, 0x518) * 16384, cur = SPACE_F(s, 0x604);
    if (SPACE_B(s, 0x610)) {
        cur = target;
        SPACE_B(s, 0x610) = 0;
    } else if (cur != target) {
        float delta = (target - cur) * SPACE_F(s, 0x608), sign = delta < 0 ? -1.f : 1.f,
              d = delta * sign;
        cur = d < SPACE_F(s, 0x600) ? target : cur + sign * fminf(SPACE_F(s, 0x60c), d);
    }
    SPACE_F(s, 0x604) = cur;
    s->batch[0] = cur * 6.103515625e-05f;
    for (unsigned c = 0; c < 2; c++) {
        size_t param = c ? 0x218 : 0x178, b = c ? 0x67c : 0x668;
        float f = clamp(SPACE_F(s, param + 0x9c) / s->rate, 0, SPACE_F(s, b + 4));
        if (!SPACE_B(s, param + 0x94) && f != SPACE_F(s, b)) {
            float pole = expf(f * -6.2831855f);
            SPACE_F(s, b) = f;
            SPACE_F(s, b + 8) = 1 - pole;
            SPACE_F(s, b + 12) = (pole + 1) * .5f;
            SPACE_F(s, b + 16) = pole;
        }
    }
    float wet = SPACE_F(s, 0x658), old = SPACE_F(s, 0x660);
    int ramp = wet != old && old >= 0;
    s->batch[1] = ramp ? SPACE_F(s, 0x65c) : SPACE_F(s, 0x654);
    s->batch[2] = ramp ? old : wet;
    s->batch[3] = ramp ? SPACE_F(s, 0x654) - s->batch[1] : 0;
    s->batch[4] = ramp ? wet - old : 0;
    SPACE_F(s, 0x65c) = SPACE_F(s, 0x654);
    SPACE_F(s, 0x660) = wet;
    s->batch_int[1] = get(s, 0x328) != 0;
    s->batch_int[2] = get(s, 0x360) == 1;
    s->batch_int[3] = get(s, 0x408) == 1 && get(s, 0x3d0) == 1;
    s->batch[5] = SPACE_F(s, 0x640);
    s->batch[6] = 0;
    if (s->batch[0] != 0) {
        float amp = (float)(int32_t)SPACE_U(s, 0x5d8) * s->batch[0] * .5f;
        SPACE_F(s, 0x640) = amp;
        s->batch[6] = (amp - s->batch[5]) * .015625f;
    }
    s->batch[7] = clamp(get(s, 0x4e0), 0, 1);
    s->batch[8] = -2;
    float pred = SPACE_F(s, 0x114c) * SPACE_F(s, 0x1138) +
                 ((SPACE_F(s, 0x4dc) * .001f) * s->rate) * SPACE_F(s, 0x1144);
    pred = (pred + .0001f) + -.0001f;
    SPACE_F(s, 0x1138) = pred;
    float next = clamp(pred + 1, 1, s->rate * .3f);
    s->batch[9] = SPACE_F(s, 0x1130);
    s->batch[10] = (next - s->batch[9]) * .015625f;
    s->batch[11] = next;
}
/* Parallel negative-feedback resonators followed by four optional allpasses. */
static float advance(retro_space *s, size_t b, float input, int allpass) {
    float *p = rs_space_pointer(s, b + 32), v = *p;
    if (allpass)
        *p = v * SPACE_F(s, b + 40) + input;
    else
        *p = input;
    p++;
    if (p > (float *)rs_space_pointer(s, b + 24))
        p = rs_space_pointer(s, b + 16);
    rs_space_store_pointer(s, b + 32, p);
    return v;
}
static void sample(retro_space *s, float *l, float *r, retro_space_wet_stage stage, void *context) {
    unsigned i = 64 - s->remaining;
    float left = *l, right = *r;
    unsigned dual = s->batch_int[2];
    for (unsigned c = 0; c < (dual ? 2u : 1u); c++) {
        size_t b = 0x5e0 + c * 16;
        unsigned idx = (SPACE_U(s, b + 12) + 1) & SPACE_U(s, b + 8);
        SPACE_U(s, b + 12) = idx;
        float *p = rs_space_pointer(s, b);
        p[idx] = dual ? (c ? left * .25f + right * .75f : right * .25f + left * .75f)
                      : (left + right) * .5f;
    }
    float delay = (float)i * s->batch[10] + s->batch[9];
    if (s->batch[0] != 0) {
        float v = sine(SPACE_F(s, 0x628));
        float phase = SPACE_F(s, 0x628) + SPACE_F(s, 0x62c);
        while (phase >= 1)
            phase += -1;
        SPACE_F(s, 0x628) = phase;
        if (s->batch[8] > -2 && signbit(s->batch[8]) != signbit(v)) {
            SPACE_F(s, 0x630) = s->batch[7];
            SPACE_F(s, 0x62c) = SPACE_F(s, 0x634) * s->batch[7];
        }
        s->batch[8] = v;
        float amp = s->batch[6] * (float)i + s->batch[5];
        delay = (v * amp + amp) + delay;
    }
    float in[2] = {cubic(s, 0, delay), 0};
    if (dual)
        in[1] = cubic(s, 1, delay);
    float out[2] = {0, 0}, scale = s->batch_int[3] ? .15f : 1.f;
    if (s->active_type) {
        if (!dual) in[1] = in[0];
        process_ir(s, in, out);
    } else for (unsigned c = 0; c < (s->batch_int[1] ? 2u : 1u); c++) {
        float sum = 0;
        for (unsigned g = 0; g < 3; g++) {
            float v[4];
            for (unsigned n = 0; n < 4; n++) {
                size_t b = 0x8e0 + c * 0x428 + (g * 4 + n) * 0x48,
                       h = 0x760 + c * 0x60 + g * 0x20 + n * 4;
                float tap = *(float *)rs_space_pointer(s, b + 32);
                float hp = SPACE_F(s, h + 16) * SPACE_F(s, 0x678) +
                           (tap - SPACE_F(s, h)) * SPACE_F(s, 0x674);
                SPACE_F(s, h) = tap;
                SPACE_F(s, h + 16) = hp;
                float mix = hp * .4f + tap * .6f;
                float lp = SPACE_F(s, h + 0xd0) * SPACE_F(s, 0x68c) + mix * SPACE_F(s, 0x684);
                SPACE_F(s, h + 0xd0) = lp;
                v[n] = lp * .3f + mix * .7f;
                advance(s, b, in[dual ? c : 0] * scale - SPACE_F(s, b + 0x3c) * v[n], 0);
            }
            sum += ((v[1] + v[0]) + v[2]) + v[3];
        }
        if (s->batch_int[3])
            for (unsigned a = 0; a < 4; a++) {
                float d = advance(s, 0xc48 + c * 0x428 + a * 0x30, sum, 1);
                sum = d - sum;
            }
        out[c] = sum;
    }
    float f = (float)(i + 1) * .015625f, dry = f * s->batch[3] + s->batch[1],
          wet = f * s->batch[4] + s->batch[2];
    float wet_l = out[0], wet_r = out[s->active_type || s->batch_int[1] ? 1 : 0];
    if (stage)
        stage(context, &wet_l, &wet_r, left, right);
    const float step = 1 / (.016f * s->rate);
    s->type_gain = s->type != s->active_type ? fmaxf(0, s->type_gain - step) :
        fminf(1, s->type_gain + step);
    *l = wet * wet_l * s->type_gain + dry * left;
    *r = wet * wet_r * s->type_gain + dry * right;
}
void retro_space_process_wet_stage(retro_space *s, float *l, float *r, size_t n,
                                   retro_space_wet_stage stage, void *context) {
    if (!s || !s->rate || !l || !r)
        return;
    for (size_t i = 0; i < n; i++) {
        if (!s->remaining)
            begin(s);
        if (!s->batch_int[0])
            sample(s, l + i, r + i, stage, context);
        if (!--s->remaining && !s->batch_int[0])
            SPACE_F(s, 0x1130) = s->batch[11];
    }
}

void retro_space_process(retro_space *s, float *l, float *r, size_t n) {
    retro_space_process_wet_stage(s, l, r, n, NULL, NULL);
}
