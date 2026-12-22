#include "streaming.h"
#include "src/gui/shell/cyberpunk_icons.h"
#include "src/gui/shell/cyberpunk_bgs.h"

#include "lvgl/lvgl.h"

#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/icons.h"
// #include "src/gui/streaming/amppage.h"
#include "src/gui/streaming/podcastpage.h"
#include "src/gui/streaming/qobuzpage.h"
#include "src/gui/streaming/radiopage.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/streaming/tidalpage.h"

lv_obj_t *streaming_screen;

void streaming_init(gui_config_t *cfg) {
	// amppage_init(cfg);
	qobuzpage_init(cfg);
	tidalpage_init(cfg);
	podcastpage_init(cfg);

	const grid_entry_t entries[] = {
		{"tidal", &cp_icon_tidal, &tidal_screen, NULL},
		{"qobuz", &cp_icon_qobuz, &qobuz_screen, NULL},
		{"radio", &cp_icon_radio, &radiopage_screen, NULL},
		{"podcasts", &cp_icon_podcasts, &podcast_screen, NULL},
	};

	gridpage_build_cyber(streaming_screen, cfg, entries, (int)(sizeof(entries) / sizeof(entries[0])), 2, 3, true, &background_bg, false);
	settingsrow_title(streaming_screen, cfg, "streaming");

}
