#ifndef ACH_TOAST_H
#define ACH_TOAST_H

#include "src/gui/shell/gui.h"

// Non-blocking Cyberpunk / Edgerunner achievement & Street Cred toast popup.
// Drawn on lv_layer_top() just below the top bar; never steals focus or
// blocks input/scrolling.
void ach_toast_init(gui_config_t *cfg);

#endif /* ACH_TOAST_H */
