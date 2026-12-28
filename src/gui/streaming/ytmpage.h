#ifndef YTMPAGE_H
#define YTMPAGE_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// YouTube Music mini-app inside SONIX (powered by SonixBridge-YTM).
void ytmpage_init(gui_config_t *cfg);

extern lv_obj_t *ytm_screen;

// Queue prepare callback registered with device_state_add_prepare_cb().
bool ytmpage_prepare_track(const char *path);

#endif /* YTMPAGE_H */
