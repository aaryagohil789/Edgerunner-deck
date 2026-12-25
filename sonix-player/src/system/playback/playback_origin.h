#ifndef PLAYBACK_ORIGIN_H
#define PLAYBACK_ORIGIN_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
	SRC_NONE = 0,
	SRC_ALL_TRACKS,
	SRC_ALBUM,
	SRC_ARTIST,
	SRC_GENRE,
	SRC_PLAYLIST,
	SRC_FOLDER,
} playback_origin_type_t;

typedef struct {
	uint8_t origin_type; /* playback_origin_type_t */
	uint8_t _pad[3];
	int32_t track_index;
	union {
		uint32_t db_id;
		char path[256];
	} ref;
} active_playback_origin_t; /* 264 bytes */

typedef struct {
	uint32_t prev_screen_id;
	uint32_t prev_subview_id;
	int32_t prev_scroll_y;
} ui_return_context_t; /* 12 bytes */

const active_playback_origin_t *playback_origin_get(void);
void playback_origin_clear(void);
void playback_origin_set_id(playback_origin_type_t type, uint32_t db_id, int32_t track_index);
void playback_origin_set_path(playback_origin_type_t type, const char *path, int32_t track_index);
void playback_origin_set_index(int32_t track_index);

const ui_return_context_t *ui_return_ctx_get(void);
void ui_return_ctx_set(uint32_t screen_id, uint32_t subview_id, int32_t scroll_y);

#endif /* PLAYBACK_ORIGIN_H */
