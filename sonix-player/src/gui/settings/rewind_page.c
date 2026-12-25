#include "src/system/library/library.h"
#include "rewind_page.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/toast.h"
#include "src/system/achievements.h"
#include "src/system/rewind.h"

#define RW_BG       lv_color_hex(0x000000)
#define RW_CARD     lv_color_hex(0x0A0E14)
#define RW_CYAN     lv_color_hex(0x00F0FF)
#define RW_YELLOW   lv_color_hex(0xFCEE0A)
#define RW_RED      lv_color_hex(0xFF003C)
#define RW_DIM      lv_color_hex(0x7D93A8)
#define RW_BORDER   lv_color_hex(0x1E3040)

static gui_config_t *g_cfg;
static lv_obj_t *g_screen;
static lv_obj_t *g_tv;
static lv_obj_t *g_dots[5];
static lv_obj_t *g_cycle_lbl;
static lv_obj_t *g_prev_btn;
static lv_obj_t *g_next_btn;
static lv_obj_t *g_modal;

static rewind_summary_t *g_sum;
static cover_image_t g_top_cover;
static bool g_top_cover_valid;
static cover_image_t g_top_artist_cover;
static bool g_top_artist_cover_valid;
static uint16_t g_viewing_cycle = 1;

static const char *eq_label(uint8_t eq) {
	switch (eq) {
	case REWIND_EQ_BASS:   return "BASS";
	case REWIND_EQ_AIR:    return "AIR";
	case REWIND_EQ_HIGH:   return "HIGH";
	case REWIND_EQ_CUSTOM: return "CUSTOM";
	default:               return "FLAT";
	}
}

static void free_rewind_resources(void) {
	if (g_top_cover_valid) {
		cover_free(&g_top_cover);
		g_top_cover_valid = false;
	}
	if (g_top_artist_cover_valid) {
		cover_free(&g_top_artist_cover);
		g_top_artist_cover_valid = false;
	}
	free(g_sum);
	g_sum = NULL;
}

static void screen_delete_cb(lv_event_t *e) {
	(void)e;
	free_rewind_resources();
	g_screen = NULL;
	g_tv = NULL;
}

static void export_clicked_cb(lv_event_t *e) {
	(void)e;
	if (g_sum && rewind_export_txt(g_sum)) {
		toast_success("REPORT EXPORTED");
	} else {
		toast_error("EXPORT FAILED");
	}
}

static void tileview_changed_cb(lv_event_t *e) {
	(void)e;
	if (!g_tv || !g_cfg) return;
	int sx = (int)lv_obj_get_scroll_x(g_tv);
	int idx = (sx + g_cfg->screen_width / 2) / g_cfg->screen_width;
	if (idx < 0) idx = 0;
	if (idx > 4) idx = 4;
	for (int i = 0; i < 5; i++) {
		if (!g_dots[i]) continue;
		lv_obj_set_style_bg_color(g_dots[i], i == idx ? RW_CYAN : RW_BORDER, 0);
		lv_obj_set_size(g_dots[i], i == idx ? 20 : 8, 6);
	}
}

static lv_obj_t *add_page_tile(lv_obj_t *parent, int w, int h) {
	lv_obj_t *t = lv_obj_create(parent);
	lv_obj_set_size(t, w, h);
	lv_obj_set_scrollable(t, false);
	lv_obj_set_style_border_width(t, 0, 0);
	lv_obj_set_style_radius(t, 0, 0);
	lv_obj_set_style_bg_color(t, RW_BG, 0);
	lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
	lv_obj_set_snappable(t, true);
	return t;
}

static lv_obj_t *make_card_shell(lv_obj_t *tile, const char *hdr_text) {
	lv_obj_set_style_bg_color(tile, RW_BG, 0);
	lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
	lv_obj_set_style_pad_all(tile, 20, 0);

	lv_obj_t *card = lv_obj_create(tile);
	lv_obj_set_size(card, lv_pct(100), lv_pct(100));
	lv_obj_set_style_bg_color(card, RW_CARD, 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(card, 1, 0);
	lv_obj_set_style_border_color(card, RW_CYAN, 0);
	lv_obj_set_style_border_opa(card, LV_OPA_70, 0);
	lv_obj_set_style_radius(card, 2, 0);
	lv_obj_set_style_pad_all(card, 18, 0);
	lv_obj_set_style_pad_row(card, 10, 0);
	lv_obj_set_style_shadow_width(card, 0, 0);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scrollable(card, false);

	lv_obj_t *hdr = lv_label_create(card);
	lv_label_set_text(hdr, hdr_text);
	lv_obj_set_style_text_font(hdr, &font_ui_16, 0);
	lv_obj_set_style_text_color(hdr, RW_CYAN, 0);

	return card;
}


/* Read-only lookup into library.db for 02 // TOP SIGNAL, 03 // TOP 5 AUDIO SHARDS,
 * and 04 // MOST SYNCED FIXERS. Resolves real file paths (for cover art) and upgrades
 * filename/Unknown Artist fallbacks in memory only. Never modifies Rewind/stats files. */
static uint32_t rw_fnv1a32(const char *s, bool lower_trim) {
	uint32_t h = 2166136261U;
	if (!s) return h;
	const unsigned char *p = (const unsigned char *)s;
	while (lower_trim && *p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
	size_t len = strlen((const char *)p);
	while (lower_trim && len > 0) {
		unsigned char c = p[len - 1];
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n') len--;
		else break;
	}
	for (size_t i = 0; i < len; i++) {
		unsigned char c = p[i];
		if (lower_trim && c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
		h ^= c;
		h *= 16777619U;
	}
	return h;
}

static bool rw_load_cover_any(const char *path, int size, cover_image_t *out) {
	if (!path || !path[0]) return false;
	if (cover_thumb_load(path, false, size, out)) return true;
	return cover_load_for_file(path, size, size, COVER_FIT_COVER, out);
}

typedef struct {
	rewind_summary_t *sum;
	char *artist_path;
	size_t artist_path_sz;
} rw_lib_ctx_t;

static bool rw_lib_match_cb(const char *name, const char *path, const char *artist, void *user) {
	rw_lib_ctx_t *ctx = user;
	if (!ctx || !path || !path[0]) return true;
	uint32_t ph = rw_fnv1a32(path, false);
	const char *base = strrchr(path, '/');
	base = base ? base + 1 : path;
	for (int k = 0; k < 5; k++) {
		rewind_song_stat_t *s = &ctx->sum->top_songs[k];
		if (!s->hash || s->path[0]) continue;
		bool hit = (ph == s->hash) || (s->title[0] && strcasecmp(base, s->title) == 0);
		if (hit) {
			snprintf(s->path, sizeof(s->path), "%s", path);
			if (name && name[0]) {
				snprintf(s->title, sizeof(s->title), "%s", name);
			}
			if (artist && artist[0] && (!s->artist[0] || strcmp(s->artist, "Unknown Artist") == 0)) {
				snprintf(s->artist, sizeof(s->artist), "%s", artist);
			}
		}
	}
	if (artist && artist[0]) {
		uint32_t ah = rw_fnv1a32(artist, true);
		for (int k = 0; k < 5; k++) {
			rewind_artist_stat_t *a = &ctx->sum->top_artists[k];
			if (!a->hash || a->hash != ah) continue;
			if (!a->artist[0] || strcmp(a->artist, "Unknown Artist") == 0) {
				snprintf(a->artist, sizeof(a->artist), "%s", artist);
			}
			if (k == 0 && ctx->artist_path && !ctx->artist_path[0]) {
				snprintf(ctx->artist_path, ctx->artist_path_sz, "%s", path);
			}
		}
	}
	return true;
}

static void resolve_rewind_from_library(rewind_summary_t *sum, char *artist_path_out, size_t artist_path_sz) {
	if (!sum) return;
	if (artist_path_out && artist_path_sz) artist_path_out[0] = '\0';
	library_index_t *ix = library_index_open(LIBRARY_LIST_TRACKS, LIBRARY_FILTER_NONE, NULL, LIBRARY_ORDER_DEFAULT, false);
	if (!ix) return;
	int total = library_index_count(ix);
	rw_lib_ctx_t ctx = { sum, artist_path_out, artist_path_sz };
	for (int off = 0; off < total; off += 64) {
		library_index_window(ix, off, 64, rw_lib_match_cb, &ctx);
	}
	library_index_close(ix);

	/* Rebuild top_artists[0..4] honestly in memory from per-track resolved
	 * library.db artists (top_songs[]), preserving any already-known non-Unknown
	 * artists from sum->top_artists[] without dumping legacy "Unknown Artist"
	 * totals onto a single artist. */
	{
		typedef struct {
			uint32_t hash;
			uint32_t total_sec;
			char artist[56];
			char sample_path[256];
		} rw_art_acc_t;
		rw_art_acc_t acc[12];
		int n_acc = 0;
		memset(acc, 0, sizeof(acc));

		/* 1. Accumulate per-track resolved artists & their actual total_sec */
		for (int s = 0; s < 5; s++) {
			const rewind_song_stat_t *sg = &sum->top_songs[s];
			if (!sg->hash || sg->total_sec == 0) continue;
			const char *an = (sg->artist[0] && strcmp(sg->artist, "Unknown Artist") != 0)
			                     ? sg->artist
			                     : "Unknown Artist";
			int idx = -1;
			for (int k = 0; k < n_acc; k++) {
				if (strcasecmp(acc[k].artist, an) == 0) {
					idx = k;
					break;
				}
			}
			if (idx < 0 && n_acc < 12) {
				idx = n_acc++;
				snprintf(acc[idx].artist, sizeof(acc[idx].artist), "%s", an);
				acc[idx].hash = rw_fnv1a32(an, true);
			}
			if (idx >= 0) {
				acc[idx].total_sec += sg->total_sec;
				if (!acc[idx].sample_path[0] && sg->path[0]) {
					snprintf(acc[idx].sample_path, sizeof(acc[idx].sample_path), "%s", sg->path);
				}
			}
		}

		/* 2. Carry forward already-known non-Unknown artists from sum->top_artists[]
		 *    (taking max total_sec so we neither double-count nor drop them). */
		for (int k = 0; k < 5; k++) {
			const rewind_artist_stat_t *a = &sum->top_artists[k];
			if (!a->hash || !a->artist[0] || strcmp(a->artist, "Unknown Artist") == 0) {
				continue;
			}
			int idx = -1;
			for (int j = 0; j < n_acc; j++) {
				if (strcasecmp(acc[j].artist, a->artist) == 0) {
					idx = j;
					break;
				}
			}
			if (idx >= 0) {
				if (a->total_sec > acc[idx].total_sec) {
					acc[idx].total_sec = a->total_sec;
				}
			} else if (n_acc < 12) {
				idx = n_acc++;
				snprintf(acc[idx].artist, sizeof(acc[idx].artist), "%s", a->artist);
				acc[idx].hash = a->hash;
				acc[idx].total_sec = a->total_sec;
			}
		}

		/* 3. Sort descending by total_sec (real artists preferred over Unknown on ties) */
		for (int i = 0; i < n_acc - 1; i++) {
			for (int j = i + 1; j < n_acc; j++) {
				bool i_unk = (strcmp(acc[i].artist, "Unknown Artist") == 0);
				bool j_unk = (strcmp(acc[j].artist, "Unknown Artist") == 0);
				if (acc[j].total_sec > acc[i].total_sec ||
				    (acc[j].total_sec == acc[i].total_sec && i_unk && !j_unk)) {
					rw_art_acc_t tmp = acc[i];
					acc[i] = acc[j];
					acc[j] = tmp;
				}
			}
		}

		/* 4. Write top 5 back in memory only */
		for (int i = 0; i < 5; i++) {
			if (i < n_acc) {
				sum->top_artists[i].hash = acc[i].hash;
				sum->top_artists[i].total_sec = acc[i].total_sec;
				snprintf(sum->top_artists[i].artist, sizeof(sum->top_artists[i].artist), "%s", acc[i].artist);
			} else {
				memset(&sum->top_artists[i], 0, sizeof(sum->top_artists[i]));
			}
		}
		if (artist_path_out && artist_path_sz && n_acc > 0 && acc[0].sample_path[0]) {
			snprintf(artist_path_out, artist_path_sz, "%s", acc[0].sample_path);
		}
	}

	/* Ensure #1 resolved artist has a sample track path for 48x48 cover art */
	if (artist_path_out && artist_path_sz && !artist_path_out[0] && sum->top_artists[0].hash) {
		for (int s = 0; s < 5; s++) {
			if (sum->top_songs[s].path[0] && sum->top_songs[s].artist[0] &&
			    strcasecmp(sum->top_songs[s].artist, sum->top_artists[0].artist) == 0) {
				snprintf(artist_path_out, artist_path_sz, "%s", sum->top_songs[s].path);
				break;
			}
		}
	}
}

static void build_rewind_screen(uint16_t cycle_idx);

static void cycle_nav_cb(lv_event_t *e) {
	int dir = (int)(intptr_t)lv_event_get_user_data(e);
	uint16_t max_c = rewind_current_cycle();
	int next = (int)g_viewing_cycle + dir;
	if (next < 1 || next > (int)max_c) {
		return;
	}
	rewind_page_open((uint16_t)next);
}

static void build_rewind_screen(uint16_t cycle_idx) {
	if (g_screen) {
		lv_obj_del(g_screen);
		g_screen = NULL;
	}
	free_rewind_resources();

	g_viewing_cycle = cycle_idx ? cycle_idx : rewind_current_cycle();
	g_sum = (rewind_summary_t *)calloc(1, sizeof(rewind_summary_t));
	if (!g_sum) {
		return;
	}
	rewind_aggregate(g_viewing_cycle, g_sum);
	char top_artist_path[512] = {0};
	resolve_rewind_from_library(g_sum, top_artist_path, sizeof(top_artist_path));

	g_screen = lv_obj_create(NULL);
	lv_obj_set_style_bg_color(g_screen, RW_BG, 0);
	lv_obj_set_style_bg_opa(g_screen, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(g_screen, false);
	lv_obj_add_event_cb(g_screen, screen_delete_cb, LV_EVENT_DELETE, NULL);

	/* Header bar (below status bar, clears floating back chevron & right bezel) */
	lv_obj_t *hdr = lv_obj_create(g_screen);
	lv_obj_set_size(hdr, g_cfg->screen_width - 40, 28);
	lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 86);
	lv_obj_set_scrollable(hdr, false);
	lv_obj_set_style_bg_opa(hdr, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(hdr, 0, 0);
	lv_obj_set_style_pad_all(hdr, 0, 0);
	lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(hdr, 6, 0);

	g_prev_btn = lv_btn_create(hdr);
	lv_obj_set_size(g_prev_btn, 34, 34);
	lv_obj_set_style_bg_opa(g_prev_btn, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(g_prev_btn, 0, 0);
	lv_obj_set_style_shadow_width(g_prev_btn, 0, 0);
	lv_obj_add_event_cb(g_prev_btn, cycle_nav_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(-1));
	lv_obj_t *pl = lv_label_create(g_prev_btn);
	lv_label_set_text(pl, "<");
	lv_obj_set_style_text_color(pl, RW_CYAN, 0);
	lv_obj_center(pl);

	g_cycle_lbl = lv_label_create(hdr);
	lv_obj_set_style_text_font(g_cycle_lbl, &font_ui_14, 0);
	lv_obj_set_style_text_color(g_cycle_lbl, RW_YELLOW, 0);
	if (g_sum->cycle_complete) {
		lv_label_set_text_fmt(g_cycle_lbl, "CYCLE %02u // 365D COMPLETE", (unsigned)g_viewing_cycle);
	} else if (g_sum->day_of_cycle > 0) {
		lv_label_set_text_fmt(g_cycle_lbl, "CYCLE %02u // DAY %u OF 365", (unsigned)g_viewing_cycle, (unsigned)g_sum->day_of_cycle);
	} else {
		lv_label_set_text_fmt(g_cycle_lbl, "CYCLE %02u // TRACE ACTIVE", (unsigned)g_viewing_cycle);
	}

	g_next_btn = lv_btn_create(hdr);
	lv_obj_set_size(g_next_btn, 34, 34);
	lv_obj_set_style_bg_opa(g_next_btn, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(g_next_btn, 0, 0);
	lv_obj_set_style_shadow_width(g_next_btn, 0, 0);
	lv_obj_add_event_cb(g_next_btn, cycle_nav_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(1));
	lv_obj_t *nl = lv_label_create(g_next_btn);
	lv_label_set_text(nl, ">");
	lv_obj_set_style_text_color(nl, RW_CYAN, 0);
	lv_obj_center(nl);

	uint16_t max_c = rewind_current_cycle();
	lv_obj_set_hidden(g_prev_btn, max_c <= 1 || g_viewing_cycle <= 1);
	lv_obj_set_hidden(g_next_btn, max_c <= 1 || g_viewing_cycle >= max_c);

	/* 5-card horizontal scroll-snap pager */
	int tv_w = g_cfg->screen_width;
	int tv_h = g_cfg->screen_height - 170;
	g_tv = lv_obj_create(g_screen);
	lv_obj_set_size(g_tv, tv_w, tv_h);
	lv_obj_align(g_tv, LV_ALIGN_TOP_MID, 0, 118);
	lv_obj_set_style_bg_color(g_tv, RW_BG, 0);
	lv_obj_set_style_bg_opa(g_tv, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(g_tv, 0, 0);
	lv_obj_set_style_pad_all(g_tv, 0, 0);
	lv_obj_set_style_pad_column(g_tv, 0, 0);
	lv_obj_set_flex_flow(g_tv, LV_FLEX_FLOW_ROW);
	lv_obj_set_scroll_dir(g_tv, LV_DIR_HOR);
	lv_obj_set_scroll_snap_x(g_tv, LV_SCROLL_SNAP_CENTER);
	lv_obj_set_scroll_one(g_tv, true);
	lv_obj_set_scrollbar_mode(g_tv, LV_SCROLLBAR_MODE_OFF);
	lv_obj_add_event_cb(g_tv, tileview_changed_cb, LV_EVENT_SCROLL_END, NULL);

	/* Card 1: NEURAL UPTIME */
	lv_obj_t *t0 = add_page_tile(g_tv, tv_w, tv_h);
	lv_obj_t *c0 = make_card_shell(t0, "01 // NEURAL UPTIME");
	uint32_t mins = g_sum->total_sec / 60U;
	uint32_t hrs = g_sum->total_sec / 3600U;
	lv_obj_t *big_m = lv_label_create(c0);
	lv_label_set_text_fmt(big_m, "%u MIN", (unsigned)mins);
	lv_obj_set_style_text_font(big_m, &font_ui_36_bold, 0);
	lv_obj_set_style_text_color(big_m, RW_YELLOW, 0);
	lv_obj_t *eq_l = lv_label_create(c0);
	lv_label_set_text_fmt(eq_l, "%u h %02u m  /  %.1f days", (unsigned)hrs, (unsigned)((g_sum->total_sec % 3600U) / 60U), (double)g_sum->total_sec / 86400.0);
	lv_obj_set_style_text_font(eq_l, &font_ui_18, 0);
	lv_obj_set_style_text_color(eq_l, RW_DIM, 0);
	lv_obj_t *pl_l = lv_label_create(c0);
	lv_label_set_text_fmt(pl_l, "COMPLETED SHARDS: %u", (unsigned)g_sum->total_plays);
	lv_obj_set_style_text_font(pl_l, &font_ui_18, 0);
	lv_obj_set_style_text_color(pl_l, RW_CYAN, 0);
	lv_obj_t *rk_l = lv_label_create(c0);
	lv_label_set_text_fmt(rk_l, "STREET CRED: %s", achievements_rank_name(achievements_get_rank()));
	lv_obj_set_style_text_font(rk_l, &font_ui_18, 0);
	lv_obj_set_style_text_color(rk_l, RW_YELLOW, 0);

	/* Card 2: TOP SIGNAL */
	lv_obj_t *t1 = add_page_tile(g_tv, tv_w, tv_h);
	lv_obj_t *c1 = make_card_shell(t1, "02 // TOP SIGNAL");
	lv_obj_t *cov_box = lv_obj_create(c1);
	lv_obj_set_size(cov_box, 160, 160);
	lv_obj_set_style_bg_color(cov_box, lv_color_hex(0x111C28), 0);
	lv_obj_set_style_border_width(cov_box, 2, 0);
	lv_obj_set_style_border_color(cov_box, RW_CYAN, 0);
	lv_obj_set_style_radius(cov_box, 2, 0);
	lv_obj_set_style_pad_all(cov_box, 0, 0);
	lv_obj_set_scrollable(cov_box, false);
	if (rw_load_cover_any(g_sum->top_songs[0].path, 156, &g_top_cover)) {
		g_top_cover_valid = true;
		lv_obj_t *im = lv_image_create(cov_box);
		lv_image_set_src(im, &g_top_cover.dsc);
		lv_obj_center(im);
	}
	lv_obj_t *s1_t = lv_label_create(c1);
	lv_obj_set_width(s1_t, lv_pct(100));
	lv_label_set_long_mode(s1_t, LV_LABEL_LONG_SCROLL_CIRCULAR);
	lv_label_set_text(s1_t, g_sum->top_songs[0].hash ? g_sum->top_songs[0].title : "NO SIGNAL YET");
	lv_obj_set_style_text_font(s1_t, &font_ui_22_bold, 0);
	lv_obj_set_style_text_color(s1_t, RW_YELLOW, 0);
	lv_obj_t *s1_a = lv_label_create(c1);
	lv_label_set_text(s1_a, g_sum->top_songs[0].hash ? g_sum->top_songs[0].artist : "PLAY MUSIC TO TRACE");
	lv_obj_set_style_text_font(s1_a, &font_ui_18, 0);
	lv_obj_set_style_text_color(s1_a, RW_DIM, 0);
	lv_obj_t *s1_m = lv_label_create(c1);
	lv_label_set_text_fmt(s1_m, "%u PLAYS  //  %u MIN", (unsigned)g_sum->top_songs[0].plays, (unsigned)(g_sum->top_songs[0].total_sec / 60U));
	lv_obj_set_style_text_font(s1_m, &font_ui_18, 0);
	lv_obj_set_style_text_color(s1_m, RW_CYAN, 0);

	/* Card 3: TOP 5 AUDIO SHARDS */
	lv_obj_t *t2 = add_page_tile(g_tv, tv_w, tv_h);
	lv_obj_t *c2 = make_card_shell(t2, "03 // TOP 5 AUDIO SHARDS");
	uint32_t max_p = g_sum->top_songs[0].plays ? g_sum->top_songs[0].plays : 1U;
	for (int i = 0; i < 5; i++) {
		if (!g_sum->top_songs[i].hash) continue;
		lv_obj_t *rl = lv_label_create(c2);
		lv_obj_set_width(rl, lv_pct(100));
		lv_label_set_long_mode(rl, LV_LABEL_LONG_DOT);
		lv_label_set_text_fmt(rl, "#%d %s  [%u]", i + 1, g_sum->top_songs[i].title, (unsigned)g_sum->top_songs[i].plays);
		lv_obj_set_style_text_font(rl, &font_ui_16, 0);
		lv_obj_set_style_text_color(rl, i == 0 ? RW_YELLOW : lv_color_hex(0xFFFFFF), 0);
		lv_obj_t *bar = lv_bar_create(c2);
		lv_obj_set_width(bar, lv_pct(100));
		lv_obj_set_height(bar, 8);
		lv_bar_set_range(bar, 0, (int32_t)max_p);
		lv_bar_set_value(bar, (int32_t)g_sum->top_songs[i].plays, LV_ANIM_OFF);
		lv_obj_set_style_bg_color(bar, RW_BORDER, LV_PART_MAIN);
		lv_obj_set_style_bg_color(bar, RW_CYAN, LV_PART_INDICATOR);
		lv_obj_set_style_radius(bar, 1, LV_PART_MAIN);
		lv_obj_set_style_radius(bar, 1, LV_PART_INDICATOR);
	}

	/* Card 4: MOST SYNCED FIXERS */
	lv_obj_t *t3 = add_page_tile(g_tv, tv_w, tv_h);
	lv_obj_t *c3 = make_card_shell(t3, "04 // MOST SYNCED FIXERS");
	uint32_t tot_art = g_sum->total_sec ? g_sum->total_sec : 1U;
	if (top_artist_path[0] && rw_load_cover_any(top_artist_path, 48, &g_top_artist_cover)) {
		g_top_artist_cover_valid = true;
		lv_obj_t *ab = lv_obj_create(c3);
		lv_obj_set_size(ab, 52, 52);
		lv_obj_set_style_bg_color(ab, lv_color_hex(0x111C28), 0);
		lv_obj_set_style_border_width(ab, 1, 0);
		lv_obj_set_style_border_color(ab, RW_CYAN, 0);
		lv_obj_set_style_radius(ab, 2, 0);
		lv_obj_set_style_pad_all(ab, 0, 0);
		lv_obj_set_scrollable(ab, false);
		lv_obj_t *aim = lv_image_create(ab);
		lv_image_set_src(aim, &g_top_artist_cover.dsc);
		lv_obj_center(aim);
	}
	for (int i = 0; i < 5; i++) {
		if (!g_sum->top_artists[i].hash) continue;
		unsigned pct = (unsigned)((g_sum->top_artists[i].total_sec * 100U) / tot_art);
		lv_obj_t *al = lv_label_create(c3);
		lv_obj_set_width(al, lv_pct(100));
		lv_label_set_long_mode(al, LV_LABEL_LONG_DOT);
		lv_label_set_text_fmt(al, "#%d %s — %u min (%u%%)", i + 1,
		                       g_sum->top_artists[i].artist,
		                       (unsigned)(g_sum->top_artists[i].total_sec / 60U), pct);
		lv_obj_set_style_text_font(al, &font_ui_16, 0);
		lv_obj_set_style_text_color(al, i == 0 ? RW_YELLOW : RW_CYAN, 0);
	}

	/* Card 5: SYSTEM ANOMALIES */
	lv_obj_t *t4 = add_page_tile(g_tv, tv_w, tv_h);
	lv_obj_t *c4 = make_card_shell(t4, "05 // SYSTEM ANOMALIES");
	lv_obj_t *ms_l = lv_label_create(c4);
	lv_obj_set_width(ms_l, lv_pct(100));
	lv_label_set_long_mode(ms_l, LV_LABEL_LONG_WRAP);
	if (g_sum->most_skipped.hash) {
		lv_label_set_text_fmt(ms_l, "MOST SKIPPED: %s (%u)", g_sum->most_skipped.title, (unsigned)g_sum->most_skipped.skips);
	} else {
		lv_label_set_text(ms_l, "MOST SKIPPED: NO ANOMALIES DETECTED");
	}
	lv_obj_set_style_text_font(ms_l, &font_ui_16, 0);
	lv_obj_set_style_text_color(ms_l, RW_RED, 0);

	lv_obj_t *pk_l = lv_label_create(c4);
	if (g_sum->peak_hour >= 0) {
		lv_label_set_text_fmt(pk_l, "PEAK HOUR: %02d:00", g_sum->peak_hour);
	} else {
		lv_label_set_text(pk_l, "PEAK HOUR: UNSYNCED");
	}
	lv_obj_set_style_text_font(pk_l, &font_ui_16, 0);
	lv_obj_set_style_text_color(pk_l, RW_CYAN, 0);

	lv_obj_t *eq_l2 = lv_label_create(c4);
	lv_label_set_text_fmt(eq_l2, "FAV EQ LOADOUT: %s", eq_label(g_sum->fav_eq));
	lv_obj_set_style_text_font(eq_l2, &font_ui_16, 0);
	lv_obj_set_style_text_color(eq_l2, RW_YELLOW, 0);

	uint32_t out_sum = g_sum->output_sec[0] + g_sum->output_sec[1] + g_sum->output_sec[2];
	unsigned wp = out_sum ? (unsigned)(((g_sum->output_sec[0] + g_sum->output_sec[2]) * 100U) / out_sum) : 0U;
	unsigned bp = out_sum ? (unsigned)((g_sum->output_sec[1] * 100U) / out_sum) : 0U;
	lv_obj_t *out_l = lv_label_create(c4);
	lv_label_set_text_fmt(out_l, "OUTPUT SPLIT: WIRED %u%% / BT %u%%", wp, bp);
	lv_obj_set_style_text_font(out_l, &font_ui_16, 0);
	lv_obj_set_style_text_color(out_l, RW_DIM, 0);

	lv_obj_t *exp_btn = lv_btn_create(c4);
	lv_obj_set_size(exp_btn, 180, 40);
	lv_obj_set_style_bg_color(exp_btn, RW_CARD, 0);
	lv_obj_set_style_border_width(exp_btn, 1, 0);
	lv_obj_set_style_border_color(exp_btn, RW_YELLOW, 0);
	lv_obj_set_style_radius(exp_btn, 2, 0);
	lv_obj_set_style_shadow_width(exp_btn, 0, 0);
	lv_obj_add_event_cb(exp_btn, export_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *exp_l = lv_label_create(exp_btn);
	lv_label_set_text(exp_l, "EXPORT .TXT");
	lv_obj_set_style_text_font(exp_l, &font_ui_16, 0);
	lv_obj_set_style_text_color(exp_l, RW_YELLOW, 0);
	lv_obj_center(exp_l);

	/* Bottom step indicator dots */
	lv_obj_t *dots_row = lv_obj_create(g_screen);
	lv_obj_set_size(dots_row, 140, 18);
	lv_obj_align(dots_row, LV_ALIGN_BOTTOM_MID, 0, -28);
	lv_obj_set_scrollable(dots_row, false);
	lv_obj_set_style_bg_opa(dots_row, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(dots_row, 0, 0);
	lv_obj_set_style_pad_all(dots_row, 0, 0);
	lv_obj_set_flex_flow(dots_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(dots_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(dots_row, 8, 0);
	for (int i = 0; i < 5; i++) {
		g_dots[i] = lv_obj_create(dots_row);
		lv_obj_set_size(g_dots[i], i == 0 ? 20 : 8, 6);
		lv_obj_set_style_radius(g_dots[i], 3, 0);
		lv_obj_set_style_border_width(g_dots[i], 0, 0);
		lv_obj_set_style_bg_color(g_dots[i], i == 0 ? RW_CYAN : RW_BORDER, 0);
		lv_obj_set_style_bg_opa(g_dots[i], LV_OPA_COVER, 0);
	}

	switcher_attach_back_gesture(g_screen);
}

void rewind_page_init(gui_config_t *cfg) {
	g_cfg = cfg;
}


void rewind_page_open(uint16_t cycle_index) {
	if (!g_cfg) {
		return;
	}
	build_rewind_screen(cycle_index);
	if (g_screen) {
		switch_screen(g_screen);
	}
}

static void modal_dismiss_cb(lv_event_t *e) {
	(void)e;
	if (g_modal) {
		lv_obj_del(g_modal);
		g_modal = NULL;
	}
}

static void modal_launch_cb(lv_event_t *e) {
	uint16_t cyc = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
	if (g_modal) {
		lv_obj_del(g_modal);
		g_modal = NULL;
	}
	rewind_page_open(cyc);
}

void rewind_show_rollover_modal(uint16_t completed_cycle) {
	if (g_modal) {
		return;
	}
	rewind_mark_rollover_notified(completed_cycle);
	g_modal = lv_obj_create(lv_layer_top());
	lv_obj_set_size(g_modal, 380, 210);
	lv_obj_center(g_modal);
	lv_obj_set_style_bg_color(g_modal, RW_CARD, 0);
	lv_obj_set_style_bg_opa(g_modal, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(g_modal, 2, 0);
	lv_obj_set_style_border_color(g_modal, RW_YELLOW, 0);
	lv_obj_set_style_radius(g_modal, 2, 0);
	lv_obj_set_style_pad_all(g_modal, 18, 0);
	lv_obj_set_style_pad_row(g_modal, 12, 0);
	lv_obj_set_flex_flow(g_modal, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(g_modal, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(g_modal, false);

	lv_obj_t *title = lv_label_create(g_modal);
	lv_label_set_text_fmt(title, "NETWATCH // 365-DAY CYCLE %02u COMPLETE", (unsigned)completed_cycle);
	lv_obj_set_width(title, lv_pct(100));
	lv_label_set_long_mode(title, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_font(title, &font_ui_18, 0);
	lv_obj_set_style_text_color(title, RW_YELLOW, 0);

	lv_obj_t *row = lv_obj_create(g_modal);
	lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(row, 0, 0);
	lv_obj_set_style_pad_all(row, 0, 0);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(row, false);

	lv_obj_t *launch = lv_btn_create(row);
	lv_obj_set_size(launch, 165, 42);
	lv_obj_set_style_bg_color(launch, RW_CYAN, 0);
	lv_obj_set_style_bg_opa(launch, LV_OPA_20, 0);
	lv_obj_set_style_border_width(launch, 1, 0);
	lv_obj_set_style_border_color(launch, RW_CYAN, 0);
	lv_obj_set_style_radius(launch, 2, 0);
	lv_obj_set_style_shadow_width(launch, 0, 0);
	lv_obj_add_event_cb(launch, modal_launch_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)completed_cycle);
	lv_obj_t *ll = lv_label_create(launch);
	lv_label_set_text(ll, "LAUNCH REWIND");
	lv_obj_set_style_text_font(ll, &font_ui_14, 0);
	lv_obj_set_style_text_color(ll, RW_CYAN, 0);
	lv_obj_center(ll);

	lv_obj_t *dismiss = lv_btn_create(row);
	lv_obj_set_size(dismiss, 120, 42);
	lv_obj_set_style_bg_color(dismiss, RW_CARD, 0);
	lv_obj_set_style_border_width(dismiss, 1, 0);
	lv_obj_set_style_border_color(dismiss, RW_RED, 0);
	lv_obj_set_style_radius(dismiss, 2, 0);
	lv_obj_set_style_shadow_width(dismiss, 0, 0);
	lv_obj_add_event_cb(dismiss, modal_dismiss_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *dl = lv_label_create(dismiss);
	lv_label_set_text(dl, "DISMISS");
	lv_obj_set_style_text_font(dl, &font_ui_14, 0);
	lv_obj_set_style_text_color(dl, RW_RED, 0);
	lv_obj_center(dl);
}
