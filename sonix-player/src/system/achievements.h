#ifndef ACHIEVEMENTS_H
#define ACHIEVEMENTS_H

#include <stdbool.h>
#include <stdint.h>

// Cyberpunk / Edgerunner Achievements & Street Cred system.
//
// Persistence: /mnt/sd_0/stats/profile.bin (atomic write via .tmp + rename).
// All metadata lives in static const tables in flash (.rodata).
// Thread-safe lockless ring buffer delivers unlock/rank-up events to the UI.

typedef enum {
	ACH_CHROME_UPGRADES = 0, // Finish 10 tracks with PEQ or MSEB active
	ACH_RIPPERDOC,           // Tweak and save a custom PEQ preset
	ACH_LOSSLESS_PUREBLOOD,  // 50 consecutive FLAC/WAV/DSD tracks
	ACH_BD_RIG,              // USB DAC or BT Receiver for >= 1 continuous hour
	ACH_HIRES_OVERCLOCK,     // Finish a 24-bit/192 kHz (or DSD) track
	ACH_TINNITUS_WARNING,    // >85% volume for >30 min straight
	ACH_AFTERLIFE_REGULAR,   // Complete 20 tracks between 00:00 and 04:00
	ACH_NO_COINCIDENCES,     // Finish a full album Track 1 -> end without skip
	ACH_SANDEVISTAN,         // Skip 15 tracks within a single 60-second window
	ACH_FIXERS_CONTRACT,     // Play a user-created playlist all the way to the end
	ACH_OFF_THE_GRID,        // 10 hrs local SD playback with Wi-Fi and BT off
	ACH_DATA_COURIER,        // Tracks from >= 10 folders or artists in one day
	ACH_STAY_AT_YOUR_HOUSE,  // Title/album contains cyberpunk/edgerunner/night city/samurai
	ACH_CHIPPIN_IN,          // Same track 5x within a 24-hour period
	ACH_GHOST_IN_THE_SHELL,  // Track with missing/blank ID3 Artist and Title tags
	ACH_COUNT
} ach_id_t;

typedef enum {
	ACH_RANK_GONK = 0,          // 0-5 hrs
	ACH_RANK_ROOKIE_MERC,       // 5-25 hrs
	ACH_RANK_NETRUNNER,         // 25-100 hrs
	ACH_RANK_SOLO,              // 100-250 hrs
	ACH_RANK_FIXER,             // 250-500 hrs
	ACH_RANK_NIGHT_CITY_LEGEND, // 500+ hrs
	ACH_RANK_COUNT
} ach_rank_t;

typedef enum {
	ACH_TOAST_STANDARD = 0,
	ACH_TOAST_WARNING,
	ACH_TOAST_RANK_UP,
} ach_toast_kind_t;

typedef struct {
	uint8_t id;          // ach_id_t
	const char *title;
	const char *desc;
	uint8_t toast_kind;  // ach_toast_kind_t
} ach_meta_t;

typedef struct {
	uint8_t kind;        // ach_toast_kind_t
	uint8_t id;          // ach_id_t or ach_rank_t
} ach_event_t;

// Boot initialization (loads /mnt/sd_0/stats/profile.bin if present).
void achievements_init(void);

// Clean shutdown flush (saves profile.bin if dirty).
void achievements_shutdown(void);

// 1-second tick from GUI thread (playcount.c). Non-blocking; writes only on
// unlock or every 5 minutes of active playback.
void achievements_tick(const char *file, bool playing,
                       const char *artist, const char *title, const char *album,
                       double dt_secs);

// Event hooks (all non-blocking, safe to call from UI/system callbacks).
void achievements_on_track_finished(const char *file);
void achievements_on_skip(void);
void achievements_on_peq_saved(void);

// Lock-free dequeue for ach_toast UI timer. Returns true if an event was popped.
bool achievements_pop_event(ach_event_t *out);

// Read-only metadata & status helpers.
const ach_meta_t *achievements_get_meta(ach_id_t id);
const char *achievements_rank_name(ach_rank_t rank);
bool achievements_is_unlocked(ach_id_t id);
ach_rank_t achievements_get_rank(void);
uint32_t achievements_get_listen_seconds(void);

#endif /* ACHIEVEMENTS_H */
