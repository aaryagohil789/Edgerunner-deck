#ifndef CYBERWARE_H
#define CYBERWARE_H

#include <stdbool.h>
#include <stdint.h>

// Cyberpunk Edgerunner QoL sidecar configuration & Smart Resume (.pos) store.
// Stored separately from profile.bin under <sd_root>/stats/cyberware.cfg and
// <sd_root>/stats/pos/<fnv1a64>.pos. Zero persistent heap allocation.

#define CYBERWARE_POS_MIN_SECS 900.0 /* >15 min tracks */
#define CYBERWARE_POS_EDGE_SECS 10.0

typedef struct {
	int safe_cap_enabled;   /* 1=on, 0=off */
	int safe_cap_vol;       /* default 35 */
	int beeps_enabled;      /* 1=on, 0=off */
	int lock_profile;       /* 0=Off, 1=Stealth, 2=Netrunner */
	int loadout_idx;        /* Cyberware EQ loadout index */
	char panic_folder[256]; /* default /mnt/sd_0/Music/Favorites */
} cyberware_cfg_t;

void cyberware_init(void);
void cyberware_save(void);
cyberware_cfg_t *cyberware_cfg(void);

// Smart Resume (.pos sidecar files for tracks > 15 min)
void cyberware_pos_save(const char *path, double pos_secs, double dur_secs);
double cyberware_pos_load(const char *path, double dur_secs);
void cyberware_pos_clear(const char *path);

/* Fixed-size atomic per-folder / per-album bookmark (.pos sidecar). */
typedef struct {
	uint32_t magic;
	uint32_t track_idx;
	uint32_t pos_secs;
	uint32_t reserved;
} cyberware_ctx_bookmark_t;

void cyberware_ctx_bookmark_save(const char *ctx_key, uint32_t track_idx, uint32_t pos_secs);
bool cyberware_ctx_bookmark_load(const char *ctx_key, uint32_t *track_idx_out, uint32_t *pos_secs_out);
void cyberware_ctx_bookmark_clear(const char *ctx_key);
void cyberware_request_panic_toast(void);
bool cyberware_take_panic_toast(void);

// #3 Cyberware Loadouts (0=FLAT, 1=BASS, 2=AIR, 3=HIGH)
#define CYBERWARE_LOADOUT_COUNT 4

typedef struct {
	const char *short_label; /* e.g. "FLAT" */
	const char *name;        /* e.g. "Kiroshi Flat" */
	int high_gain;           /* 0=Low, 1=High */
	int safe_cap_vol;        /* max vol % */
} cyberware_loadout_t;

const cyberware_loadout_t *cyberware_loadout_info(int idx);
int cyberware_get_loadout_idx(void);
void cyberware_apply_loadout(int idx);

// Config getters/setters (auto-save to cyberware.cfg)
int cyberware_get_lock_profile(void);
void cyberware_set_lock_profile(int profile);
int cyberware_get_beeps_enabled(void);
void cyberware_set_beeps_enabled(int enabled);
int cyberware_get_safe_cap_enabled(void);
void cyberware_set_safe_cap_enabled(int enabled);

#endif /* CYBERWARE_H */
