#include "wireless.h"
#include "src/gui/shell/cyberpunk_icons.h"
#include "src/gui/shell/cyberpunk_bgs.h"

#include "lvgl/lvgl.h"

#include "src/gui/wireless/airplay.h"
#include "src/gui/bluetooth/btsettings.h"
#include "src/gui/wireless/dlna.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/wireless/sonixlink.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/wireless/wifisettings.h"
#include "src/gui/wireless/wifitransfer.h"

lv_obj_t *wireless_screen;

void wireless_init(gui_config_t *cfg) {
	const grid_entry_t entries[] = {
		{"wi_fi", &cp_icon_wifi, &wifisettings_screen, NULL},
		{"bluetooth", &cp_icon_bluetooth, &btsettings_screen, NULL},
		{"airplay", &cp_icon_airplay, &airplay_screen, NULL},
		{"transfer", &cp_icon_transfer, &wifitransfer_screen, NULL},
		{"sonixlink", &cp_icon_sonix_link, &sonixlink_screen, NULL},
		{"dlna", &cp_icon_dlna, &dlna_screen, NULL},
	};

	// Two columns and three rows' worth of tile, like the Music section, so a
	// tile here is exactly the size of a tile there. Six entries fill the grid
	// exactly.
	gridpage_build_cyber(wireless_screen, cfg, entries, (int)(sizeof(entries) / sizeof(entries[0])), 2, 3, true, &background_bg, false);

	settingsrow_title(wireless_screen, cfg, "wireless");
}
