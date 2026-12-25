#ifndef MINIPLAYER_BAR_H
#define MINIPLAYER_BAR_H

#include <stdbool.h>

#include "lvgl/lvgl.h"
#include "src/gui/shell/gui.h"

// Compact text-only bottom mini-player bar (no thumbnail decode, no blur).
void miniplayer_init(gui_config_t *cfg);
void miniplayer_sync(void);
void miniplayer_set_visible(bool visible);
bool miniplayer_is_visible(void);
int miniplayer_height(void);

#endif /* MINIPLAYER_BAR_H */
