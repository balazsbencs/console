#ifndef RS_NOISE_ASSETS_V2_H
#define RS_NOISE_ASSETS_V2_H
#include <stdbool.h>
#include "noise_supplier_v2.h"
enum { RS_NOISE_V2_TYPES = 33 };
typedef struct rs_noise_assets_v2 rs_noise_assets_v2;
const char *rs_noise_v2_type_name(unsigned type);
/* Loads/decodes once per shared bank lifetime, on the main thread. Missing
 * resources leave individual clips unavailable; no audio-thread I/O occurs. */
const rs_noise_assets_v2 *rs_noise_assets_v2_acquire(void);
void rs_noise_assets_v2_release(const rs_noise_assets_v2 *assets);
bool rs_noise_assets_v2_prepare(const rs_noise_assets_v2 *assets, unsigned type,
    double rate, int32_t seek_seed, rs_noise_supplier_v2 *player);
#endif
