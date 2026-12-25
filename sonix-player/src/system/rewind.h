#ifndef REWIND_H
#define REWIND_H

#include <stdbool.h>
#include <stdint.h>

#ifndef REWIND_STATS_DIR
#define REWIND_STATS_DIR "/mnt/sd_0/stats"
#endif

#define REWIND_META_MAGIC   0x45444752U /* "EDGR" */
#define REWIND_META_VERSION 2U
#define REWIND_CYCLE_SEC    31536000LL  /* 365 * 86400 */
#define REWIND_VALID_EPOCH  1735689600LL /* 2025-01-01 00:00:00 UTC */

#define REWIND_EVT_PLAY 1U
#define REWIND_EVT_SKIP 2U

#define REWIND_OUT_WIRED  0U
#define REWIND_OUT_BT     1U
#define REWIND_OUT_USBDAC 2U

#define REWIND_EQ_FLAT   0U
#define REWIND_EQ_BASS   1U
#define REWIND_EQ_AIR    2U
#define REWIND_EQ_HIGH   3U
#define REWIND_EQ_CUSTOM 4U

typedef struct __attribute__((packed)) {
	uint32_t magic;                 /* 0x45444752 "EDGR" */
	uint16_t version;               /* 2 */
	uint16_t cycle_index;           /* 1, 2, 3... */
	int64_t  cycle_start_epoch;     /* 0 = pending NTP */
	uint32_t first_seen_uptime_sec; /* offline uptime accumulator */
	uint8_t  popup_shown_flag;      /* 1 = rollover modal already shown */
	uint8_t  reserved[11];
} rewind_meta_t;

typedef struct __attribute__((packed)) {
	uint32_t track_hash;
	uint32_t artist_hash;
	uint32_t listened_sec;
	uint16_t day_offset;  /* 0..364, or 0xFFFF if unsynced */
	uint8_t  hour_of_day; /* 0..23, or 255 if unsynced */
	uint8_t  event_type : 2;  /* REWIND_EVT_PLAY / REWIND_EVT_SKIP */
	uint8_t  output_mode : 2; /* 0=3.5mm, 1=BT, 2=USB_DAC */
	uint8_t  eq_preset : 4;   /* 0=FLAT,1=BASS,2=AIR,3=HIGH,4=CUSTOM */
} rewind_record_t;

typedef struct __attribute__((packed)) {
	uint32_t track_hash;
	uint32_t artist_hash;
	char     title[64];
	char     artist[56];
} rewind_string_entry_t;

_Static_assert(sizeof(rewind_meta_t) == 32, "rewind_meta_t must be 32 bytes");
_Static_assert(sizeof(rewind_record_t) == 16, "rewind_record_t must be 16 bytes");
_Static_assert(sizeof(rewind_string_entry_t) == 128, "rewind_string_entry_t must be 128 bytes");

typedef struct {
	uint32_t hash;
	uint32_t plays;
	uint32_t skips;
	uint32_t total_sec;
	char     title[64];
	char     artist[56];
	char     path[256]; /* populated only for top_songs[0] when available */
} rewind_song_stat_t;

typedef struct {
	uint32_t hash;
	uint32_t plays;
	uint32_t total_sec;
	char     artist[56];
} rewind_artist_stat_t;

typedef struct {
	uint16_t cycle_index;
	uint16_t day_of_cycle;     /* 1..365, or 0 if unsynced */
	bool     cycle_complete;
	uint32_t total_sec;
	uint32_t total_plays;
	uint32_t total_skips;
	uint32_t record_count;
	uint32_t hour_histogram[24];
	int      peak_hour;        /* 0..23, or -1 if unsynced/empty */
	uint32_t output_sec[3];    /* 0=wired, 1=BT, 2=USB_DAC */
	uint32_t eq_sec[5];        /* 0=FLAT,1=BASS,2=AIR,3=HIGH,4=CUSTOM */
	uint8_t  fav_eq;
	rewind_song_stat_t   top_songs[5];
	rewind_artist_stat_t top_artists[5];
	rewind_song_stat_t   most_skipped;
} rewind_summary_t;

void rewind_init(void);
void rewind_shutdown(void);

/* Playback state machine hooks (uses CLOCK_MONOTONIC) */
void rewind_on_track_start(const char *path, const char *title, const char *artist, uint32_t duration_sec);
void rewind_on_pause_resume(bool playing);
void rewind_on_seek(uint32_t old_pos_ms, uint32_t new_pos_ms);
void rewind_on_track_end(bool user_skipped);
void rewind_set_output_mode(uint8_t mode);
void rewind_set_eq_preset(uint8_t eq);

/* Hardware safeguards */
void rewind_on_battery_percent(int pct);
bool rewind_is_power_safe(void);
bool rewind_check_rollover(bool is_idle);
void rewind_mark_rollover_notified(uint16_t completed_cycle);
uint16_t rewind_current_cycle(void);
void rewind_get_meta(rewind_meta_t *out);

/* On-demand aggregation & report export (allocates temp workspace only during call) */
bool rewind_aggregate(uint16_t cycle_index, rewind_summary_t *out);
bool rewind_export_txt(const rewind_summary_t *sum);

#endif /* REWIND_H */
