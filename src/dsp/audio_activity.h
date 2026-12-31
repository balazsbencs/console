#ifndef RETRO_AUDIO_ACTIVITY_H
#define RETRO_AUDIO_ACTIVITY_H
#include <stdint.h>
/* Native cAudioInBlock detector: exactly 64 frames per channel. Bits 0/1
 * identify active L/R channels; any nonzero mask is an active batch context.
 * Does not classify partial host callbacks or infer downstream filter activity. */
uint32_t rs_audio_activity64(const float left[64], const float right[64]);
#endif
