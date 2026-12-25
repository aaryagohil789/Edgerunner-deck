#include "miniplayer.h"

#include <stdio.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/library/browser.h"
#include "src/gui/library/medialist.h"
#include "src/gui/library/music.h"
#include "src/gui/library/playlistpage.h"
#include "src/gui/library/search.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/system/playback/device_state.h"
#include "src/system/playback/playback_origin.h"

/* Floating inset card well inside the 480x800 Edgerunner HUD bezel rails. */
#define MP_CARD_W       388
#define MP_CARD_H       56
#define MP_BOTTOM_OFS   (-42)
#define MP_CLEARANCE_H  (MP_CARD_H + 42 + 8) /* 106 px total bottom clearance */
#define MP_ACCENT_W     3
#define MP_PROG_H       2
#define MP_THUMB_SZ     40

static lv_obj_t *bar_obj;
static lv_obj_t *accent_bar;
static lv_obj_t *prog_bar;
static lv_obj_t *thumb_box;
static lv_obj_t *thumb_img;
static lv_obj_t *title_lbl;
static lv_obj_t *sub_lbl;
static lv_obj_t *play_btn;
static lv_obj_t *play_icon;
static bool bar_visible;

static cover_image_t g_thumb;
static bool g_thumb_valid;
static char g_thumb_path[256];

static bool is_music_screen(lv_obj_t *scr) {
	if (!scr) {
		return false;
	}
	return scr == music_screen ||
	       scr == medialist_screen ||
	       scr == medialist_tracks_screen ||
	       scr == medialist_albums_screen ||
	       scr == playlistpage_screen ||
	       scr == browser_screen ||
	       scr == search_screen;
}

static void thumb_clear(void) {
	if (thumb_img) {
		lv_image_set_src(thumb_img, NULL);
		lv_obj_set_hidden(thumb_img, true);
	}
	if (g_thumb_valid) {
		cover_free(&g_thumb);
		g_thumb_valid = false;
	}
	g_thumb_path[0] = '\0';
}

static void thumb_ensure_for(const char *path) {
	if (!path || !path[0]) {
		thumb_clear();
		return;
	}
	if (strcmp(g_thumb_path, path) == 0) {
		return;
	}
	thumb_clear();
	strncpy(g_thumb_path, path, sizeof(g_thumb_path) - 1);
	g_thumb_path[sizeof(g_thumb_path) - 1] = '\0';
	if (cover_thumb_load(path, false, MP_THUMB_SZ, &g_thumb)) {
		g_thumb_valid = true;
		if (thumb_img) {
			lv_image_set_src(thumb_img, &g_thumb.dsc);
			lv_obj_set_hidden(thumb_img, false);
		}
	}
}

static void bar_open_cb(lv_event_t *e) {
	(void)e;
	player_sheet_open(false);
}

static void play_toggle_cb(lv_event_t *e) {
	(void)e;
	player_key_play_pause();
	miniplayer_sync();
}

void miniplayer_init(gui_config_t *cfg) {
	(void)cfg;
	if (bar_obj) {
		return;
	}
	/* Outer floating card: solid #0A0E14, 0 blur, subtle 1 px cyan border */
	bar_obj = lv_obj_create(lv_layer_top());
	lv_obj_set_size(bar_obj, MP_CARD_W, MP_CARD_H);
	lv_obj_align(bar_obj, LV_ALIGN_BOTTOM_MID, 0, MP_BOTTOM_OFS);
	lv_obj_set_scrollable(bar_obj, false);
	lv_obj_set_style_bg_color(bar_obj, lv_color_hex(0x0A0E14), 0);
	lv_obj_set_style_bg_opa(bar_obj, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(bar_obj, 1, 0);
	lv_obj_set_style_border_color(bar_obj, lv_color_hex(0x00F0FF), 0);
	lv_obj_set_style_border_opa(bar_obj, LV_OPA_40, 0);
	lv_obj_set_style_radius(bar_obj, 2, 0);
	lv_obj_set_style_pad_all(bar_obj, 0, 0);
	lv_obj_set_style_shadow_width(bar_obj, 0, 0);
	lv_obj_set_style_clip_corner(bar_obj, true, 0);
	lv_obj_set_clickable(bar_obj, true);
	lv_obj_add_event_cb(bar_obj, bar_open_cb, LV_EVENT_CLICKED, NULL);

	/* Thin 2 px progress bar along the top inner edge */
	prog_bar = lv_bar_create(bar_obj);
	lv_obj_set_size(prog_bar, MP_CARD_W - 2, MP_PROG_H);
	lv_obj_align(prog_bar, LV_ALIGN_TOP_MID, 0, 0);
	lv_bar_set_range(prog_bar, 0, 1000);
	lv_bar_set_value(prog_bar, 0, LV_ANIM_OFF);
	lv_obj_set_style_radius(prog_bar, 0, LV_PART_MAIN);
	lv_obj_set_style_radius(prog_bar, 0, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(prog_bar, lv_color_hex(0x14202B), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(prog_bar, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_bg_color(prog_bar, lv_color_hex(0x00F0FF), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(prog_bar, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_clickable(prog_bar, false);

	/* Left vertical status accent bar (3 px) */
	accent_bar = lv_obj_create(bar_obj);
	lv_obj_set_size(accent_bar, MP_ACCENT_W, MP_CARD_H - MP_PROG_H);
	lv_obj_align(accent_bar, LV_ALIGN_LEFT_MID, 0, MP_PROG_H / 2);
	lv_obj_set_style_radius(accent_bar, 0, 0);
	lv_obj_set_style_border_width(accent_bar, 0, 0);
	lv_obj_set_style_pad_all(accent_bar, 0, 0);
	lv_obj_set_style_bg_color(accent_bar, lv_color_hex(0x00F0FF), 0);
	lv_obj_set_style_bg_opa(accent_bar, LV_OPA_COVER, 0);
	lv_obj_set_clickable(accent_bar, false);
	lv_obj_set_hidden(accent_bar, true);

	/* Compact 40x40 thumbnail placeholder + image (click passes straight to bar_obj) */
	thumb_box = lv_obj_create(bar_obj);
	lv_obj_set_size(thumb_box, MP_THUMB_SZ, MP_THUMB_SZ);
	lv_obj_align(thumb_box, LV_ALIGN_LEFT_MID, MP_ACCENT_W + 8, MP_PROG_H / 2);
	lv_obj_set_scrollable(thumb_box, false);
	lv_obj_set_style_bg_color(thumb_box, lv_color_hex(0x111C28), 0);
	lv_obj_set_style_bg_opa(thumb_box, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(thumb_box, 1, 0);
	lv_obj_set_style_border_color(thumb_box, lv_color_hex(0x00F0FF), 0);
	lv_obj_set_style_border_opa(thumb_box, LV_OPA_30, 0);
	lv_obj_set_style_radius(thumb_box, 2, 0);
	lv_obj_set_style_pad_all(thumb_box, 0, 0);
	lv_obj_set_style_shadow_width(thumb_box, 0, 0);
	lv_obj_set_style_clip_corner(thumb_box, true, 0);
	lv_obj_set_clickable(thumb_box, false);

	thumb_img = lv_image_create(thumb_box);
	lv_obj_center(thumb_img);
	lv_obj_set_clickable(thumb_img, false);
	lv_obj_set_hidden(thumb_img, true);

	/* Two-line text column (title + artist/time), 8 px after thumbnail */
	int text_x = MP_ACCENT_W + 8 + MP_THUMB_SZ + 8;
	int text_w = MP_CARD_W - text_x - 58;
	lv_obj_t *text_col = lv_obj_create(bar_obj);
	lv_obj_set_size(text_col, text_w, MP_CARD_H - MP_PROG_H - 4);
	lv_obj_align(text_col, LV_ALIGN_LEFT_MID, text_x, MP_PROG_H / 2);
	lv_obj_set_scrollable(text_col, false);
	lv_obj_set_style_bg_opa(text_col, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(text_col, 0, 0);
	lv_obj_set_style_pad_all(text_col, 0, 0);
	lv_obj_set_flex_flow(text_col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(text_col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(text_col, 1, 0);
	lv_obj_set_clickable(text_col, false);

	title_lbl = lv_label_create(text_col);
	lv_obj_set_width(title_lbl, LV_PCT(100));
	lv_obj_set_style_text_font(title_lbl, &font_ui_18, 0);
	lv_obj_set_style_text_color(title_lbl, lv_color_hex(0x00F0FF), 0);
	lv_label_set_long_mode(title_lbl, LV_LABEL_LONG_SCROLL_CIRCULAR);
	lv_label_set_text(title_lbl, "");
	lv_obj_set_clickable(title_lbl, false);

	sub_lbl = lv_label_create(text_col);
	lv_obj_set_width(sub_lbl, LV_PCT(100));
	lv_obj_set_style_text_font(sub_lbl, &font_ui_14, 0);
	lv_obj_set_style_text_color(sub_lbl, lv_color_hex(0x7D93A8), 0);
	lv_label_set_long_mode(sub_lbl, LV_LABEL_LONG_DOT);
	lv_label_set_text(sub_lbl, "");
	lv_obj_set_clickable(sub_lbl, false);

	/* Circular Play/Pause icon button (40x40, extended hit area 56x56) */
	play_btn = lv_btn_create(bar_obj);
	lv_obj_set_size(play_btn, 40, 40);
	lv_obj_align(play_btn, LV_ALIGN_RIGHT_MID, -10, MP_PROG_H / 2);
	lv_obj_set_style_radius(play_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(play_btn, lv_color_hex(0x111C28), 0);
	lv_obj_set_style_bg_opa(play_btn, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(play_btn, 2, 0);
	lv_obj_set_style_border_color(play_btn, lv_color_hex(0xFF003C), 0);
	lv_obj_set_style_border_color(play_btn, lv_color_hex(0x00F0FF), LV_STATE_PRESSED);
	lv_obj_set_style_bg_color(play_btn, lv_color_hex(0x00F0FF), LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(play_btn, LV_OPA_20, LV_STATE_PRESSED);
	lv_obj_set_style_shadow_width(play_btn, 0, 0);
	lv_obj_set_style_pad_all(play_btn, 0, 0);
	lv_obj_set_ext_click_area(play_btn, 8);
	lv_obj_add_event_cb(play_btn, play_toggle_cb, LV_EVENT_CLICKED, NULL);

	play_icon = lv_image_create(play_btn);
	lv_image_set_src(play_icon, &icon_pause);
	lv_image_set_scale(play_icon, 160);
	lv_obj_set_style_image_recolor(play_icon, lv_color_hex(0xFF003C), 0);
	lv_obj_set_style_image_recolor_opa(play_icon, LV_OPA_COVER, 0);
	lv_obj_center(play_icon);
	lv_obj_set_clickable(play_icon, false);

	lv_obj_set_hidden(bar_obj, true);
	bar_visible = false;
}

bool miniplayer_is_visible(void) {
	return bar_visible;
}

int miniplayer_height(void) {
	return MP_CLEARANCE_H;
}

void miniplayer_set_visible(bool visible) {
	bar_visible = visible;
	if (!bar_obj) {
		return;
	}
	lv_obj_set_hidden(bar_obj, !visible);
	if (visible) {
		lv_obj_move_foreground(bar_obj);
	} else {
		thumb_clear();
	}
}

void miniplayer_sync(void) {
	if (!bar_obj) {
		return;
	}
	if (player_sheet_is_open() || !is_music_screen(lv_screen_active())) {
		bar_visible = false;
		lv_obj_set_hidden(bar_obj, true);
		thumb_clear();
		return;
	}
	const active_playback_origin_t *orig = playback_origin_get();
	device_state_t st;
	device_state_get(&st);
	/* Hide only when unloaded (Stop & Unload clears both origin and current_file). */
	if (!st.current_file[0] || orig->origin_type == SRC_NONE) {
		bar_visible = false;
		lv_obj_set_hidden(bar_obj, true);
		thumb_clear();
		return;
	}

	const char *name = st.metadata.title[0] ? st.metadata.title : st.current_file;
	if (!st.metadata.title[0]) {
		const char *slash = strrchr(name, '/');
		if (slash && slash[1]) {
			name = slash + 1;
		}
	}
	lv_label_set_text(title_lbl, name);

	if (st.metadata.artist[0]) {
		lv_label_set_text(sub_lbl, st.metadata.artist);
	} else if (st.progress_total_secs > 0) {
		char tbuf[40];
		int cur = (int)st.progress_current_secs;
		int tot = (int)st.progress_total_secs;
		snprintf(tbuf, sizeof(tbuf), "%d:%02d / %d:%02d", cur / 60, cur % 60, tot / 60, tot % 60);
		lv_label_set_text(sub_lbl, tbuf);
	} else {
		lv_label_set_text(sub_lbl, "");
	}

	/* Lazy 40x40 thumbnail load (cached per path, freed when hidden/unloaded) */
	thumb_ensure_for(st.current_file);

	/* Progress bar (0..1000) */
	int32_t promille = 0;
	if (st.progress_total_secs > 0.0) {
		promille = (int32_t)((st.progress_current_secs * 1000.0) / st.progress_total_secs);
		if (promille < 0) promille = 0;
		if (promille > 1000) promille = 1000;
	}
	lv_bar_set_value(prog_bar, promille, LV_ANIM_OFF);

	lv_color_t acc;
	if (st.status == AUDIO_STATUS_PLAYING) {
		acc = lv_color_hex(0x00F0FF);
		lv_image_set_src(play_icon, &icon_pause);
	} else if (st.status == AUDIO_STATUS_PAUSED) {
		acc = lv_color_hex(0xFCEE0A);
		lv_image_set_src(play_icon, &icon_play);
	} else {
		acc = lv_color_hex(0xFF003C);
		lv_image_set_src(play_icon, &icon_play);
	}
	lv_obj_set_style_bg_color(accent_bar, acc, 0);
	lv_obj_set_style_bg_color(prog_bar, acc, LV_PART_INDICATOR);

	bar_visible = true;
	lv_obj_set_hidden(bar_obj, false);
	lv_obj_move_foreground(bar_obj);
}
