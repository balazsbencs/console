#ifndef RS_RENDER_TRANSPORT_V2_H
#define RS_RENDER_TRANSPORT_V2_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    int64_t frame;
    double tempo, beats, seconds;
    int playing;
} rs_render_transport;

/* Bound both CLAP fixed-point timelines and the VST3 sample timeline. */
static inline int rs_render_transport_valid(rs_render_transport t, int64_t end, double rate) {
    double duration = t.playing ? (double)(end - t.frame) / rate : 0;
    return isfinite(t.tempo) && t.tempo > 0 && isfinite(t.beats) && isfinite(t.seconds) &&
        fabs(t.beats) < 1000000 && fabs(t.beats + duration * t.tempo / 60) < 1000000 &&
        fabs(t.seconds) < 1000000 && fabs(t.seconds + duration) < 1000000 &&
        (t.playing == 0 || t.playing == 1);
}

/* Keep one transition ahead so hosts can split any block at its exact frame. */
static inline int rs_render_transport_read(FILE *script, rs_render_transport *next,
                                          int64_t previous, int64_t frames, double rate) {
    if (!script)
        return 0;
    long long frame;
    int fields = fscanf(script, "%lld %lf %lf %lf %d", &frame, &next->tempo, &next->beats,
                        &next->seconds, &next->playing);
    if (fields == EOF)
        return ferror(script) ? -1 : 0;
    if (fields != 5 || frame <= previous || frame >= frames)
        return -1;
    next->frame = frame;
    return rs_render_transport_valid(*next, next->frame, rate) ? 1 : -1;
}

#endif
