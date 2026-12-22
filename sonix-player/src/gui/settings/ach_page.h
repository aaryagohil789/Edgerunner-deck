#ifndef ACH_PAGE_H
#define ACH_PAGE_H

#include "lvgl/lvgl.h"
#include "src/gui/shell/gui.h"

extern lv_obj_t *ach_page_screen;

// Initializes the standalone read-only "Street Cred & Badges" screen.
// Widgets are built once and refreshed in place on LV_EVENT_SCREEN_LOADED
// (zero background timers, zero heap leaks).
void ach_page_init(gui_config_t *cfg);

#endif /* ACH_PAGE_H */
