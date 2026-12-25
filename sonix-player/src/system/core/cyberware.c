#include "cyberware.h"
#include "src/system/audio/alsa-controls.h"
#include "src/system/audio/audio.h"
#include "src/system/audio/eq.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "src/system/device/system.h"
#include "src/system/rewind.h"
#include <unistd.h>

static cyberware_cfg_t g_cfg;
static bool g_loaded;

static void set_defaults(void) {
	memset(&g_cfg, 0, sizeof(g_cfg));
	g_cfg.safe_cap_enabled = 1;
	g_cfg.safe_cap_vol = 35;
	g_cfg.beeps_enabled = 1;
	g_cfg.lock_profile = 0;
	g_cfg.loadout_idx = 0;
	snprintf(g_cfg.panic_folder, sizeof(g_cfg.panic_folder), "/mnt/sd_0/Music/Favorites");
}

static const char *sd_root_safe(void) {
	const char *r = storage_sd_root();
	return (r && r[0]) ? r : "/mnt/sd_0";
}

static bool ensure_stats_dir(const char *root, bool need_pos) {
	struct stat st;
	if (stat(root, &st) != 0 || !S_ISDIR(st.st_mode)) {
		return false; /* fail silently on host if SD root absent */
	}
	char dir[512];
	snprintf(dir, sizeof(dir), "%s/stats", root);
	(void)mkdir(dir, 0775);
	if (need_pos) {
		snprintf(dir, sizeof(dir), "%s/stats/pos", root);
		(void)mkdir(dir, 0775);
	}
	return true;
}

static uint64_t fnv1a64(const char *s) {
	uint64_t h = 14695981039346656037ULL;
	if (!s) {
		return h;
	}
	while (*s) {
		h ^= (uint8_t)*s++;
		h *= 1099511628211ULL;
	}
	return h;
}

static void pos_file_path(const char *track_path, char *out, size_t out_sz) {
	uint64_t h = fnv1a64(track_path);
	snprintf(out, out_sz, "%s/stats/pos/%016llx.pos", sd_root_safe(), (unsigned long long)h);
}

void cyberware_init(void) {
	if (g_loaded) {
		return;
	}
	g_loaded = true;
	set_defaults();

	char path[512];
	snprintf(path, sizeof(path), "%s/stats/cyberware.cfg", sd_root_safe());
	FILE *f = fopen(path, "r");
	if (!f) {
		return;
	}
	char line[320];
	while (fgets(line, sizeof(line), f)) {
		char *eq = strchr(line, '=');
		if (!eq) continue;
		*eq++ = '\0';
		size_t vlen = strlen(eq);
		while (vlen > 0 && (eq[vlen - 1] == '\n' || eq[vlen - 1] == '\r')) {
			eq[--vlen] = '\0';
		}
		if (strcmp(line, "safe_cap_enabled") == 0) g_cfg.safe_cap_enabled = atoi(eq) ? 1 : 0;
		else if (strcmp(line, "safe_cap_vol") == 0) {
			int v = atoi(eq);
			if (v < 1) v = 1;
			if (v > 100) v = 100;
			g_cfg.safe_cap_vol = v;
		} else if (strcmp(line, "beeps_enabled") == 0) g_cfg.beeps_enabled = atoi(eq) ? 1 : 0;
		else if (strcmp(line, "lock_profile") == 0) g_cfg.lock_profile = atoi(eq);
		else if (strcmp(line, "loadout_idx") == 0) g_cfg.loadout_idx = atoi(eq);
		else if (strcmp(line, "panic_folder") == 0 && eq[0]) {
			snprintf(g_cfg.panic_folder, sizeof(g_cfg.panic_folder), "%s", eq);
		}
	}
	fclose(f);
}

cyberware_cfg_t *cyberware_cfg(void) {
	if (!g_loaded) {
		cyberware_init();
	}
	return &g_cfg;
}

void cyberware_save(void) {
	const char *root = sd_root_safe();
	if (!ensure_stats_dir(root, false)) {
		return;
	}
	char path[512], tmp[520];
	snprintf(path, sizeof(path), "%s/stats/cyberware.cfg", root);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	FILE *f = fopen(tmp, "w");
	if (!f) {
		return;
	}
	fprintf(f,
	        "safe_cap_enabled=%d\n"
	        "safe_cap_vol=%d\n"
	        "beeps_enabled=%d\n"
	        "lock_profile=%d\n"
	        "loadout_idx=%d\n"
	        "panic_folder=%s\n",
	        g_cfg.safe_cap_enabled, g_cfg.safe_cap_vol, g_cfg.beeps_enabled,
	        g_cfg.lock_profile, g_cfg.loadout_idx, g_cfg.panic_folder);
	if (fclose(f) == 0) {
		(void)rename(tmp, path);
	} else {
		(void)remove(tmp);
	}
}

void cyberware_pos_save(const char *path, double pos_secs, double dur_secs) {
	if (!path || !path[0] || dur_secs <= CYBERWARE_POS_MIN_SECS) {
		return;
	}
	if (pos_secs <= CYBERWARE_POS_EDGE_SECS || pos_secs >= dur_secs - CYBERWARE_POS_EDGE_SECS) {
		return;
	}
	const char *root = sd_root_safe();
	if (!ensure_stats_dir(root, true)) {
		return;
	}
	char fpath[512];
	pos_file_path(path, fpath, sizeof(fpath));
	FILE *f = fopen(fpath, "w");
	if (!f) {
		return;
	}
	fprintf(f, "%.1f %.1f\n", pos_secs, dur_secs);
	fclose(f);
}

double cyberware_pos_load(const char *path, double dur_secs) {
	if (!path || !path[0]) {
		return 0.0;
	}
	char fpath[512];
	pos_file_path(path, fpath, sizeof(fpath));
	FILE *f = fopen(fpath, "r");
	if (!f) {
		return 0.0;
	}
	double pos = 0.0, saved_dur = 0.0;
	int n = fscanf(f, "%lf %lf", &pos, &saved_dur);
	fclose(f);
	if (n < 1) {
		return 0.0;
	}
	double check_dur = dur_secs > 0.0 ? dur_secs : saved_dur;
	if (check_dur <= CYBERWARE_POS_MIN_SECS) {
		return 0.0;
	}
	if (pos <= CYBERWARE_POS_EDGE_SECS || pos >= check_dur - CYBERWARE_POS_EDGE_SECS) {
		return 0.0;
	}
	return pos;
}

void cyberware_pos_clear(const char *path) {
	if (!path || !path[0]) {
		return;
	}
	char fpath[512];
	pos_file_path(path, fpath, sizeof(fpath));
	(void)remove(fpath);
}

#define CYBERWARE_CTX_MAGIC 0x4357424Bu

static void ctx_bookmark_path(const char *ctx_key, char *out, size_t out_sz) {
	const char *root = sd_root_safe();
	uint64_t h = fnv1a64(ctx_key);
	snprintf(out, out_sz, "%s/stats/pos/ctx_%016llx.pos", root, (unsigned long long)h);
}

void cyberware_ctx_bookmark_save(const char *ctx_key, uint32_t track_idx, uint32_t pos_secs) {
	if (!ctx_key || !ctx_key[0] || !rewind_is_power_safe()) {
		return;
	}
	const char *root = sd_root_safe();
	if (!ensure_stats_dir(root, true)) {
		return;
	}
	char fpath[512];
	char tmp[520];
	ctx_bookmark_path(ctx_key, fpath, sizeof(fpath));
	snprintf(tmp, sizeof(tmp), "%s.tmp", fpath);
	FILE *f = fopen(tmp, "wb");
	if (!f) {
		return;
	}
	cyberware_ctx_bookmark_t bm = {
		.magic = CYBERWARE_CTX_MAGIC,
		.track_idx = track_idx,
		.pos_secs = pos_secs,
		.reserved = 0,
	};
	bool ok = fwrite(&bm, sizeof(bm), 1, f) == 1;
	if (ok && fflush(f) == 0) {
		(void)fsync(fileno(f));
	} else {
		ok = false;
	}
	fclose(f);
	if (ok) {
		(void)rename(tmp, fpath);
	} else {
		(void)remove(tmp);
	}
}

bool cyberware_ctx_bookmark_load(const char *ctx_key, uint32_t *track_idx_out, uint32_t *pos_secs_out) {
	if (track_idx_out) *track_idx_out = 0;
	if (pos_secs_out) *pos_secs_out = 0;
	if (!ctx_key || !ctx_key[0]) {
		return false;
	}
	char fpath[512];
	ctx_bookmark_path(ctx_key, fpath, sizeof(fpath));
	FILE *f = fopen(fpath, "rb");
	if (!f) {
		return false;
	}
	cyberware_ctx_bookmark_t bm;
	size_t n = fread(&bm, sizeof(bm), 1, f);
	fclose(f);
	if (n != 1 || bm.magic != CYBERWARE_CTX_MAGIC) {
		return false;
	}
	if (track_idx_out) *track_idx_out = bm.track_idx;
	if (pos_secs_out) *pos_secs_out = bm.pos_secs;
	return true;
}

static volatile int g_panic_toast_pending = 0;

void cyberware_request_panic_toast(void) {
	g_panic_toast_pending = 1;
}

bool cyberware_take_panic_toast(void) {
	if (!g_panic_toast_pending) {
		return false;
	}
	g_panic_toast_pending = 0;
	return true;
}

static const cyberware_loadout_t k_loadouts[CYBERWARE_LOADOUT_COUNT] = {
	{ "FLAT", "Kiroshi Flat",    0, 85 },
	{ "BASS", "Militech Heavy",  0, 70 },
	{ "AIR",  "Sandevistan Air", 0, 65 },
	{ "HIGH", "Arasaka Drive",   1, 80 },
};

const cyberware_loadout_t *cyberware_loadout_info(int idx) {
	if (idx < 0 || idx >= CYBERWARE_LOADOUT_COUNT) {
		idx = 0;
	}
	return &k_loadouts[idx];
}

int cyberware_get_loadout_idx(void) {
	int idx = g_cfg.loadout_idx;
	if (idx < 0 || idx >= CYBERWARE_LOADOUT_COUNT) {
		idx = 0;
	}
	return idx;
}

void cyberware_apply_loadout(int idx) {
	if (audio_get_bit_perfect()) {
		return;
	}
	if (idx < 0 || idx >= CYBERWARE_LOADOUT_COUNT) {
		idx = 0;
	}
	const cyberware_loadout_t *lo = &k_loadouts[idx];
	peq_reset();
	if (idx == 0 || idx == 3) {
		peq_set_enabled(false);
	} else if (idx == 1) {
		/* Militech Heavy: +4.0 dB @ 60 Hz, +2.5 dB @ 120 Hz */
		peq_band_t b0 = { .on = true, .type = PEQ_TYPE_LOWSHELF, .freq = 60,  .gain_tenths = 40, .q_cent = 71 };
		peq_band_t b1 = { .on = true, .type = PEQ_TYPE_PEAK,     .freq = 120, .gain_tenths = 25, .q_cent = 100 };
		peq_set_band(0, &b0);
		peq_set_band(1, &b1);
		peq_set_preamp(-20);
		peq_set_enabled(true);
	} else if (idx == 2) {
		/* Sandevistan Air: +2.0 dB @ 4 kHz, +3.0 dB @ 10 kHz */
		peq_band_t b0 = { .on = true, .type = PEQ_TYPE_PEAK,      .freq = 4000,  .gain_tenths = 20, .q_cent = 100 };
		peq_band_t b1 = { .on = true, .type = PEQ_TYPE_HIGHSHELF, .freq = 10000, .gain_tenths = 30, .q_cent = 71 };
		peq_set_band(0, &b0);
		peq_set_band(1, &b1);
		peq_set_preamp(-15);
		peq_set_enabled(true);
	}
	set_high_gain(lo->high_gain);
	if (get_volume_percent() > lo->safe_cap_vol) {
		set_volume_percent(lo->safe_cap_vol);
	}
	g_cfg.loadout_idx = idx;
	cyberware_save();
}

int cyberware_get_lock_profile(void) { return cyberware_cfg()->lock_profile; }

void cyberware_set_lock_profile(int profile) {
	if (profile < 0 || profile > 2) {
		profile = 0;
	}
	g_cfg.lock_profile = profile;
	cyberware_save();
}

int cyberware_get_beeps_enabled(void) { return cyberware_cfg()->beeps_enabled; }

void cyberware_set_beeps_enabled(int enabled) {
	g_cfg.beeps_enabled = enabled ? 1 : 0;
	cyberware_save();
}

int cyberware_get_safe_cap_enabled(void) { return cyberware_cfg()->safe_cap_enabled; }

void cyberware_set_safe_cap_enabled(int enabled) {
	g_cfg.safe_cap_enabled = enabled ? 1 : 0;
	cyberware_save();
}

void cyberware_ctx_bookmark_clear(const char *ctx_key) {
	if (!ctx_key || !ctx_key[0] || !rewind_is_power_safe()) {
		return;
	}
	char fpath[512];
	ctx_bookmark_path(ctx_key, fpath, sizeof(fpath));
	(void)remove(fpath);
}
