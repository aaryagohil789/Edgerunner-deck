#include "rewind.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define REWIND_BLOOM_BYTES   2048U
#define REWIND_BLOOM_BITS    (REWIND_BLOOM_BYTES * 8U)
#define REWIND_TRACK_SLOTS   4096U
#define REWIND_ARTIST_SLOTS  1024U
#define REWIND_IO_BUF_BYTES  4096U

typedef struct {
	uint32_t hash;
	uint32_t artist_hash;
	uint32_t total_sec;
	uint32_t plays;
	uint32_t skips;
} trk_slot_t; /* 20 bytes * 4096 = 81,920 B */

typedef struct {
	uint32_t hash;
	uint32_t total_sec;
	uint32_t plays;
	uint32_t _pad;
} art_slot_t; /* 16 bytes * 1024 = 16,384 B */

/* Persistent RAM budget: 2048 + 32 + ~220 = ~2.3 KB (<= 2.5 KB). */
static uint8_t       g_bloom[REWIND_BLOOM_BYTES];
static rewind_meta_t g_meta;
static bool          g_rewind_power_safe = true;
static bool          g_inited;
static uint8_t       g_output_mode;
static uint8_t       g_eq_preset;

static struct {
	bool     active;
	bool     playing;
	uint32_t track_hash;
	uint32_t artist_hash;
	uint32_t duration_sec;
	uint64_t accum_ms;
	uint64_t last_mono_ms;
	uint64_t start_mono_ms;
	char     title[64];
	char     artist[56];
} g_sess;

static uint64_t mono_ms(void) {
	struct timespec ts;
	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
		return 0;
	}
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static uint32_t fnv1a_32_norm(const char *s, bool lower_trim) {
	uint32_t h = 2166136261U;
	if (!s) {
		return h;
	}
	const unsigned char *p = (const unsigned char *)s;
	while (lower_trim && *p && isspace(*p)) {
		p++;
	}
	size_t len = strlen((const char *)p);
	while (lower_trim && len > 0 && isspace(p[len - 1])) {
		len--;
	}
	for (size_t i = 0; i < len; i++) {
		unsigned char c = p[i];
		if (lower_trim) {
			c = (unsigned char)tolower(c);
		}
		h ^= c;
		h *= 16777619U;
	}
	return h;
}

static void bloom_add(uint32_t h) {
	uint32_t b1 = h & (REWIND_BLOOM_BITS - 1U);
	uint32_t b2 = ((h >> 16) ^ (h * 0x9E3779B1U)) & (REWIND_BLOOM_BITS - 1U);
	g_bloom[b1 >> 3] |= (uint8_t)(1U << (b1 & 7U));
	g_bloom[b2 >> 3] |= (uint8_t)(1U << (b2 & 7U));
}

static bool bloom_has(uint32_t h) {
	uint32_t b1 = h & (REWIND_BLOOM_BITS - 1U);
	uint32_t b2 = ((h >> 16) ^ (h * 0x9E3779B1U)) & (REWIND_BLOOM_BITS - 1U);
	return (g_bloom[b1 >> 3] & (uint8_t)(1U << (b1 & 7U))) &&
	       (g_bloom[b2 >> 3] & (uint8_t)(1U << (b2 & 7U)));
}

static void copy_str(char *dst, size_t dst_sz, const char *src) {
	if (!dst || dst_sz == 0) {
		return;
	}
	if (!src) {
		dst[0] = '\0';
		return;
	}
	size_t n = strlen(src);
	if (n >= dst_sz) {
		n = dst_sz - 1;
	}
	memcpy(dst, src, n);
	dst[n] = '\0';
}

static bool ensure_dir(void) {
	struct stat st;
	if (stat(REWIND_STATS_DIR, &st) == 0 && S_ISDIR(st.st_mode)) {
		return true;
	}
	return mkdir(REWIND_STATS_DIR, 0755) == 0 || errno == EEXIST;
}

static void meta_path(char *out, size_t sz) {
	snprintf(out, sz, "%s/rewind_meta.bin", REWIND_STATS_DIR);
}

static void cycle_path(uint16_t idx, char *out, size_t sz) {
	snprintf(out, sz, "%s/rewind_cycle_%02u.bin", REWIND_STATS_DIR, (unsigned)idx);
}

static void strings_path(char *out, size_t sz) {
	snprintf(out, sz, "%s/strings.idx", REWIND_STATS_DIR);
}

static void meta_save(void) {
	if (!g_rewind_power_safe || !ensure_dir()) {
		return;
	}
	char p[256], tmp[264];
	meta_path(p, sizeof(p));
	snprintf(tmp, sizeof(tmp), "%s.tmp", p);
	FILE *f = fopen(tmp, "wb");
	if (!f) {
		return;
	}
	(void)fwrite(&g_meta, sizeof(g_meta), 1, f);
	fflush(f);
	fsync(fileno(f));
	fclose(f);
	rename(tmp, p);
}

static void meta_load_or_init(void) {
	char p[256];
	meta_path(p, sizeof(p));
	FILE *f = fopen(p, "rb");
	if (f) {
		rewind_meta_t tmp;
		if (fread(&tmp, sizeof(tmp), 1, f) == 1 &&
		    tmp.magic == REWIND_META_MAGIC &&
		    tmp.version == REWIND_META_VERSION &&
		    tmp.cycle_index >= 1) {
			g_meta = tmp;
			fclose(f);
			return;
		}
		fclose(f);
	}
	memset(&g_meta, 0, sizeof(g_meta));
	g_meta.magic = REWIND_META_MAGIC;
	g_meta.version = REWIND_META_VERSION;
	g_meta.cycle_index = 1;
	int64_t now = (int64_t)time(NULL);
	g_meta.cycle_start_epoch = (now >= REWIND_VALID_EPOCH) ? now : 0;
	meta_save();
}

static void bloom_load_strings(void) {
	memset(g_bloom, 0, sizeof(g_bloom));
	char p[256];
	strings_path(p, sizeof(p));
	FILE *f = fopen(p, "rb");
	if (!f) {
		return;
	}
	rewind_string_entry_t e;
	while (fread(&e, sizeof(e), 1, f) == 1) {
		bloom_add(e.track_hash);
	}
	fclose(f);
}

static void sync_rtc_anchor(int64_t now) {
	if (now < REWIND_VALID_EPOCH) {
		return;
	}
	if (g_meta.cycle_start_epoch == 0) {
		int64_t anchor = now;
		if (g_meta.first_seen_uptime_sec > 86400U) {
			anchor = now - (int64_t)g_meta.first_seen_uptime_sec;
		}
		g_meta.cycle_start_epoch = anchor;
		meta_save();
	}
}

static void append_string_if_new(uint32_t th, uint32_t ah, const char *title, const char *artist) {
	if (!g_rewind_power_safe || bloom_has(th) || !ensure_dir()) {
		return;
	}
	rewind_string_entry_t e;
	memset(&e, 0, sizeof(e));
	e.track_hash = th;
	e.artist_hash = ah;
	copy_str(e.title, sizeof(e.title), title);
	copy_str(e.artist, sizeof(e.artist), artist);

	char p[256];
	strings_path(p, sizeof(p));
	FILE *f = fopen(p, "ab");
	if (!f) {
		return;
	}
	(void)fwrite(&e, sizeof(e), 1, f);
	fflush(f);
	fsync(fileno(f));
	fclose(f);
	bloom_add(th);
}

static void append_record(const rewind_record_t *rec) {
	if (!g_rewind_power_safe || !ensure_dir()) {
		return;
	}
	char p[256];
	cycle_path(g_meta.cycle_index, p, sizeof(p));
	FILE *f = fopen(p, "ab");
	if (!f) {
		return;
	}
	(void)fwrite(rec, sizeof(*rec), 1, f);
	fflush(f);
	fsync(fileno(f));
	fclose(f);
}

void rewind_init(void) {
	g_rewind_power_safe = true;
	memset(&g_sess, 0, sizeof(g_sess));
	meta_load_or_init();
	bloom_load_strings();
	g_inited = true;
}

void rewind_shutdown(void) {
	if (!g_inited) {
		return;
	}
	rewind_on_track_end(false);
	meta_save();
}

void rewind_set_output_mode(uint8_t mode) {
	if (mode <= REWIND_OUT_USBDAC) {
		g_output_mode = mode;
	}
}

void rewind_set_eq_preset(uint8_t eq) {
	if (eq <= REWIND_EQ_CUSTOM) {
		g_eq_preset = eq;
	}
}

void rewind_on_battery_percent(int pct) {
	if (pct <= 1 && g_rewind_power_safe) {
		/* Flush current session before halting writes */
		rewind_on_track_end(false);
		meta_save();
		g_rewind_power_safe = false;
	} else if (pct >= 2 && !g_rewind_power_safe) {
		g_rewind_power_safe = true;
	}
}

bool rewind_is_power_safe(void) {
	return g_rewind_power_safe;
}

uint16_t rewind_current_cycle(void) {
	return g_meta.cycle_index ? g_meta.cycle_index : 1;
}

void rewind_get_meta(rewind_meta_t *out) {
	if (out) {
		*out = g_meta;
	}
}

void rewind_on_track_start(const char *path, const char *title, const char *artist, uint32_t duration_sec) {
	if (!g_inited) {
		return;
	}
	if (g_sess.active) {
		rewind_on_track_end(false);
	}
	if (!path || !path[0]) {
		return;
	}
	const char *use_artist = (artist && artist[0]) ? artist : "Unknown Artist";
	const char *use_title = (title && title[0]) ? title : path;
	if (!title || !title[0]) {
		const char *sl = strrchr(path, '/');
		if (sl && sl[1]) {
			use_title = sl + 1;
		}
	}
	memset(&g_sess, 0, sizeof(g_sess));
	g_sess.active = true;
	g_sess.playing = true;
	g_sess.track_hash = fnv1a_32_norm(path, false);
	g_sess.artist_hash = fnv1a_32_norm(use_artist, true);
	g_sess.duration_sec = duration_sec;
	g_sess.last_mono_ms = mono_ms();
	g_sess.start_mono_ms = g_sess.last_mono_ms;
	copy_str(g_sess.title, sizeof(g_sess.title), use_title);
	copy_str(g_sess.artist, sizeof(g_sess.artist), use_artist);
}

void rewind_on_pause_resume(bool playing) {
	if (!g_sess.active) {
		return;
	}
	uint64_t now = mono_ms();
	if (g_sess.playing && now > g_sess.last_mono_ms) {
		g_sess.accum_ms += (now - g_sess.last_mono_ms);
	}
	g_sess.playing = playing;
	g_sess.last_mono_ms = now;
}

void rewind_on_seek(uint32_t old_pos_ms, uint32_t new_pos_ms) {
	(void)old_pos_ms;
	(void)new_pos_ms;
	if (!g_sess.active) {
		return;
	}
	uint64_t now = mono_ms();
	if (g_sess.playing && now > g_sess.last_mono_ms) {
		g_sess.accum_ms += (now - g_sess.last_mono_ms);
	}
	g_sess.last_mono_ms = now;
}

void rewind_on_track_end(bool user_skipped) {
	if (!g_sess.active) {
		return;
	}
	uint64_t now_m = mono_ms();
	if (g_sess.playing && now_m > g_sess.last_mono_ms) {
		g_sess.accum_ms += (now_m - g_sess.last_mono_ms);
	}
	uint32_t sec = (uint32_t)(g_sess.accum_ms / 1000ULL);
	uint32_t dur = g_sess.duration_sec;
	uint32_t th = g_sess.track_hash;
	uint32_t ah = g_sess.artist_hash;
	char title[64], artist[56];
	copy_str(title, sizeof(title), g_sess.title);
	copy_str(artist, sizeof(artist), g_sess.artist);
	memset(&g_sess, 0, sizeof(g_sess));

	if (sec < 2U) {
		return; /* rapid browsing ignored */
	}
	bool valid_play = (!user_skipped && sec >= 15U) ||
	                  (sec >= 30U) ||
	                  (dur > 0U && sec >= dur / 2U);
	uint8_t evt = 0;
	if (valid_play) {
		evt = REWIND_EVT_PLAY;
	} else if (user_skipped && sec >= 2U) {
		evt = REWIND_EVT_SKIP;
	} else {
		return;
	}

	int64_t wall = (int64_t)time(NULL);
	uint16_t day_off = 0xFFFFU;
	uint8_t hour = 255U;
	if (wall >= REWIND_VALID_EPOCH) {
		sync_rtc_anchor(wall);
		if (g_meta.cycle_start_epoch > 0 && wall >= g_meta.cycle_start_epoch) {
			int64_t d = (wall - g_meta.cycle_start_epoch) / 86400LL;
			day_off = (d > 364LL) ? 364U : (uint16_t)d;
		}
		time_t tt = (time_t)wall;
		struct tm tmb;
		if (localtime_r(&tt, &tmb)) {
			hour = (uint8_t)(tmb.tm_hour % 24);
		}
	} else {
		g_meta.first_seen_uptime_sec += sec;
	}

	rewind_record_t rec;
	memset(&rec, 0, sizeof(rec));
	rec.track_hash = th;
	rec.artist_hash = ah;
	rec.listened_sec = sec;
	rec.day_offset = day_off;
	rec.event_type = evt;
	rec.hour_of_day = hour;
	rec.output_mode = g_output_mode;
	rec.eq_preset = g_eq_preset;

	append_string_if_new(th, ah, title, artist);
	append_record(&rec);
}

bool rewind_check_rollover(bool is_idle) {
	if (!g_inited || !is_idle || !g_rewind_power_safe) {
		return false;
	}
	int64_t now = (int64_t)time(NULL);
	if (now < REWIND_VALID_EPOCH) {
		return false;
	}
	sync_rtc_anchor(now);
	if (g_meta.cycle_start_epoch <= 0) {
		return false;
	}
	if (now - g_meta.cycle_start_epoch >= REWIND_CYCLE_SEC) {
		g_meta.cycle_index++;
		g_meta.cycle_start_epoch = now;
		g_meta.popup_shown_flag = 0;
		meta_save();
		return true;
	}
	return false;
}

void rewind_mark_rollover_notified(uint16_t completed_cycle) {
	(void)completed_cycle;
	g_meta.popup_shown_flag = 1;
	meta_save();
}

static trk_slot_t *trk_lookup_or_insert(trk_slot_t *tbl, uint32_t *used, uint32_t th, uint32_t ah) {
	uint32_t mask = REWIND_TRACK_SLOTS - 1U;
	uint32_t i = (th * 2654435761U) & mask;
	for (uint32_t step = 0; step < REWIND_TRACK_SLOTS; step++) {
		uint32_t idx = (i + step) & mask;
		if (tbl[idx].hash == th) {
			return &tbl[idx];
		}
		if (tbl[idx].hash == 0) {
			if (*used >= (REWIND_TRACK_SLOTS * 85U) / 100U) {
				return NULL; /* cap at 85% load factor */
			}
			tbl[idx].hash = th ? th : 1U;
			tbl[idx].artist_hash = ah;
			(*used)++;
			return &tbl[idx];
		}
	}
	return NULL;
}

static art_slot_t *art_lookup_or_insert(art_slot_t *tbl, uint32_t *used, uint32_t ah) {
	uint32_t mask = REWIND_ARTIST_SLOTS - 1U;
	uint32_t i = (ah * 2654435761U) & mask;
	for (uint32_t step = 0; step < REWIND_ARTIST_SLOTS; step++) {
		uint32_t idx = (i + step) & mask;
		if (tbl[idx].hash == ah) {
			return &tbl[idx];
		}
		if (tbl[idx].hash == 0) {
			if (*used >= (REWIND_ARTIST_SLOTS * 85U) / 100U) {
				return NULL;
			}
			tbl[idx].hash = ah ? ah : 1U;
			(*used)++;
			return &tbl[idx];
		}
	}
	return NULL;
}

static void insert_top_song(rewind_song_stat_t top[5], const trk_slot_t *s) {
	for (int i = 0; i < 5; i++) {
		if (s->plays > top[i].plays ||
		    (s->plays == top[i].plays && s->total_sec > top[i].total_sec)) {
			for (int j = 4; j > i; j--) {
				top[j] = top[j - 1];
			}
			memset(&top[i], 0, sizeof(top[i]));
			top[i].hash = s->hash;
			top[i].plays = s->plays;
			top[i].skips = s->skips;
			top[i].total_sec = s->total_sec;
			break;
		}
	}
}

static void insert_top_artist(rewind_artist_stat_t top[5], const art_slot_t *s) {
	for (int i = 0; i < 5; i++) {
		if (s->total_sec > top[i].total_sec ||
		    (s->total_sec == top[i].total_sec && s->plays > top[i].plays)) {
			for (int j = 4; j > i; j--) {
				top[j] = top[j - 1];
			}
			memset(&top[i], 0, sizeof(top[i]));
			top[i].hash = s->hash;
			top[i].plays = s->plays;
			top[i].total_sec = s->total_sec;
			break;
		}
	}
}

bool rewind_aggregate(uint16_t cycle_index, rewind_summary_t *out) {
	if (!out) {
		return false;
	}
	memset(out, 0, sizeof(*out));
	out->cycle_index = cycle_index ? cycle_index : 1;
	out->peak_hour = -1;
	copy_str(out->most_skipped.title, sizeof(out->most_skipped.title), "NO ANOMALIES DETECTED");

	int64_t wall = (int64_t)time(NULL);
	if (wall >= REWIND_VALID_EPOCH && g_meta.cycle_start_epoch > 0 && wall >= g_meta.cycle_start_epoch) {
		int64_t d = (wall - g_meta.cycle_start_epoch) / 86400LL + 1LL;
		if (d >= 365LL) {
			out->day_of_cycle = 365;
			out->cycle_complete = true;
		} else {
			out->day_of_cycle = (uint16_t)d;
		}
	}

	char cp[256];
	cycle_path(out->cycle_index, cp, sizeof(cp));
	FILE *f = fopen(cp, "rb");
	if (!f) {
		return false;
	}

	trk_slot_t *ttbl = (trk_slot_t *)calloc(REWIND_TRACK_SLOTS, sizeof(trk_slot_t));
	art_slot_t *atbl = (art_slot_t *)calloc(REWIND_ARTIST_SLOTS, sizeof(art_slot_t));
	uint8_t *buf = (uint8_t *)calloc(1, REWIND_IO_BUF_BYTES);
	if (!ttbl || !atbl || !buf) {
		free(ttbl);
		free(atbl);
		free(buf);
		fclose(f);
		return false;
	}

	uint32_t t_used = 0, a_used = 0;
	size_t nread;
	while ((nread = fread(buf, 1, REWIND_IO_BUF_BYTES, f)) > 0) {
		size_t nrec = nread / sizeof(rewind_record_t);
		const rewind_record_t *recs = (const rewind_record_t *)buf;
		for (size_t i = 0; i < nrec; i++) {
			const rewind_record_t *r = &recs[i];
			out->record_count++;
			out->total_sec += r->listened_sec;
			if (r->hour_of_day < 24U) {
				out->hour_histogram[r->hour_of_day] += r->listened_sec;
			}
			if (r->output_mode < 3U) {
				out->output_sec[r->output_mode] += r->listened_sec;
			}
			if (r->eq_preset < 5U) {
				out->eq_sec[r->eq_preset] += r->listened_sec;
			}
			trk_slot_t *ts = trk_lookup_or_insert(ttbl, &t_used, r->track_hash ? r->track_hash : 1U, r->artist_hash ? r->artist_hash : 1U);
			art_slot_t *as = art_lookup_or_insert(atbl, &a_used, r->artist_hash ? r->artist_hash : 1U);
			if (r->event_type == REWIND_EVT_PLAY) {
				out->total_plays++;
				if (ts) {
					ts->plays++;
					ts->total_sec += r->listened_sec;
				}
				if (as) {
					as->plays++;
					as->total_sec += r->listened_sec;
				}
			} else if (r->event_type == REWIND_EVT_SKIP) {
				out->total_skips++;
				if (ts) {
					ts->skips++;
					ts->total_sec += r->listened_sec;
				}
			}
		}
	}
	fclose(f);

	uint32_t max_skip_cnt = 2; /* must be >= 3 */
	for (uint32_t i = 0; i < REWIND_TRACK_SLOTS; i++) {
		if (ttbl[i].hash == 0) {
			continue;
		}
		if (ttbl[i].plays > 0) {
			insert_top_song(out->top_songs, &ttbl[i]);
		}
		if (ttbl[i].skips > max_skip_cnt) {
			max_skip_cnt = ttbl[i].skips;
			out->most_skipped.hash = ttbl[i].hash;
			out->most_skipped.skips = ttbl[i].skips;
			out->most_skipped.plays = ttbl[i].plays;
			out->most_skipped.total_sec = ttbl[i].total_sec;
		}
	}
	for (uint32_t i = 0; i < REWIND_ARTIST_SLOTS; i++) {
		if (atbl[i].hash == 0) {
			continue;
		}
		if (atbl[i].total_sec > 0 || atbl[i].plays > 0) {
			insert_top_artist(out->top_artists, &atbl[i]);
		}
	}

	uint32_t best_h = 0;
	for (int h = 0; h < 24; h++) {
		if (out->hour_histogram[h] > best_h) {
			best_h = out->hour_histogram[h];
			out->peak_hour = h;
		}
	}
	uint32_t best_eq = 0;
	for (uint8_t e = 0; e < 5; e++) {
		if (out->eq_sec[e] > best_eq) {
			best_eq = out->eq_sec[e];
			out->fav_eq = e;
		}
	}

	/* Resolve winning hashes from strings.idx in 4 KB chunks */
	char sp[256];
	strings_path(sp, sizeof(sp));
	FILE *sf = fopen(sp, "rb");
	if (sf) {
		while ((nread = fread(buf, 1, REWIND_IO_BUF_BYTES, sf)) > 0) {
			size_t ne = nread / sizeof(rewind_string_entry_t);
			const rewind_string_entry_t *es = (const rewind_string_entry_t *)buf;
			for (size_t i = 0; i < ne; i++) {
				for (int k = 0; k < 5; k++) {
					if (out->top_songs[k].hash && out->top_songs[k].hash == es[i].track_hash) {
						copy_str(out->top_songs[k].title, sizeof(out->top_songs[k].title), es[i].title);
						copy_str(out->top_songs[k].artist, sizeof(out->top_songs[k].artist), es[i].artist);
					}
					if (out->top_artists[k].hash && out->top_artists[k].hash == es[i].artist_hash) {
						copy_str(out->top_artists[k].artist, sizeof(out->top_artists[k].artist), es[i].artist);
					}
				}
				if (out->most_skipped.hash && out->most_skipped.hash == es[i].track_hash) {
					copy_str(out->most_skipped.title, sizeof(out->most_skipped.title), es[i].title);
					copy_str(out->most_skipped.artist, sizeof(out->most_skipped.artist), es[i].artist);
				}
			}
		}
		fclose(sf);
	}

	free(ttbl);
	free(atbl);
	free(buf);
	return true;
}

static const char *eq_name(uint8_t eq) {
	switch (eq) {
	case REWIND_EQ_BASS:   return "BASS";
	case REWIND_EQ_AIR:    return "AIR";
	case REWIND_EQ_HIGH:   return "HIGH";
	case REWIND_EQ_CUSTOM: return "CUSTOM";
	default:               return "FLAT";
	}
}

bool rewind_export_txt(const rewind_summary_t *sum) {
	if (!sum || !g_rewind_power_safe || !ensure_dir()) {
		return false;
	}
	char p[256];
	snprintf(p, sizeof(p), "%s/rewind_cycle_%02u_report.txt", REWIND_STATS_DIR, (unsigned)sum->cycle_index);
	FILE *f = fopen(p, "w");
	if (!f) {
		return false;
	}
	fprintf(f, "NETWATCH // 365-DAY TRACE — CYCLE %02u\n", (unsigned)sum->cycle_index);
	fprintf(f, "========================================\n");
	fprintf(f, "Total Time:      %u min (%u h %02u m)\n",
	        (unsigned)(sum->total_sec / 60U),
	        (unsigned)(sum->total_sec / 3600U),
	        (unsigned)((sum->total_sec % 3600U) / 60U));
	fprintf(f, "Completed Plays: %u\n", (unsigned)sum->total_plays);
	fprintf(f, "Skips:           %u\n", (unsigned)sum->total_skips);
	fprintf(f, "Favorite EQ:     %s\n", eq_name(sum->fav_eq));
	if (sum->peak_hour >= 0) {
		fprintf(f, "Peak Hour:       %02d:00\n", sum->peak_hour);
	} else {
		fprintf(f, "Peak Hour:       UNSYNCED\n");
	}
	fprintf(f, "\nTOP 5 AUDIO SHARDS:\n");
	for (int i = 0; i < 5; i++) {
		if (!sum->top_songs[i].hash) continue;
		fprintf(f, "  #%d %s — %s (%u plays, %u min)\n",
		        i + 1, sum->top_songs[i].title, sum->top_songs[i].artist,
		        (unsigned)sum->top_songs[i].plays,
		        (unsigned)(sum->top_songs[i].total_sec / 60U));
	}
	fprintf(f, "\nMOST SYNCED FIXERS:\n");
	for (int i = 0; i < 5; i++) {
		if (!sum->top_artists[i].hash) continue;
		fprintf(f, "  #%d %s (%u min)\n",
		        i + 1, sum->top_artists[i].artist,
		        (unsigned)(sum->top_artists[i].total_sec / 60U));
	}
	fprintf(f, "\nMOST SKIPPED: %s (%u skips)\n",
	        sum->most_skipped.title, (unsigned)sum->most_skipped.skips);
	fflush(f);
	fsync(fileno(f));
	fclose(f);
	return true;
}
