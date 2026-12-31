#include "engine_prepare.h"
#include <math.h>
int rs_engine_prepare_needed(const rs_engine_prepared *s, float rate,
                             int inputs, int outputs, int offline, float *effective) {
    if (!s || isnan(rate)) return -1;
    if (rate < 500 || rate > 500000) rate = s->rate != 0 ? s->rate : 44100;
    if (effective) *effective = rate;
    return !s->free_running || s->rate != rate || s->inputs != inputs ||
        s->outputs != outputs || (s->offline != 0) != (offline != 0);
}
