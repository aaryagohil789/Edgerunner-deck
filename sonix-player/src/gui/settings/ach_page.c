#include "ach_page.h"

#include <stdio.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/settingsrow.h"
#include "src/system/achievements.h"
#include "src/gui/settings/rewind_page.h"

#define ACH_BG_DARK        lv_color_hex(0x0A0E14)
#define ACH_CARD_BG        lv_color_hex(0x101620)
#define ACH_ACID_YELLOW    lv_color_hex(0xFCEE0A)
#define ACH_NEON_CYAN      lv_color_hex(0x00F0FF)
#define ACH_EDGERUNNER_RED lv_color_hex(0xFF003C)
#define ACH_BORDER_DIM     lv_color_hex(0x233040)
#define ACH_TEXT_DIM       lv_color_hex(0x6E7C8C)
#define ACH_TEXT_DESC      lv_color_hex(0x9BA7B4)

lv_obj_t *ach_page_screen;

/* Street Cred Card widgets (updated in place on load) */
static lv_obj_t *g_cred_card;
static lv_obj_t *g_rank_label;
static lv_obj_t *g_risk_label;
static lv_obj_t *g_hours_label;
static lv_obj_t *g_count_label;
static lv_obj_t *g_progress_bar;
static lv_obj_t *g_next_label;

/* Badge row widgets (built once for all ACH_COUNT entries) */
typedef struct {
	lv_obj_t *card;
	lv_obj_t *marker;
	lv_obj_t *title;
	lv_obj_t *desc;
} ach_badge_row_t;

static ach_badge_row_t g_rows[ACH_COUNT];

static uint32_t next_rank_hours(ach_rank_t r) {
	switch (r) {
	case ACH_RANK_GONK:        return 5U;
	case ACH_RANK_ROOKIE_MERC: return 25U;
	case ACH_RANK_NETRUNNER:   return 100U;
	case ACH_RANK_SOLO:        return 250U;
	case ACH_RANK_FIXER:       return 500U;
	default:                   return 500U;
	}
}

static uint32_t prev_rank_hours(ach_rank_t r) {
	switch (r) {
	case ACH_RANK_ROOKIE_MERC:       return 5U;
	case ACH_RANK_NETRUNNER:         return 25U;
	case ACH_RANK_SOLO:              return 100U;
	case ACH_RANK_FIXER:             return 250U;
	case ACH_RANK_NIGHT_CITY_LEGEND: return 500U;
	default:                         return 0U;
	}
}

static void refresh_page(void) {
	ach_rank_t rank = achievements_get_rank();
	uint32_t total_secs = achievements_get_listen_seconds();
	uint32_t hrs = total_secs / 3600U;
	uint32_t mins = (total_secs % 3600U) / 60U;

	int unlocked_count = 0;
	for (int i = 0; i < ACH_COUNT; i++) {
		bool unlocked = achievements_is_unlocked((ach_id_t)i);
		if (unlocked) {
			unlocked_count++;
		}
		ach_badge_row_t *row = &g_rows[i];
		if (unlocked) {
			/* Red translucent cyberpunk overlay mask on completed achievements */
			lv_obj_set_style_border_color(row->card, ACH_EDGERUNNER_RED, 0);
			lv_obj_set_style_border_opa(row->card, LV_OPA_COVER, 0);
			lv_obj_set_style_bg_color(row->card, ACH_EDGERUNNER_RED, 0);
			lv_obj_set_style_bg_opa(row->card, LV_OPA_20, 0);
			lv_obj_set_style_blur_radius(row->card, 0, 0);
			lv_label_set_text(row->marker, "[X]");
			lv_obj_set_style_text_color(row->marker, ACH_ACID_YELLOW, 0);
			lv_obj_set_style_text_color(row->title, ACH_NEON_CYAN, 0);
			lv_obj_set_style_text_color(row->desc, lv_color_hex(0xE8F0F8), 0);
		} else {
			lv_obj_set_style_border_color(row->card, ACH_BORDER_DIM, 0);
			lv_obj_set_style_border_opa(row->card, LV_OPA_70, 0);
			lv_obj_set_style_bg_color(row->card, ACH_BG_DARK, 0);
			lv_obj_set_style_bg_opa(row->card, LV_OPA_COVER, 0);
			lv_label_set_text(row->marker, "[ ]");
			lv_obj_set_style_text_color(row->marker, ACH_TEXT_DIM, 0);
			lv_obj_set_style_text_color(row->title, ACH_TEXT_DIM, 0);
			lv_obj_set_style_text_color(row->desc, ACH_TEXT_DIM, 0);
		}
	}

	/* Top Street Cred card */
	lv_label_set_text(g_rank_label, achievements_rank_name(rank));
	lv_label_set_text_fmt(g_hours_label, "%u h %02u m", (unsigned)hrs, (unsigned)mins);
	lv_label_set_text_fmt(g_count_label, "%d / %d", unlocked_count, ACH_COUNT);

	bool cyber_risk = achievements_is_unlocked(ACH_TINNITUS_WARNING);
	if (cyber_risk) {
		lv_obj_set_style_border_color(g_cred_card, ACH_EDGERUNNER_RED, 0);
		lv_obj_set_hidden(g_risk_label, false);
	} else {
		lv_obj_set_style_border_color(g_cred_card, ACH_NEON_CYAN, 0);
		lv_obj_set_hidden(g_risk_label, true);
	}

	if (rank == ACH_RANK_NIGHT_CITY_LEGEND) {
		lv_bar_set_value(g_progress_bar, 100, LV_ANIM_OFF);
		lv_label_set_text(g_next_label, "MAX STREET CRED REACHED");
	} else {
		uint32_t prev_s = prev_rank_hours(rank) * 3600U;
		uint32_t next_s = next_rank_hours(rank) * 3600U;
		uint32_t span = next_s > prev_s ? (next_s - prev_s) : 1U;
		uint32_t done = total_secs > prev_s ? (total_secs - prev_s) : 0U;
		int pct = (int)((done * 100U) / span);
		if (pct > 100) pct = 100;
		lv_bar_set_value(g_progress_bar, pct, LV_ANIM_OFF);
		lv_label_set_text_fmt(g_next_label, "NEXT: %s (%u h)",
		                      achievements_rank_name((ach_rank_t)(rank + 1)),
		                      (unsigned)next_rank_hours(rank));
	}
}

static void rewind_open_btn_cb(lv_event_t *e) {
	(void)e;
	rewind_page_open(0);
}

static void screen_loaded_cb(lv_event_t *e) {
	(void)e;
	refresh_page();
}

void ach_page_init(gui_config_t *cfg) {
	rewind_page_init(cfg);
	ach_page_screen = lv_obj_create(NULL);
	lv_obj_t *container = settingsrow_page(ach_page_screen, cfg, "Street Cred & Badges");
	lv_obj_set_style_bg_color(ach_page_screen, ACH_BG_DARK, 0);
	lv_obj_set_style_bg_opa(ach_page_screen, LV_OPA_COVER, 0);
	lv_obj_set_style_pad_row(container, 10, 0);

	/* Street Cred Card */
	g_cred_card = lv_obj_create(container);
	lv_obj_set_width(g_cred_card, lv_pct(100));
	lv_obj_set_height(g_cred_card, LV_SIZE_CONTENT);
	lv_obj_set_style_bg_color(g_cred_card, ACH_CARD_BG, 0);
	lv_obj_set_style_bg_opa(g_cred_card, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(g_cred_card, 2, 0);
	lv_obj_set_style_border_width(g_cred_card, 1, 0);
	lv_obj_set_style_border_color(g_cred_card, ACH_NEON_CYAN, 0);
	lv_obj_set_style_shadow_width(g_cred_card, 0, 0);
	lv_obj_set_style_pad_all(g_cred_card, 14, 0);
	lv_obj_set_style_pad_row(g_cred_card, 6, 0);
	lv_obj_set_scrollable(g_cred_card, false);
	lv_obj_set_flex_flow(g_cred_card, LV_FLEX_FLOW_COLUMN);

	lv_obj_t *hdr_row = lv_obj_create(g_cred_card);
	lv_obj_set_width(hdr_row, lv_pct(100));
	lv_obj_set_height(hdr_row, LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(hdr_row, 0, 0);
	lv_obj_set_style_border_width(hdr_row, 0, 0);
	lv_obj_set_style_pad_all(hdr_row, 0, 0);
	lv_obj_set_scrollable(hdr_row, false);
	lv_obj_set_flex_flow(hdr_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(hdr_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	lv_obj_t *cred_tag = lv_label_create(hdr_row);
	lv_label_set_text(cred_tag, "STREET CRED");
	lv_obj_set_style_text_font(cred_tag, &font_ui_14, 0);
	lv_obj_set_style_text_color(cred_tag, ACH_TEXT_DESC, 0);

	g_risk_label = lv_label_create(hdr_row);
	lv_label_set_text(g_risk_label, "[!] CYBERPSYCHOSIS RISK");
	lv_obj_set_style_text_font(g_risk_label, &font_ui_14, 0);
	lv_obj_set_style_text_color(g_risk_label, ACH_EDGERUNNER_RED, 0);
	lv_obj_set_hidden(g_risk_label, true);

	g_rank_label = lv_label_create(g_cred_card);
	lv_obj_set_width(g_rank_label, lv_pct(100));
	lv_obj_set_style_text_font(g_rank_label, &font_ui_26, 0);
	lv_obj_set_style_text_color(g_rank_label, ACH_ACID_YELLOW, 0);
	lv_label_set_text(g_rank_label, "");

	lv_obj_t *stats_row = lv_obj_create(g_cred_card);
	lv_obj_set_width(stats_row, lv_pct(100));
	lv_obj_set_height(stats_row, LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(stats_row, 0, 0);
	lv_obj_set_style_border_width(stats_row, 0, 0);
	lv_obj_set_style_pad_all(stats_row, 0, 0);
	lv_obj_set_scrollable(stats_row, false);
	lv_obj_set_flex_flow(stats_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(stats_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	g_hours_label = lv_label_create(stats_row);
	lv_obj_set_style_text_font(g_hours_label, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(g_hours_label, ACH_NEON_CYAN, 0);
	lv_label_set_text(g_hours_label, "0 h 00 m");

	g_count_label = lv_label_create(stats_row);
	lv_obj_set_style_text_font(g_count_label, &font_ui_20_bold, 0);
	lv_obj_set_style_text_color(g_count_label, ACH_ACID_YELLOW, 0);
	lv_label_set_text(g_count_label, "0 / 15");

	g_progress_bar = lv_bar_create(g_cred_card);
	lv_obj_set_width(g_progress_bar, lv_pct(100));
	lv_obj_set_height(g_progress_bar, 8);
	lv_bar_set_range(g_progress_bar, 0, 100);
	lv_obj_set_style_bg_color(g_progress_bar, ACH_BORDER_DIM, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(g_progress_bar, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_radius(g_progress_bar, 1, LV_PART_MAIN);
	lv_obj_set_style_bg_color(g_progress_bar, ACH_NEON_CYAN, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(g_progress_bar, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_radius(g_progress_bar, 1, LV_PART_INDICATOR);

	lv_obj_t *rw_btn = lv_btn_create(g_cred_card);
	lv_obj_set_width(rw_btn, lv_pct(100));
	lv_obj_set_height(rw_btn, 38);
	lv_obj_set_style_bg_color(rw_btn, ACH_NEON_CYAN, 0);
	lv_obj_set_style_bg_opa(rw_btn, LV_OPA_10, 0);
	lv_obj_set_style_border_width(rw_btn, 1, 0);
	lv_obj_set_style_border_color(rw_btn, ACH_NEON_CYAN, 0);
	lv_obj_set_style_radius(rw_btn, 2, 0);
	lv_obj_set_style_shadow_width(rw_btn, 0, 0);
	lv_obj_add_event_cb(rw_btn, rewind_open_btn_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *rw_lbl = lv_label_create(rw_btn);
	lv_label_set_text(rw_lbl, "NETWATCH // 365-DAY REWIND");
	lv_obj_set_style_text_font(rw_lbl, &font_ui_14, 0);
	lv_obj_set_style_text_color(rw_lbl, ACH_NEON_CYAN, 0);
	lv_obj_center(rw_lbl);

	g_next_label = lv_label_create(g_cred_card);
	lv_obj_set_width(g_next_label, lv_pct(100));
	lv_obj_set_style_text_font(g_next_label, &font_ui_14, 0);
	lv_obj_set_style_text_color(g_next_label, ACH_TEXT_DESC, 0);
	lv_label_set_text(g_next_label, "");

	/* Badges section header */
	lv_obj_t *sec_lbl = lv_label_create(container);
	lv_label_set_text(sec_lbl, "BADGES");
	lv_obj_set_width(sec_lbl, lv_pct(100));
	lv_obj_set_style_text_font(sec_lbl, &font_ui_16, 0);
	lv_obj_set_style_text_color(sec_lbl, ACH_ACID_YELLOW, 0);
	lv_obj_set_style_pad_top(sec_lbl, 6, 0);
	lv_obj_set_style_pad_hor(sec_lbl, 4, 0);

	/* All 15 badge rows (built once, updated in place) */
	for (int i = 0; i < ACH_COUNT; i++) {
		const ach_meta_t *meta = achievements_get_meta((ach_id_t)i);

		lv_obj_t *card = lv_obj_create(container);
		lv_obj_set_width(card, lv_pct(100));
		lv_obj_set_height(card, LV_SIZE_CONTENT);
		lv_obj_set_style_radius(card, 2, 0);
		lv_obj_set_style_border_width(card, 1, 0);
		lv_obj_set_style_shadow_width(card, 0, 0);
		lv_obj_set_style_pad_hor(card, 12, 0);
		lv_obj_set_style_pad_ver(card, 10, 0);
		lv_obj_set_style_pad_column(card, 10, 0);
		lv_obj_set_scrollable(card, false);
		lv_obj_set_event_bubble(card, true);
		lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

		lv_obj_t *marker = lv_label_create(card);
		lv_obj_set_style_text_font(marker, &font_ui_18, 0);
		lv_label_set_text(marker, "[ ]");

		lv_obj_t *text_col = lv_obj_create(card);
		lv_obj_set_flex_grow(text_col, 1);
		lv_obj_set_height(text_col, LV_SIZE_CONTENT);
		lv_obj_set_style_bg_opa(text_col, 0, 0);
		lv_obj_set_style_border_width(text_col, 0, 0);
		lv_obj_set_style_pad_all(text_col, 0, 0);
		lv_obj_set_style_pad_row(text_col, 2, 0);
		lv_obj_set_scrollable(text_col, false);
		lv_obj_set_event_bubble(text_col, true);
		lv_obj_set_flex_flow(text_col, LV_FLEX_FLOW_COLUMN);

		lv_obj_t *title = lv_label_create(text_col);
		lv_obj_set_width(title, lv_pct(100));
		lv_obj_set_style_text_font(title, &font_ui_20_bold, 0);
		lv_label_set_text(title, meta ? meta->title : "");

		lv_obj_t *desc = lv_label_create(text_col);
		lv_obj_set_width(desc, lv_pct(100));
		lv_label_set_long_mode(desc, LV_LABEL_LONG_WRAP);
		lv_obj_set_style_text_font(desc, &font_ui_16, 0);
		lv_label_set_text(desc, meta ? meta->desc : "");

		g_rows[i].card = card;
		g_rows[i].marker = marker;
		g_rows[i].title = title;
		g_rows[i].desc = desc;
	}

	lv_obj_add_event_cb(ach_page_screen, screen_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	refresh_page();
}
