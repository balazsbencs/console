#ifndef RS_ENGINE_PREPARE_H
#define RS_ENGINE_PREPARE_H
/* Recovered FreeRunningMode-dependent engine prepare decision; graph construction stays with caller. */
typedef struct {
    float rate;
    int inputs, outputs, offline, free_running;
} rs_engine_prepared;
/* Returns 0 to reuse only in FreeRunningMode, 1 to prepare, -1 for invalid pointers/NaN. Native finite
 * rate fallback is retained: outside 500..500000, use previous nonzero rate or
 * 44100. Does not mutate state. Optional effective_rate receives that result. */
int rs_engine_prepare_needed(const rs_engine_prepared *state, float rate,
    int inputs, int outputs, int offline, float *effective_rate);
#endif
