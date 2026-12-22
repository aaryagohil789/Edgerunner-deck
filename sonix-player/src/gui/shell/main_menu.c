#include "main_menu.h"
#include "src/gui/shell/cyberpunk_icons.h"
#include "src/gui/shell/cyberpunk_bgs.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/library/filespage.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/morepage.h"
#include "src/gui/library/music.h"
#include "src/gui/settings/settings.h"
#include "src/gui/streaming/streaming.h"
#include "src/gui/wireless/wireless.h"
#include "src/gui/shell/switcher.h"
#include "src/system/audio/alsa-controls.h"
#include "src/system/audio/audio.h"
#include "src/system/audio/usbaudio.h"
#include "src/system/core/config.h"
#include "src/system/device/power.h"

#include "lvgl/lvgl.h"

#define HUD_TERM_COLOR lv_color_hex(0xFF003C)
#define HUD_TERM_X 48
#define HUD_TERM_Y 112
#define HUD_TERM_W 384
#define HUD_TERM_POLL_MS 1000

lv_obj_t *main_menu_screen;

static lv_obj_t *hud_term_label;
static lv_timer_t *hud_term_timer;
static char hud_term_last[256];

static void hud_term_copy_upper(char *dst, size_t dst_sz, const char *src) {
	if (!dst || dst_sz == 0) {
		return;
	}
	size_t i = 0;
	if (src) {
		for (; src[i] != '\0' && i + 1 < dst_sz; i++) {
			dst[i] = (char)toupper((unsigned char)src[i]);
		}
	}
	dst[i] = '\0';
}

static const char *hud_term_output_name(void) {
	if (usbaudio_active()) {
		return "USB-C";
	}
	if (audio_output_is_bluetooth()) {
		return "BT";
	}
	int jack = headphone_jack_state();
	if (jack == JACK_BALANCED) {
		return "4.4MM";
	}
	if (jack > JACK_NONE) {
		return "3.5MM";
	}
	return "NONE";
}

static void hud_term_refresh(bool force) {
	if (!hud_term_label) {
		return;
	}
	if (!force && (lv_screen_active() != main_menu_screen || !power_screen_is_on())) {
		return;
	}

	audio_status_t status = audio_get_status();
	char buf[256];

	if (status == AUDIO_STATUS_PLAYING || status == AUDIO_STATUS_PAUSED) {
		char file[256] = "";
		audio_get_current_file(file, sizeof(file));

		const char *name = file;
		const char *slash = strrchr(file, '/');
		if (slash && slash[1]) {
			name = slash + 1;
		}

		char title[256];
		snprintf(title, sizeof(title), "%s", name[0] ? name : "AUDIO");
		char *dot = strrchr(title, '.');
		if (dot && dot != title) {
			*dot = '\0';
		}

		int sr = 0;
		int ch = 0;
		audio_get_stream_info(&sr, &ch);
		if (sr > 0) {
			snprintf(buf, sizeof(buf), "// NOW_PLAYING: %s // %gkHz", title, sr / 1000.0);
		} else {
			snprintf(buf, sizeof(buf), "// NOW_PLAYING: %s", title);
		}
	} else {
		const char *out = hud_term_output_name();
		snprintf(buf, sizeof(buf), "[R1] IDLE // OUT:%s // OK", out);
	}

	if (force || strcmp(buf, hud_term_last) != 0) {
		snprintf(hud_term_last, sizeof(hud_term_last), "%s", buf);
		lv_label_set_text(hud_term_label, buf);
	}
}

static void hud_term_timer_cb(lv_timer_t *timer) {
	(void)timer;
	hud_term_refresh(false);
}

static void hud_term_screen_load_cb(lv_event_t *e) {
	(void)e;
	hud_term_refresh(true);
}

static int resolve_tiles(const grid_entry_t *registry, int reg_count, const char *order_key,
                         const char *default_order, grid_entry_t *out, int out_cap) {
	const char *order = config_get("tiles", order_key, default_order);
	if (!order || !*order) order = default_order;

	char buf[256];
	snprintf(buf, sizeof(buf), "%s", order);

	int n = 0;
	char *saveptr = NULL;
	for (char *tok = strtok_r(buf, ",", &saveptr); tok && n < out_cap; tok = strtok_r(NULL, ",", &saveptr)) {
		while (*tok == ' ' || *tok == '\t') tok++;
		size_t len = strlen(tok);
		while (len > 0 && (tok[len - 1] == ' ' || tok[len - 1] == '\t')) tok[--len] = '\0';
		if (len == 0) continue;

		char show_key[64];
		snprintf(show_key, sizeof(show_key), "show_%s", tok);
		if (!config_get_bool("tiles", show_key, true)) continue;

		for (int i = 0; i < reg_count; i++) {
			if (strcmp(registry[i].label, tok) == 0) {
				out[n++] = registry[i];
				break;
			}
		}
	}
	return n;
}

void main_menu_init(gui_config_t *cfg) {
	const grid_entry_t registry[] = {
		{"music", &cp_icon_music, &music_screen, NULL},
		{"streaming", &cp_icon_streaming, &streaming_screen, NULL},
		{"wireless", &cp_icon_wireless, &wireless_screen, NULL},
		{"file_explorer", &cp_icon_file_manager, NULL, filespage_open},
		{"more", &cp_icon_more, &morepage_screen, NULL},
		{"settings", &cp_icon_settings, &settings_screen, NULL},
	};
	const int reg_count = (int)(sizeof(registry) / sizeof(registry[0]));
	grid_entry_t active[6];
	int count = resolve_tiles(registry, reg_count, "main_order",
	                          "music,file_explorer,streaming,wireless,settings,more", active, reg_count);
	if (count == 0) {
		memcpy(active, registry, sizeof(registry));
		count = reg_count;
	}

	gridpage_build_cyber(main_menu_screen, cfg, active, count, 2, 3, false, &homescreen_bg, false);

	hud_term_label = lv_label_create(main_menu_screen);
	lv_obj_set_pos(hud_term_label, HUD_TERM_X, HUD_TERM_Y);
	lv_obj_set_size(hud_term_label, HUD_TERM_W, LV_SIZE_CONTENT);
	lv_label_set_long_mode(hud_term_label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
	lv_obj_set_style_anim_duration(hud_term_label, 9000, 0);
	lv_obj_set_style_text_font(hud_term_label, &font_ui_20, 0);
	lv_obj_set_style_text_color(hud_term_label, HUD_TERM_COLOR, 0);
	lv_obj_set_style_text_opa(hud_term_label, LV_OPA_COVER, 0);
	lv_obj_set_style_text_letter_space(hud_term_label, 0, 0);
	lv_obj_set_style_text_align(hud_term_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_clickable(hud_term_label, false);
	lv_label_set_text(hud_term_label, "[R1] IDLE // OUT:NONE // OK");

	lv_obj_add_event_cb(main_menu_screen, hud_term_screen_load_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	hud_term_timer = lv_timer_create(hud_term_timer_cb, HUD_TERM_POLL_MS, NULL);
	power_slow_in_standby(hud_term_timer, 5000);
	hud_term_refresh(true);
}
