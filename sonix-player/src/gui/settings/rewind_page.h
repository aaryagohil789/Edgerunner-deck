#ifndef REWIND_PAGE_H
#define REWIND_PAGE_H

#include <stdint.h>

#include "lvgl/lvgl.h"
#include "src/gui/shell/gui.h"

void rewind_page_init(gui_config_t *cfg);
void rewind_page_open(uint16_t cycle_index);
void rewind_show_rollover_modal(uint16_t completed_cycle);

#endif /* REWIND_PAGE_H */
