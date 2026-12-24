#include "powermenu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reboot.h>
#include <time.h>
#include <unistd.h>

#include "lvgl/lvgl.h"

#include "src/gui/shell/gui.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/powermenu_bg.h"
#include "src/gui/shell/theme.h"
#include "src/system/device/clock.h"
#include "src/system/playback/device_state.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"
#include "src/system/device/system.h"
#include "src/system/streaming/qobuzcache.h"
#include "src/system/streaming/podcastcache.h"
#include "src/system/streaming/tidalcache.h"
#include "src/system/remote/dlna.h"
#include "src/system/streaming/radio.h"

// ---------------------------------------------------------------------------
// Edgerunner Power Menu overlay over the 480x800 blank HUD background plate.
// Keeps the exact drag-only commit threshold (SLIDE_COMMIT_PCT = 88),
// ADV_HITTEST knob-only dragging, and un-skewed interactive lv_slider.
// ---------------------------------------------------------------------------

#define SLIDE_WIDTH 380
#define SLIDE_HEIGHT 76
#define SLIDE_KNOB 64
#define SLIDE_COMMIT_PCT 88

#define SLIDE_OFF_Y 355
#define SLIDE_REBOOT_Y 485

#define HUD_BRACKET_Y 134
#define HUD_BAT_CX 195
#define HUD_CLK_CX 285
#define HUD_BRACKET_W 64

#define CANCEL_X 76
#define CANCEL_Y 680
#define CANCEL_W 328
#define CANCEL_H 52

#define HUD_RED    lv_color_hex(0xFF003C)
#define HUD_YELLOW lv_color_hex(0xFCEE0A)
#define HUD_CYAN   lv_color_hex(0x00F0FF)
#define HUD_OFF_BG lv_color_hex(0x140A10)
#define HUD_RST_BG lv_color_hex(0x0A1214)

static lv_obj_t *panel;
static lv_obj_t *bat_label;
static lv_obj_t *clk_label;

typedef struct {
	lv_obj_t *pill;     // skewed visual track frame
	lv_obj_t *fill;     // active progress bar inside pill
	lv_obj_t *knob_box; // skewed visual parallelogram knob
	lv_obj_t *slider;   // un-skewed invisible interactive lv_slider on panel
	lv_obj_t *knob_icon;
	lv_obj_t *label;
	int center_y;
	void (*action)(void);
} slide_t;

static slide_t slide_off;
static slide_t slide_reboot;

bool powermenu_is_open(void) { return panel && !lv_obj_is_hidden(panel); }

// ---------------------------------------------------------------------------
// header readout refresh (zero background timers)
// ---------------------------------------------------------------------------

static void refresh_hud_header(void) {
	if (bat_label) {
		char *raw = read_battery_percent();
		int pct = -1;
		if (raw) {
			pct = atoi(raw);
		}
		if (pct >= 0 && pct <= 100) {
			lv_label_set_text_fmt(bat_label, "%d%%", pct);
			lv_obj_set_style_text_color(bat_label, pct <= 20 ? HUD_RED : HUD_YELLOW, 0);
		} else {
			lv_label_set_text(bat_label, "--%");
			lv_obj_set_style_text_color(bat_label, HUD_YELLOW, 0);
		}
	}

	if (clk_label) {
		time_t now = time(NULL);
		struct tm tmv;
		char buf[16];
		if (localtime_r(&now, &tmv)) {
			clock_format_hm(buf, sizeof(buf), tmv.tm_hour, tmv.tm_min);
			lv_label_set_text(clk_label, buf);
		} else {
			lv_label_set_text(clk_label, "--:--");
		}
	}
}

// ---------------------------------------------------------------------------
// opening and closing
// ---------------------------------------------------------------------------

static void slide_reset(slide_t *s);

void powermenu_show(void) {
	if (!panel) {
		return;
	}

	refresh_hud_header();
	slide_reset(&slide_off);
	slide_reset(&slide_reboot);

	lv_obj_set_hidden(panel, false);
	lv_obj_move_foreground(panel);
	power_hold_screen_on(true);
}

static void hide(void) {
	if (panel) {
		lv_obj_set_hidden(panel, true);
	}
	power_hold_screen_on(false);
	power_notify_activity();
}

static void async_show_cb(void *unused) {
	(void)unused;
	powermenu_show();
}

void powermenu_request_show(void) { gui_post(async_show_cb, NULL); }

// Both actions flush first: the settings file and the thumbnail cache are
// written lazily, and a DAP that loses them on every shutdown would be worse
// than one that takes an extra moment to stop.
static void do_power_off(void) {
	printf("power: shutting down\n");
	power_shutdown();
}

static void do_reboot(void) {
	printf("power: rebooting\n");
	device_state_remember_flush();
	clock_shutdown();
	radio_store_close();
	qobuzcache_clear_on_exit();
	tidalcache_clear_on_exit();
	podcastcache_clear_on_exit();
	dlna_clear_on_exit();
	power_screen_off(); // same instant-feedback trick as the shutdown
	storage_release_for_shutdown();
	sync();

	// Through init, the same way down as power_shutdown(). `reboot(RB_AUTOBOOT)`
	// restarts the machine from inside this process: init's shutdown hooks never
	// run, so the daemons are not stopped and the writable filesystems are left
	// unmounted, apart from the card, which is released above either way.
	//
	// The syscall stays as the last resort, on the same eight-second guard, for
	// a firmware whose init never gets there.
	int rc = system("reboot");
	(void)rc;
	sleep(8);
	reboot(RB_AUTOBOOT);
	execl("/bin/sh", "sh", "-c", "reboot", (char *)NULL);
}

static void cancel_cb(lv_event_t *e) {
	(void)e;
	hide();
}

// ---------------------------------------------------------------------------
// draggable parallelogram sliders
// ---------------------------------------------------------------------------

static void slide_track_knob(slide_t *s) {
	int value = lv_slider_get_value(s->slider);
	int travel = SLIDE_WIDTH - SLIDE_HEIGHT;
	int knob_center = SLIDE_HEIGHT / 2 + (travel * value) / 100;

	/* Grow active fill bar inside the skewed visual track */
	int fill_w = knob_center;
	if (fill_w < 0) fill_w = 0;
	if (fill_w > SLIDE_WIDTH) fill_w = SLIDE_WIDTH;
	lv_obj_set_width(s->fill, fill_w);

	/* Move visual parallelogram knob inside pill coordinates */
	lv_obj_align(s->knob_box, LV_ALIGN_LEFT_MID, knob_center - SLIDE_KNOB / 2, 0);

	/* Fade hint text as knob advances */
	lv_obj_set_style_opa(s->label, (lv_opa_t)(LV_OPA_COVER - (LV_OPA_COVER * value) / 100), 0);
}

static void slide_reset(slide_t *s) {
	lv_slider_set_value(s->slider, 0, LV_ANIM_OFF);
	slide_track_knob(s);
}

static void slide_event_cb(lv_event_t *e) {
	slide_t *s = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);

	if (code == LV_EVENT_VALUE_CHANGED) {
		slide_track_knob(s);
		return;
	}

	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		if (lv_slider_get_value(s->slider) >= SLIDE_COMMIT_PCT) {
			s->action();
		} else {
			slide_reset(s); // not far enough: snap home
		}
	}
}

static void make_slide(lv_obj_t *parent, slide_t *s, int center_y,
                       const lv_image_dsc_t *icon, lv_color_t icon_tint,
                       lv_color_t track_bg, lv_color_t accent_col,
                       const char *text, void (*action)(void)) {
	s->action = action;
	s->center_y = center_y;

	int pill_y = center_y - SLIDE_HEIGHT / 2;

	/* Visual sharp rectangular HUD track (no skew_x: unsupported by lv_draw_sw) */
	s->pill = lv_obj_create(parent);
	lv_obj_set_size(s->pill, SLIDE_WIDTH, SLIDE_HEIGHT);
	lv_obj_align(s->pill, LV_ALIGN_TOP_MID, 0, pill_y);
	lv_obj_set_style_radius(s->pill, 2, 0);
	lv_obj_set_style_bg_color(s->pill, track_bg, 0);
	lv_obj_set_style_bg_opa(s->pill, LV_OPA_80, 0);
	lv_obj_set_style_border_width(s->pill, 2, 0);
	lv_obj_set_style_border_color(s->pill, accent_col, 0);
	lv_obj_set_style_border_opa(s->pill, LV_OPA_COVER, 0);
	lv_obj_set_style_pad_all(s->pill, 0, 0);
	lv_obj_set_style_shadow_width(s->pill, 0, 0);
	lv_obj_set_scrollable(s->pill, false);
	lv_obj_set_clickable(s->pill, false);

	/* Active progress fill bar behind label and knob */
	s->fill = lv_obj_create(s->pill);
	lv_obj_set_size(s->fill, 0, SLIDE_HEIGHT);
	lv_obj_align(s->fill, LV_ALIGN_LEFT_MID, 0, 0);
	lv_obj_set_style_radius(s->fill, 0, 0);
	lv_obj_set_style_bg_color(s->fill, accent_col, 0);
	lv_obj_set_style_bg_opa(s->fill, LV_OPA_40, 0);
	lv_obj_set_style_border_width(s->fill, 0, 0);
	lv_obj_set_style_pad_all(s->fill, 0, 0);
	lv_obj_set_scrollable(s->fill, false);
	lv_obj_set_clickable(s->fill, false);

	/* Hint label */
	s->label = lv_label_create(s->pill);
	lv_label_set_text(s->label, text);
	lv_obj_set_style_text_font(s->label, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(s->label, accent_col, 0);
	lv_obj_align(s->label, LV_ALIGN_CENTER, 24, 0);

	/* Visual parallelogram knob box inside the track */
	s->knob_box = lv_obj_create(s->pill);
	lv_obj_set_size(s->knob_box, SLIDE_KNOB, SLIDE_KNOB);
	lv_obj_set_style_radius(s->knob_box, 2, 0);
	lv_obj_set_style_bg_color(s->knob_box, accent_col, 0);
	lv_obj_set_style_bg_opa(s->knob_box, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(s->knob_box, 2, 0);
	lv_obj_set_style_border_color(s->knob_box, HUD_YELLOW, 0);
	lv_obj_set_style_border_opa(s->knob_box, LV_OPA_COVER, 0);
	lv_obj_set_style_shadow_width(s->knob_box, 0, 0);
	lv_obj_set_style_pad_all(s->knob_box, 0, 0);
	lv_obj_set_scrollable(s->knob_box, false);
	lv_obj_set_clickable(s->knob_box, false);

	/* Icon inside knob */
	s->knob_icon = lv_image_create(s->knob_box);
	lv_image_set_src(s->knob_icon, icon);
	lv_image_set_scale(s->knob_icon, 190);
	lv_obj_set_style_image_recolor(s->knob_icon, icon_tint, 0);
	lv_obj_set_style_image_recolor_opa(s->knob_icon, LV_OPA_COVER, 0);
	lv_obj_center(s->knob_icon);

	/* Un-skewed invisible interactive lv_slider sitting directly over the pill */
	s->slider = lv_slider_create(parent);
	lv_obj_set_size(s->slider, SLIDE_WIDTH - SLIDE_HEIGHT, SLIDE_HEIGHT);
	lv_obj_align(s->slider, LV_ALIGN_TOP_MID, 0, pill_y);
	lv_slider_set_range(s->slider, 0, 100);
	lv_slider_set_value(s->slider, 0, LV_ANIM_OFF);
	lv_obj_set_style_pad_all(s->slider, 0, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_KNOB);
	lv_obj_set_style_shadow_width(s->slider, 0, LV_PART_KNOB);
	lv_obj_set_style_pad_all(s->slider, (SLIDE_KNOB - SLIDE_HEIGHT) / 2, LV_PART_KNOB);

	/* Drag only, never tap */
	lv_obj_set_adv_hittest(s->slider, true);
	lv_obj_set_ext_click_area(s->slider, SLIDE_HEIGHT / 2);

	lv_obj_add_event_cb(s->slider, slide_event_cb, LV_EVENT_VALUE_CHANGED, s);
	lv_obj_add_event_cb(s->slider, slide_event_cb, LV_EVENT_RELEASED, s);
	lv_obj_add_event_cb(s->slider, slide_event_cb, LV_EVENT_PRESS_LOST, s);

	slide_track_knob(s);
}

void powermenu_init(gui_config_t *cfg) {
	panel = lv_obj_create(lv_layer_top());
	lv_obj_set_size(panel, cfg->screen_width, cfg->screen_height);
	lv_obj_align(panel, LV_ALIGN_TOP_LEFT, 0, 0);
	lv_obj_set_style_bg_color(panel, lv_color_hex(0x0A0E14), 0);
	lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(panel, 0, 0);
	lv_obj_set_style_radius(panel, 0, 0);
	lv_obj_set_style_pad_all(panel, 0, 0);
	lv_obj_set_scrollable(panel, false);
	lv_obj_set_hidden(panel, true);

	/* Full-screen 480x800 Edgerunner blank background plate */
	lv_obj_t *bg = lv_image_create(panel);
	lv_image_set_src(bg, &powermenu_bg);
	lv_obj_set_pos(bg, 0, 0);
	lv_obj_set_clickable(bg, false);

	/* Dynamic Header Bracket Labels: [ BAT% ] • [ HH:MM ] */
	bat_label = lv_label_create(panel);
	lv_obj_set_width(bat_label, HUD_BRACKET_W);
	lv_obj_set_style_text_align(bat_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_font(bat_label, &font_ui_16, 0);
	lv_obj_set_style_text_color(bat_label, HUD_YELLOW, 0);
	lv_label_set_text(bat_label, "--%");
	lv_obj_align(bat_label, LV_ALIGN_TOP_LEFT, HUD_BAT_CX - HUD_BRACKET_W / 2, HUD_BRACKET_Y - 10);

	clk_label = lv_label_create(panel);
	lv_obj_set_width(clk_label, HUD_BRACKET_W);
	lv_obj_set_style_text_align(clk_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_font(clk_label, &font_ui_16, 0);
	lv_obj_set_style_text_color(clk_label, HUD_CYAN, 0);
	lv_label_set_text(clk_label, "--:--");
	lv_obj_align(clk_label, LV_ALIGN_TOP_LEFT, HUD_CLK_CX - HUD_BRACKET_W / 2, HUD_BRACKET_Y - 10);

	/* Draggable parallelogram sliders */
	make_slide(panel, &slide_off, SLIDE_OFF_Y, &icon_power_off, lv_color_white(),
	           HUD_OFF_BG, HUD_RED, "SLIDE TO POWER OFF", do_power_off);

	make_slide(panel, &slide_reboot, SLIDE_REBOOT_Y, &icon_reboot, lv_color_hex(0x0A0E14),
	           HUD_RST_BG, HUD_CYAN, "SLIDE TO RESTART", do_reboot);

	/* Bottom Cancel hitbox aligned over baked-in CANCEL // RETURN TO DECK frame */
	lv_obj_t *cancel = lv_btn_create(panel);
	lv_obj_set_pos(cancel, CANCEL_X, CANCEL_Y);
	lv_obj_set_size(cancel, CANCEL_W, CANCEL_H);
	lv_obj_set_style_radius(cancel, 2, 0);
	lv_obj_set_style_bg_opa(cancel, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(cancel, 0, 0);
	lv_obj_set_style_shadow_width(cancel, 0, 0);
	lv_obj_set_style_bg_color(cancel, HUD_RED, LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(cancel, LV_OPA_20, LV_STATE_PRESSED);
	lv_obj_set_style_border_width(cancel, 1, LV_STATE_PRESSED);
	lv_obj_set_style_border_color(cancel, HUD_RED, LV_STATE_PRESSED);
	lv_obj_set_style_border_opa(cancel, LV_OPA_COVER, LV_STATE_PRESSED);
	lv_obj_add_event_cb(cancel, cancel_cb, LV_EVENT_CLICKED, NULL);
}
