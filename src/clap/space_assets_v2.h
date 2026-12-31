#ifndef RS_SPACE_ASSETS_V2_H
#define RS_SPACE_ASSETS_V2_H
#include "space.h"
#include "tone_convolution.h"

/* Optional decoded capture bank, read only during CLAP activation. */
int rs_space_assets_v2_prepare(const char *directory, unsigned type,
                               retro_space *main, retro_space *echo);
enum { RS_TONE_V2_TYPES = 18, RS_TONE_V2_DEFAULT_1 = 16, RS_TONE_V2_DEFAULT_2 = 7 };
extern const char *const rs_tone_v2_names[RS_TONE_V2_TYPES];
int rs_tone_assets_v2_prepare(const char *directory, rs_tone_convolution *tone,
                              float rate, const unsigned types[2]);
#endif
