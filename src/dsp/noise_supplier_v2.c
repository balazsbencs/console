#include "noise_supplier_v2.h"
#include "noise_interp.h"
#include <limits.h>
#include <math.h>
#include <string.h>

int rs_noise_supplier_v2_prepare(
    rs_noise_supplier_v2 *state,
    double output_rate,
    float source_rate,
    double speed,
    uint32_t source_frames,
    int loop,
    rs_noise_supplier_v2_read read_fn,
    const void *context) {
    if (!state || !read_fn || !source_frames || source_frames > INT_MAX ||
        !isfinite(output_rate) || output_rate <= 0.0 ||
        !isfinite(source_rate) || source_rate <= 0.0f ||
        !isfinite(speed) || speed <= 0.0) {
        return 0;
    }

    double ratio = output_rate / (speed * (double)source_rate);
    double scaled_length = (double)source_frames * ratio;
    if (!isfinite(ratio) || ratio <= 0.0 || !isfinite(1.0 / ratio) ||
        !isfinite(scaled_length) || scaled_length >= 0x1p63) {
        return 0;
    }

    /* Native truncates through a 64-bit integer and keeps its low 32 bits. */
    *state = (rs_noise_supplier_v2){
        .step = 1.0 / ratio,
        .source_frames = source_frames,
        .scaled_frames = (uint32_t)(uint64_t)scaled_length,
        .unity = (speed == 1.0 && output_rate == (double)source_rate),
        .loop = (loop != 0),
        .read = read_fn,
        .context = context
    };
    return 1;
}

static unsigned read_looped_pcm(const void *context, uint32_t frame, unsigned count,
                                float *left, float *right) {
    const rs_noise_pcm_v2 *clip = context;
    frame %= clip->frames;
    uint32_t remaining = clip->frames - frame;
    if (count > remaining) {
        count = remaining;
    }
    /* NXAC starts at the containing 64-frame codec block. */
    frame &= ~63u;
    memcpy(left, clip->pcm + frame, count * sizeof(*left));
    if (right && right != left) {
        memcpy(right, clip->pcm + clip->frames + frame, count * sizeof(*right));
    }
    return count;
}

int rs_noise_supplier_v2_prepare_looped(
    rs_noise_supplier_v2 *state,
    double output_rate,
    const rs_noise_pcm_v2 *clip) {
    /* cAELoopedSample reports a fixed virtual length regardless of loop size. */
    return clip && clip->pcm && clip->frames &&
           rs_noise_supplier_v2_prepare(
               state, output_rate, clip->rate, 1.0, 0x20000000, 1,
               read_looped_pcm, clip);
}

static unsigned refill_ring(rs_noise_supplier_v2 *state) {
    unsigned filled = 0;
    while (filled < 64) {
        unsigned write_at = (state->available + filled) & 127u;
        unsigned chunk = 128u - write_at;
        if (chunk > 64u - filled) {
            chunk = 64u - filled;
        }
        unsigned got = state->read(
            state->context, state->available + filled, chunk,
            state->ring[0] + write_at, state->ring[1] + write_at);
        if (!got || got > chunk) {
            break;
        }
        filled += got;
    }
    state->available += filled;
    return filled;
}

int rs_noise_supplier_v2_seek(
    rs_noise_supplier_v2 *state,
    uint32_t output_frame,
    rs_noise_supplier_v2_seek_source seek_source) {
    if (!state || !state->read || !seek_source ||
        state->scaled_frames > INT_MAX || output_frame >= state->scaled_frames) {
        return 0;
    }

    double phase = ((double)state->source_frames / state->scaled_frames) * output_frame;
    uint32_t center = (uint32_t)phase;
    uint32_t first = center ? center - 1 : 0;
    uint32_t accepted = seek_source(state->context, first);
    if (accepted > state->source_frames) {
        return 0;
    }

    state->phase = phase;
    state->available = accepted;
    while (state->available <= center + 2 && refill_ring(state)) {
    }
    return 1;
}

unsigned rs_noise_supplier_v2_process(
    rs_noise_supplier_v2 *state,
    unsigned count,
    float *left,
    float *right) {
    if (!state || !state->read || !left || count > 64) {
        return 0;
    }
    if (!count) {
        return 0;
    }

    unsigned produced = 0;
    if (count == 64 && state->unity) {
        uint32_t start = (uint32_t)state->phase;
        while (produced < 64) {
            unsigned got = state->read(
                state->context, start + produced, 64 - produced,
                left + produced, right ? right + produced : NULL);
            if (!got || got > 64 - produced) {
                break;
            }
            produced += got;
        }
        state->available = start + produced;
        state->phase = (double)state->available;
    } else {
        for (; produced < count; ++produced) {
            double position = state->phase;
            if (position > INT_MAX) {
                break;
            }
            uint32_t center = (uint32_t)position;
            state->phase += state->step;
            if (state->available <= center + 2 && !refill_ring(state)) {
                break;
            }
            float frac = (float)(position - (double)(int)position);
            unsigned i0 = (center - 1) & 127u;
            unsigned i1 = center & 127u;
            unsigned i2 = (center + 1) & 127u;
            unsigned i3 = (center + 2) & 127u;
            left[produced] = rs_noise_interpolate(
                state->ring[0][i0], state->ring[0][i1],
                state->ring[0][i2], state->ring[0][i3], frac);
            if (right && right != left) {
                right[produced] = rs_noise_interpolate(
                    state->ring[1][i0], state->ring[1][i1],
                    state->ring[1][i2], state->ring[1][i3], frac);
            }
        }
    }

    if (produced < count) {
        memset(left + produced, 0, (count - produced) * sizeof(float));
        if (right && right != left) {
            memset(right + produced, 0, (count - produced) * sizeof(float));
        }
    }

    state->output_position += produced;
    if (state->loop && state->output_position >= state->scaled_frames) {
        state->output_position = 0;
        state->available = 0;
        state->phase = 0.0;
        state->ring[0][127] = 0.0f;
        state->ring[1][127] = 0.0f;
    }
    return produced;
}
