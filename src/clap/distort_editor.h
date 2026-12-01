#ifndef RS_DISTORT_EDITOR_H
#define RS_DISTORT_EDITOR_H

#include <clap/clap.h>

enum {
    AMOUNT, MIX, ENABLE, BYPASS, LOW_HZ, HIGH_HZ, CUT, MAGNITUDE, CHARACTER, FLUX, OVERLOAD,
    OVERSAMPLING, PARAM_COUNT,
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
bool rs_distort_editor_edit(const clap_plugin_t *plugin, unsigned parameter,
                            rs_editor_edit edit, double value);
#endif

#endif
