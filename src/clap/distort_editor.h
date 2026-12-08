#ifndef RS_DISTORT_EDITOR_H
#define RS_DISTORT_EDITOR_H

#include <clap/clap.h>

enum {
    AMOUNT, MIX, ENABLE, BYPASS, LOW_HZ, HIGH_HZ, CUT, MAGNITUDE, CHARACTER, FLUX, OVERLOAD,
    OVERSAMPLING, INPUT_GAIN, INPUT_WIDTH, OUTPUT_GAIN, OUTPUT_WIDTH,
    MASTER_EQ, MASTER_LOW, MASTER_HIGH, MASTER_LOW_HARD, MASTER_HIGH_HARD,
    MASTER_TONE, MASTER_TONE_MODE, MASTER_MID_HZ, MASTER_MID_Q, MASTER_CLIP, VARISPEED_RATE, VARISPEED_RESYNC, VARISPEED_MIX,
    MASTER_COMPRESS, ECHO_ENABLE, ECHO_AMOUNT, ECHO_FEEDBACK, ECHO_TIME_L, ECHO_TIME_R,
    ECHO_SYNC, ECHO_LINK, ECHO_WIDTH, ECHO_PING, ECHO_DUCK, ECHO_SMOOTH, ECHO_LOW,
    ECHO_HIGH, ECHO_SOLO, ECHO_DISTORT, ECHO_SCRUB, ECHO_SYNC_R, MASTER_MATCH, ECHO_THROW, ECHO_CLEAR,
    ECHO_FLUX, ECHO_GRAINS, ECHO_PITCH, ECHO_REVERSE, ECHO_INVERT,
    SPACE_ENABLE, SPACE_AMOUNT, SPACE_DECAY, SPACE_PREDELAY, SPACE_LOW, SPACE_HIGH, SPACE_FLUX, ECHO_SPACE,
    SPACE_PAN, SPACE_WIDTH, SPACE_DUCK, SPACE_STRETCH, SPACE_TYPE,
    DIGITAL_ENABLE, DIGITAL_AMOUNT, DIGITAL_BALANCE, DIGITAL_SMOOTH, DIGITAL_SPUTTER,
    DIGITAL_MIX, DIGITAL_FLUX, DIGITAL_LOW, DIGITAL_HIGH, DIGITAL_CUT, ECHO_DIGITAL, DIGITAL_DRIVE, PARAM_COUNT,
    DISTORT_PARAM_BASE = 7000
};

typedef enum {
    RS_EDITOR_BEGIN,
    RS_EDITOR_VALUE,
    RS_EDITOR_END,
} rs_editor_edit;

#if defined(__APPLE__)
extern const clap_plugin_gui_t rs_distort_gui;
void **rs_distort_editor_slot(const clap_plugin_t *plugin);
void rs_distort_editor_set_visible(const clap_plugin_t *plugin, bool visible);
void rs_distort_editor_refresh(const clap_plugin_t *plugin);
bool rs_distort_editor_can_match(const clap_plugin_t *plugin);
bool rs_distort_editor_match(const clap_plugin_t *plugin);
bool rs_distort_editor_edit(const clap_plugin_t *plugin, unsigned parameter,
                            rs_editor_edit edit, double value);
#endif

#endif
