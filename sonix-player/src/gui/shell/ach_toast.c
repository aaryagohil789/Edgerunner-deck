#include "ach_toast.h"

#include "lvgl/lvgl.h"

#include "src/gui/fonts/fonts.h"
#include "src/system/achievements.h"

/* Edgerunner HUD palette */
#define ACH_BG_COLOR      lv_color_hex(0x0A0E14)
#define ACH_ACID_YELLOW   lv_color_hex(0xFCEE0A)
#define ACH_NEON_CYAN     lv_color_hex(0x00F0FF)
#define ACH_EDGERUNNER_RED lv_color_hex(0xFF003C)
#define ACH_TEXT_DIM      lv_color_hex(0x9BA7B4)

#define ACH_POLL_MS       250
#define ACH_SHOW_MS       3500
#define ACH_ANIM_IN_MS    260
#define ACH_ANIM_OUT_MS   260
#define ACH_WIDTH         420
#define ACH_TOP_GAP       10

static int32_t g_top_y = 48;
static lv_obj_t *g_toast_obj = NULL;
static lv_timer_t *g_poll_timer = NULL;
static lv_timer_t *g_hide_timer = NULL;
static bool g_showing = false;

static void anim_y_cb(void *obj, int32_t v) {
	lv_obj_set_y((lv_obj_t *)obj, v);
}

static void anim_opa_cb(void *obj, int32_t v) {
	lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)v, 0);
}

static void anim_border_opa_cb(void *obj, int32_t v) {
	lv_obj_set_style_border_opa((lv_obj_t *)obj, (lv_opa_t)v, 0);
}

static void destroy_toast(void) {
	if (g_toast_obj) {
		lv_anim_delete(g_toast_obj, NULL);
		lv_obj_delete(g_toast_obj);
		g_toast_obj = NULL;
	}
	g_showing = false;
}

static void fade_out_done_cb(lv_anim_t *a) {
	(void)a;
	destroy_toast();
}

static void hide_timer_cb(lv_timer_t *t) {
	(void)t;
	if (!g_toast_obj) {
		g_showing = false;
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, g_toast_obj);
	lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
	lv_anim_set_duration(&a, ACH_ANIM_OUT_MS);
	lv_anim_set_exec_cb(&a, anim_opa_cb);
	lv_anim_set_completed_cb(&a, fade_out_done_cb);
	lv_anim_start(&a);

	if (g_hide_timer) {
		lv_timer_pause(g_hide_timer);
	}
}

static void show_event(const ach_event_t *ev) {
	destroy_toast();

	lv_color_t border_col = ACH_ACID_YELLOW;
	lv_color_t title_col = ACH_NEON_CYAN;
	const char *header = "[!] ACHIEVEMENT UNLOCKED";
	const char *title = "";
	const char *desc = "";
	bool pulse = false;

	if (ev->kind == ACH_TOAST_RANK_UP) {
		border_col = ACH_NEON_CYAN;
		title_col = ACH_NEON_CYAN;
		header = "STREET CRED UP";
		title = achievements_rank_name((ach_rank_t)ev->id);
		desc = "New Night City rank reached";
	} else {
		const ach_meta_t *m = achievements_get_meta((ach_id_t)ev->id);
		if (!m) {
			return;
		}
		title = m->title;
		desc = m->desc;
		if (ev->kind == ACH_TOAST_WARNING) {
			border_col = ACH_EDGERUNNER_RED;
			title_col = ACH_EDGERUNNER_RED;
			header = "CYBERPSYCHOSIS WARNING";
			pulse = true;
		}
	}

	lv_obj_t *box = lv_obj_create(lv_layer_top());
	lv_obj_set_width(box, ACH_WIDTH);
	lv_obj_set_height(box, LV_SIZE_CONTENT);
	lv_obj_align(box, LV_ALIGN_TOP_MID, 0, g_top_y - 24);
	lv_obj_set_style_bg_color(box, ACH_BG_COLOR, 0);
	lv_obj_set_style_bg_opa(box, LV_OPA_90, 0);
	lv_obj_set_style_radius(box, 2, 0);
	lv_obj_set_style_border_width(box, 1, 0);
	lv_obj_set_style_border_color(box, border_col, 0);
	lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
	lv_obj_set_style_shadow_width(box, 0, 0);
	lv_obj_set_style_pad_hor(box, 14, 0);
	lv_obj_set_style_pad_ver(box, 10, 0);
	lv_obj_set_style_pad_row(box, 2, 0);
	lv_obj_set_scrollable(box, false);
	lv_obj_set_clickable(box, false);
	lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
	lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

	lv_obj_t *hdr_lbl = lv_label_create(box);
	lv_label_set_text(hdr_lbl, header);
	lv_obj_set_style_text_font(hdr_lbl, &font_ui_14, 0);
	lv_obj_set_style_text_color(hdr_lbl, border_col, 0);
	lv_obj_set_width(hdr_lbl, lv_pct(100));

	lv_obj_t *title_lbl = lv_label_create(box);
	lv_label_set_text(title_lbl, title);
	lv_obj_set_style_text_font(title_lbl, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(title_lbl, title_col, 0);
	lv_obj_set_width(title_lbl, lv_pct(100));

	if (desc && desc[0]) {
		lv_obj_t *desc_lbl = lv_label_create(box);
		lv_label_set_text(desc_lbl, desc);
		lv_obj_set_style_text_font(desc_lbl, &font_ui_16, 0);
		lv_obj_set_style_text_color(desc_lbl, ACH_TEXT_DIM, 0);
		lv_obj_set_width(desc_lbl, lv_pct(100));
	}

	g_toast_obj = box;
	g_showing = true;

	/* Slide in from just above top_y */
	lv_anim_t a_y;
	lv_anim_init(&a_y);
	lv_anim_set_var(&a_y, box);
	lv_anim_set_values(&a_y, g_top_y - 24, g_top_y);
	lv_anim_set_duration(&a_y, ACH_ANIM_IN_MS);
	lv_anim_set_path_cb(&a_y, lv_anim_path_ease_out);
	lv_anim_set_exec_cb(&a_y, anim_y_cb);
	lv_anim_start(&a_y);

	lv_anim_t a_opa;
	lv_anim_init(&a_opa);
	lv_anim_set_var(&a_opa, box);
	lv_anim_set_values(&a_opa, LV_OPA_TRANSP, LV_OPA_COVER);
	lv_anim_set_duration(&a_opa, ACH_ANIM_IN_MS);
	lv_anim_set_exec_cb(&a_opa, anim_opa_cb);
	lv_anim_start(&a_opa);

	if (pulse) {
		lv_anim_t a_pulse;
		lv_anim_init(&a_pulse);
		lv_anim_set_var(&a_pulse, box);
		lv_anim_set_values(&a_pulse, LV_OPA_COVER, LV_OPA_40);
		lv_anim_set_duration(&a_pulse, 420);
		lv_anim_set_playback_duration(&a_pulse, 420);
		lv_anim_set_repeat_count(&a_pulse, LV_ANIM_REPEAT_INFINITE);
		lv_anim_set_exec_cb(&a_pulse, anim_border_opa_cb);
		lv_anim_start(&a_pulse);
	}

	lv_timer_set_period(g_hide_timer, ACH_SHOW_MS);
	lv_timer_reset(g_hide_timer);
	lv_timer_resume(g_hide_timer);
}

static void poll_timer_cb(lv_timer_t *t) {
	(void)t;
	if (g_showing) {
		return;
	}
	ach_event_t ev;
	if (achievements_pop_event(&ev)) {
		show_event(&ev);
	}
}

void ach_toast_init(gui_config_t *cfg) {
	if (cfg && cfg->top_bar_height > 0) {
		g_top_y = (int32_t)cfg->top_bar_height + ACH_TOP_GAP;
	}
	if (!g_hide_timer) {
		g_hide_timer = lv_timer_create(hide_timer_cb, ACH_SHOW_MS, NULL);
		lv_timer_pause(g_hide_timer);
	}
	if (!g_poll_timer) {
		g_poll_timer = lv_timer_create(poll_timer_cb, ACH_POLL_MS, NULL);
	}
}
