#include "achievements.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "src/system/audio/alsa-controls.h"
#include "src/system/audio/audio.h"
#include "src/system/audio/eq.h"
#include "src/system/audio/usbdac.h"
#include "src/system/bluetooth/bluetooth.h"
#include "src/system/bluetooth/btreceiver.h"
#include "src/system/net/wifi.h"
#include "src/system/playback/playlist.h"

#ifndef ACH_SD_ROOT
#define ACH_SD_ROOT "/mnt/sd_0"
#endif
#ifndef ACH_DIR
#define ACH_DIR ACH_SD_ROOT "/stats"
#endif
#ifndef ACH_FILE
#define ACH_FILE ACH_DIR "/profile.bin"
#endif
#ifndef ACH_FILE_TMP
#define ACH_FILE_TMP ACH_DIR "/profile.bin.tmp"
#endif

#define ACH_MAGIC 0x534E5841U /* "SNXA" */
#define ACH_VERSION 1U

#define ACH_SAVE_INTERVAL_SECS 300.0
#define ACH_HIGH_VOL_THRESHOLD 85
#define ACH_HIGH_VOL_SECS 1800.0
#define ACH_DAC_SECS 3600.0
#define ACH_SKIP_COUNT 15
#define ACH_SKIP_WINDOW_SECS 60
#define ACH_OFF_GRID_SECS (10U * 3600U)
#define ACH_DATA_COURIER_COUNT 10
#define ACH_CHIPPIN_IN_COUNT 5
#define ACH_CHIPPIN_IN_WINDOW 86400LL

#define ACH_EVENT_QUEUE_SIZE 8
#define ACH_RECENT_HASH_SLOTS 32
#define ACH_DAY_HASH_SLOTS 16

typedef struct __attribute__((packed)) {
	uint32_t magic;
	uint16_t version;
	uint16_t reserved;
	uint32_t unlocked_mask;
	uint32_t listen_seconds;
	uint32_t dsp_tracks;
	uint32_t lossless_streak;
	uint32_t after_hours_tracks;
	uint32_t off_grid_seconds;
	uint8_t highest_rank;
	uint8_t pad[3];
} ach_profile_t;

typedef struct {
	uint32_t hash;
	int64_t ts;
} ach_track_play_t;

/* All badge metadata lives in flash (.rodata), zero heap RAM. */
static const ach_meta_t ACH_META[ACH_COUNT] = {
	{ ACH_CHROME_UPGRADES,    "Chrome Upgrades",         "10 tracks with PEQ/MSEB active",        ACH_TOAST_STANDARD },
	{ ACH_RIPPERDOC,          "Ripperdoc",               "Save a custom PEQ preset",              ACH_TOAST_STANDARD },
	{ ACH_LOSSLESS_PUREBLOOD, "Lossless Pureblood",      "50 consecutive FLAC/WAV/DSD tracks",    ACH_TOAST_STANDARD },
	{ ACH_BD_RIG,             "Braindance Rig",          "1 hr USB DAC or BT Receiver",           ACH_TOAST_STANDARD },
	{ ACH_HIRES_OVERCLOCK,    "High-Res Overclock",      "Finish 24-bit/192kHz or DSD track",     ACH_TOAST_STANDARD },
	{ ACH_TINNITUS_WARNING,   "Tinnitus Warning",        ">85% vol for >30 min straight",         ACH_TOAST_WARNING  },
	{ ACH_AFTERLIFE_REGULAR,  "Afterlife Regular",       "20 tracks between 00:00 and 04:00",     ACH_TOAST_STANDARD },
	{ ACH_NO_COINCIDENCES,    "No Coincidences",         "Full album without skipping",           ACH_TOAST_STANDARD },
	{ ACH_SANDEVISTAN,        "Sandevistan",             "15 skips within 60 seconds",            ACH_TOAST_STANDARD },
	{ ACH_FIXERS_CONTRACT,    "Fixer's Contract",        "Finish a user playlist end-to-end",     ACH_TOAST_STANDARD },
	{ ACH_OFF_THE_GRID,       "Off the Grid",            "10 hrs SD play, Wi-Fi & BT off",        ACH_TOAST_STANDARD },
	{ ACH_DATA_COURIER,       "Data Courier",            "10+ folders/artists in one day",        ACH_TOAST_STANDARD },
	{ ACH_STAY_AT_YOUR_HOUSE, "Stay at Your House",      "Night City easter egg track",           ACH_TOAST_STANDARD },
	{ ACH_CHIPPIN_IN,         "Chippin' In",             "Same track 5x in 24 hours",             ACH_TOAST_STANDARD },
	{ ACH_GHOST_IN_THE_SHELL, "Ghost in the Shell",      "Track with blank Artist & Title tags",  ACH_TOAST_STANDARD },
};

static const char *const ACH_RANK_NAMES[ACH_RANK_COUNT] = {
	"Gonk",
	"Rookie Merc",
	"Netrunner",
	"Solo",
	"Fixer",
	"Night City Legend",
};

/* Persistent profile state (saved only on unlock, track end, 5 min, shutdown). */
static ach_profile_t g_profile;
static bool g_dirty;
static bool g_initialized;

/* Fractional second accumulators (in static RAM). */
static double g_listen_frac;
static double g_off_grid_frac;
static double g_save_accum;

/* Rolling / session-only trackers (NOT written to profile.bin). */
static int64_t g_skip_timestamps[ACH_SKIP_COUNT];
static uint8_t g_skip_head;
static uint8_t g_skip_count;

static double g_high_vol_sec;
static double g_dac_sec;

static ach_track_play_t g_recent_tracks[ACH_RECENT_HASH_SLOTS];
static uint8_t g_recent_head;

static int32_t g_day_key;
static uint32_t g_day_hashes[ACH_DAY_HASH_SLOTS];
static uint8_t g_day_hash_count;

static char g_last_track[512];
static bool g_ghost_checked_for_track;
static double g_track_elapsed;

static bool g_album_run_active;
static bool g_album_run_skipped;
static char g_album_run_name[128];

static bool g_custom_run_active;
static bool g_custom_run_skipped;

/* Lock-free 8-slot ring buffer for UI toast events. */
static ach_event_t g_event_q[ACH_EVENT_QUEUE_SIZE];
static uint32_t g_q_head;
static uint32_t g_q_tail;

static uint32_t hash_str(const char *s) {
	uint32_t h = 2166136261U;
	if (!s) {
		return h;
	}
	while (*s) {
		h ^= (uint8_t)tolower((unsigned char)*s++);
		h *= 16777619U;
	}
	return h;
}

static bool contains_ci(const char *haystack, const char *needle) {
	if (!haystack || !needle || !needle[0]) {
		return false;
	}
	size_t nlen = strlen(needle);
	for (const char *p = haystack; *p; p++) {
		if (strncasecmp(p, needle, nlen) == 0) {
			return true;
		}
	}
	return false;
}

static int64_t monotonic_secs(void) {
	struct timespec ts;
	if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
		return (int64_t)ts.tv_sec;
	}
	return (int64_t)time(NULL);
}

static ach_rank_t rank_for_seconds(uint32_t sec) {
	uint32_t hrs = sec / 3600U;
	if (hrs >= 500U) return ACH_RANK_NIGHT_CITY_LEGEND;
	if (hrs >= 250U) return ACH_RANK_FIXER;
	if (hrs >= 100U) return ACH_RANK_SOLO;
	if (hrs >= 25U)  return ACH_RANK_NETRUNNER;
	if (hrs >= 5U)   return ACH_RANK_ROOKIE_MERC;
	return ACH_RANK_GONK;
}

static void push_event(uint8_t kind, uint8_t id) {
	uint32_t head = __atomic_load_n(&g_q_head, __ATOMIC_RELAXED);
	uint32_t tail = __atomic_load_n(&g_q_tail, __ATOMIC_ACQUIRE);
	if (head - tail >= ACH_EVENT_QUEUE_SIZE) {
		return; /* drop silently if queue is full */
	}
	g_event_q[head & (ACH_EVENT_QUEUE_SIZE - 1)].kind = kind;
	g_event_q[head & (ACH_EVENT_QUEUE_SIZE - 1)].id = id;
	__atomic_store_n(&g_q_head, head + 1, __ATOMIC_RELEASE);
}

bool achievements_pop_event(ach_event_t *out) {
	if (!out) {
		return false;
	}
	uint32_t tail = __atomic_load_n(&g_q_tail, __ATOMIC_RELAXED);
	uint32_t head = __atomic_load_n(&g_q_head, __ATOMIC_ACQUIRE);
	if (tail == head) {
		return false;
	}
	*out = g_event_q[tail & (ACH_EVENT_QUEUE_SIZE - 1)];
	__atomic_store_n(&g_q_tail, tail + 1, __ATOMIC_RELEASE);
	return true;
}

static void save_profile(void) {
	if (!g_dirty) {
		return;
	}
	/* Fail silently if SD root does not exist (e.g., host simulator). */
	struct stat st;
	if (stat(ACH_SD_ROOT, &st) != 0 || !S_ISDIR(st.st_mode)) {
		return;
	}
	(void)mkdir(ACH_DIR, 0775);

	FILE *f = fopen(ACH_FILE_TMP, "wb");
	if (!f) {
		return;
	}
	g_profile.magic = ACH_MAGIC;
	g_profile.version = ACH_VERSION;
	size_t written = fwrite(&g_profile, 1, sizeof(g_profile), f);
	int close_rc = fclose(f);
	if (written != sizeof(g_profile) || close_rc != 0) {
		(void)remove(ACH_FILE_TMP);
		return;
	}
	if (rename(ACH_FILE_TMP, ACH_FILE) == 0) {
		g_dirty = false;
	} else {
		(void)remove(ACH_FILE_TMP);
	}
}

static void unlock(ach_id_t id) {
	if ((unsigned)id >= ACH_COUNT) {
		return;
	}
	uint32_t bit = 1U << (uint32_t)id;
	if (g_profile.unlocked_mask & bit) {
		return;
	}
	g_profile.unlocked_mask |= bit;
	g_dirty = true;
	push_event(ACH_META[id].toast_kind, (uint8_t)id);
	save_profile();
}

static bool has_ext_ci(const char *path, const char *ext) {
	if (!path || !ext) {
		return false;
	}
	size_t plen = strlen(path);
	size_t elen = strlen(ext);
	if (plen < elen) {
		return false;
	}
	return strcasecmp(path + plen - elen, ext) == 0;
}

static bool is_lossless_ext(const char *path) {
	return has_ext_ci(path, ".flac") || has_ext_ci(path, ".wav") ||
	       has_ext_ci(path, ".dsf") || has_ext_ci(path, ".dff");
}

static bool is_lossy_ext(const char *path) {
	return has_ext_ci(path, ".mp3") || has_ext_ci(path, ".aac") ||
	       has_ext_ci(path, ".m4a") || has_ext_ci(path, ".ogg") ||
	       has_ext_ci(path, ".opus");
}

static bool is_local_sd_path(const char *path) {
	return path && strncmp(path, "/mnt/sd_0/", 10) == 0;
}

static void note_data_courier(const char *file, const char *artist) {
	time_t now = time(NULL);
	struct tm tmv;
	if (!localtime_r(&now, &tmv)) {
		return;
	}
	int32_t day_key = (tmv.tm_year + 1900) * 1000 + tmv.tm_yday;
	if (day_key != g_day_key) {
		g_day_key = day_key;
		g_day_hash_count = 0;
	}
	char key_buf[256];
	if (artist && artist[0]) {
		snprintf(key_buf, sizeof(key_buf), "a:%s", artist);
	} else if (file && file[0]) {
		const char *slash = strrchr(file, '/');
		size_t dir_len = slash ? (size_t)(slash - file) : strlen(file);
		if (dir_len > sizeof(key_buf) - 3) {
			dir_len = sizeof(key_buf) - 3;
		}
		key_buf[0] = 'd';
		key_buf[1] = ':';
		memcpy(key_buf + 2, file, dir_len);
		key_buf[2 + dir_len] = '\0';
	} else {
		return;
	}
	uint32_t h = hash_str(key_buf);
	for (uint8_t i = 0; i < g_day_hash_count; i++) {
		if (g_day_hashes[i] == h) {
			return;
		}
	}
	if (g_day_hash_count < ACH_DAY_HASH_SLOTS) {
		g_day_hashes[g_day_hash_count++] = h;
	}
	if (g_day_hash_count >= ACH_DATA_COURIER_COUNT) {
		unlock(ACH_DATA_COURIER);
	}
}

static void note_chippin_in(const char *file) {
	if (!file || !file[0]) {
		return;
	}
	int64_t now = (int64_t)time(NULL);
	uint32_t h = hash_str(file);
	g_recent_tracks[g_recent_head].hash = h;
	g_recent_tracks[g_recent_head].ts = now;
	g_recent_head = (uint8_t)((g_recent_head + 1) % ACH_RECENT_HASH_SLOTS);

	int count = 0;
	for (int i = 0; i < ACH_RECENT_HASH_SLOTS; i++) {
		if (g_recent_tracks[i].hash == h && g_recent_tracks[i].ts > 0 &&
		    (now - g_recent_tracks[i].ts) <= ACH_CHIPPIN_IN_WINDOW) {
			count++;
		}
	}
	if (count >= ACH_CHIPPIN_IN_COUNT) {
		unlock(ACH_CHIPPIN_IN);
	}
}

static void check_track_start(const char *file, const char *artist, const char *title, const char *album) {
	g_ghost_checked_for_track = false;
	g_track_elapsed = 0.0;

	/* Easter egg: I Really Want to Stay at Your House */
	if (contains_ci(title, "cyberpunk") || contains_ci(title, "edgerunner") ||
	    contains_ci(title, "night city") || contains_ci(title, "samurai") ||
	    contains_ci(album, "cyberpunk") || contains_ci(album, "edgerunner") ||
	    contains_ci(album, "night city") || contains_ci(album, "samurai")) {
		unlock(ACH_STAY_AT_YOUR_HOUSE);
	}

	note_data_courier(file, artist);
	note_chippin_in(file);

	/* Track album run (No Coincidences) */
	if (album && album[0] && playlist_current_index() == 0 && !playlist_is_custom()) {
		if (!g_album_run_active || strcmp(g_album_run_name, album) != 0) {
			g_album_run_active = true;
			g_album_run_skipped = false;
			snprintf(g_album_run_name, sizeof(g_album_run_name), "%s", album);
		}
	} else if (album && album[0] && g_album_run_active && strcmp(g_album_run_name, album) != 0) {
		g_album_run_active = false;
	}

	/* Track user-created playlist run (Fixer's Contract) */
	if (playlist_is_custom() && playlist_current_index() == 0) {
		g_custom_run_active = true;
		g_custom_run_skipped = false;
	} else if (!playlist_is_custom()) {
		g_custom_run_active = false;
	}
}

void achievements_init(void) {
	memset(&g_profile, 0, sizeof(g_profile));
	g_profile.magic = ACH_MAGIC;
	g_profile.version = ACH_VERSION;
	g_dirty = false;
	g_listen_frac = 0.0;
	g_off_grid_frac = 0.0;
	g_save_accum = 0.0;
	memset(g_skip_timestamps, 0, sizeof(g_skip_timestamps));
	g_skip_head = 0;
	g_skip_count = 0;
	g_high_vol_sec = 0.0;
	g_dac_sec = 0.0;
	memset(g_recent_tracks, 0, sizeof(g_recent_tracks));
	g_recent_head = 0;
	g_day_key = 0;
	memset(g_day_hashes, 0, sizeof(g_day_hashes));
	g_day_hash_count = 0;
	g_last_track[0] = '\0';
	g_ghost_checked_for_track = false;
	g_track_elapsed = 0.0;
	g_album_run_active = false;
	g_album_run_skipped = false;
	g_album_run_name[0] = '\0';
	g_custom_run_active = false;
	g_custom_run_skipped = false;
	__atomic_store_n(&g_q_head, 0, __ATOMIC_RELEASE);
	__atomic_store_n(&g_q_tail, 0, __ATOMIC_RELEASE);
	g_initialized = true;

	FILE *f = fopen(ACH_FILE, "rb");
	if (!f) {
		return;
	}
	ach_profile_t loaded;
	size_t n = fread(&loaded, 1, sizeof(loaded), f);
	fclose(f);
	if (n == sizeof(loaded) && loaded.magic == ACH_MAGIC && loaded.version == ACH_VERSION) {
		g_profile = loaded;
		if (g_profile.highest_rank >= ACH_RANK_COUNT) {
			g_profile.highest_rank = (uint8_t)rank_for_seconds(g_profile.listen_seconds);
		}
	}
}

void achievements_shutdown(void) {
	if (!g_initialized) {
		return;
	}
	save_profile();
}

void achievements_tick(const char *file, bool playing,
                       const char *artist, const char *title, const char *album,
                       double dt_secs) {
	if (!g_initialized) {
		return;
	}
	if (dt_secs < 0.0 || dt_secs > 5.0) {
		dt_secs = 0.0;
	}

	/* Braindance Rig: USB DAC or BT Receiver active for >= 1 continuous hour */
	if (usbdac_is_active() || btreceiver_is_active()) {
		g_dac_sec += dt_secs;
		if (g_dac_sec >= ACH_DAC_SECS) {
			unlock(ACH_BD_RIG);
		}
	} else {
		g_dac_sec = 0.0;
	}

	if (!playing || !file || !file[0]) {
		g_high_vol_sec = 0.0;
		return;
	}

	/* Detect new track start */
	if (strcmp(g_last_track, file) != 0) {
		snprintf(g_last_track, sizeof(g_last_track), "%s", file);
		check_track_start(file, artist, title, album);
	} else {
		g_track_elapsed += dt_secs;
		/* Also check Night City easter egg once tags finish loading */
		if ((title && title[0]) || (album && album[0])) {
			if (contains_ci(title, "cyberpunk") || contains_ci(title, "edgerunner") ||
			    contains_ci(title, "night city") || contains_ci(title, "samurai") ||
			    contains_ci(album, "cyberpunk") || contains_ci(album, "edgerunner") ||
			    contains_ci(album, "night city") || contains_ci(album, "samurai")) {
				unlock(ACH_STAY_AT_YOUR_HOUSE);
			}
		}
		/* Ghost in the Shell: after 5s, if both Artist and Title remain blank */
		if (!g_ghost_checked_for_track && g_track_elapsed >= 5.0) {
			g_ghost_checked_for_track = true;
			if ((!artist || !artist[0]) && (!title || !title[0])) {
				unlock(ACH_GHOST_IN_THE_SHELL);
			}
		}
	}

	/* Cumulative listening time & Street Cred rank-up */
	g_listen_frac += dt_secs;
	if (g_listen_frac >= 1.0) {
		uint32_t whole = (uint32_t)g_listen_frac;
		g_listen_frac -= (double)whole;
		g_profile.listen_seconds += whole;
		g_dirty = true;

		ach_rank_t r = rank_for_seconds(g_profile.listen_seconds);
		if ((uint8_t)r > g_profile.highest_rank) {
			g_profile.highest_rank = (uint8_t)r;
			push_event(ACH_TOAST_RANK_UP, (uint8_t)r);
			save_profile();
		}
	}

	/* Tinnitus Warning: >85% volume for >30 min straight */
	if (get_volume_percent() > ACH_HIGH_VOL_THRESHOLD) {
		g_high_vol_sec += dt_secs;
		if (g_high_vol_sec > ACH_HIGH_VOL_SECS) {
			unlock(ACH_TINNITUS_WARNING);
		}
	} else {
		g_high_vol_sec = 0.0;
	}

	/* Off the Grid: 10 hrs local SD playback with Wi-Fi and BT completely off */
	if (is_local_sd_path(file) && !wifi_get_enabled() && !bluetooth_get_enabled()) {
		g_off_grid_frac += dt_secs;
		if (g_off_grid_frac >= 1.0) {
			uint32_t whole = (uint32_t)g_off_grid_frac;
			g_off_grid_frac -= (double)whole;
			g_profile.off_grid_seconds += whole;
			g_dirty = true;
			if (g_profile.off_grid_seconds >= ACH_OFF_GRID_SECS) {
				unlock(ACH_OFF_THE_GRID);
			}
		}
	}

	/* Periodic save every 5 minutes of active playback */
	g_save_accum += dt_secs;
	if (g_save_accum >= ACH_SAVE_INTERVAL_SECS) {
		g_save_accum = 0.0;
		save_profile();
	}
}

void achievements_on_track_finished(const char *file) {
	if (!g_initialized) {
		return;
	}
	g_dirty = true;

	/* Chrome Upgrades: 10 tracks finished with PEQ or MSEB active */
	if (peq_get_enabled() || mseb_get_enabled()) {
		g_profile.dsp_tracks++;
		if (g_profile.dsp_tracks >= 10U) {
			unlock(ACH_CHROME_UPGRADES);
		}
	}

	/* Lossless Pureblood: 50 consecutive FLAC/WAV/DSD tracks */
	if (file && file[0]) {
		int dsd = audio_get_dsd_multiple();
		if (dsd > 0 || is_lossless_ext(file)) {
			g_profile.lossless_streak++;
			if (g_profile.lossless_streak >= 50U) {
				unlock(ACH_LOSSLESS_PUREBLOOD);
			}
		} else if (is_lossy_ext(file) || audio_stream_is_lossy()) {
			g_profile.lossless_streak = 0;
		}

		/* High-Res Overclock: 24-bit/192 kHz or DSD finished */
		int sr = 0, ch = 0;
		audio_get_stream_info(&sr, &ch);
		int bits = audio_get_stream_bits();
		if (dsd > 0 || (bits >= 24 && sr >= 192000)) {
			unlock(ACH_HIRES_OVERCLOCK);
		}
	}

	/* Afterlife Regular: 20 tracks completed between 00:00 and 04:00 local time */
	time_t now = time(NULL);
	struct tm tmv;
	if (localtime_r(&now, &tmv) && tmv.tm_hour >= 0 && tmv.tm_hour < 4) {
		g_profile.after_hours_tracks++;
		if (g_profile.after_hours_tracks >= 20U) {
			unlock(ACH_AFTERLIFE_REGULAR);
		}
	}

	/* End of queue checks */
	if (playlist_at_end()) {
		if (g_album_run_active && !g_album_run_skipped && playlist_count() > 1) {
			unlock(ACH_NO_COINCIDENCES);
		}
		g_album_run_active = false;

		if (g_custom_run_active && !g_custom_run_skipped && playlist_count() > 0) {
			unlock(ACH_FIXERS_CONTRACT);
		}
		g_custom_run_active = false;
	}

	save_profile();
}

void achievements_on_skip(void) {
	if (!g_initialized) {
		return;
	}
	g_album_run_skipped = true;
	g_custom_run_skipped = true;

	int64_t now = monotonic_secs();
	g_skip_timestamps[g_skip_head] = now;
	g_skip_head = (uint8_t)((g_skip_head + 1) % ACH_SKIP_COUNT);
	if (g_skip_count < ACH_SKIP_COUNT) {
		g_skip_count++;
	}
	if (g_skip_count == ACH_SKIP_COUNT) {
		int64_t oldest = g_skip_timestamps[g_skip_head];
		if ((now - oldest) <= ACH_SKIP_WINDOW_SECS) {
			unlock(ACH_SANDEVISTAN);
		}
	}
}

void achievements_on_peq_saved(void) {
	if (!g_initialized) {
		return;
	}
	unlock(ACH_RIPPERDOC);
}

const ach_meta_t *achievements_get_meta(ach_id_t id) {
	if ((unsigned)id >= ACH_COUNT) {
		return NULL;
	}
	return &ACH_META[id];
}

const char *achievements_rank_name(ach_rank_t rank) {
	if ((unsigned)rank >= ACH_RANK_COUNT) {
		return ACH_RANK_NAMES[0];
	}
	return ACH_RANK_NAMES[rank];
}

bool achievements_is_unlocked(ach_id_t id) {
	if ((unsigned)id >= ACH_COUNT) {
		return false;
	}
	return (g_profile.unlocked_mask & (1U << (uint32_t)id)) != 0;
}

ach_rank_t achievements_get_rank(void) {
	return rank_for_seconds(g_profile.listen_seconds);
}

uint32_t achievements_get_listen_seconds(void) {
	return g_profile.listen_seconds;
}
