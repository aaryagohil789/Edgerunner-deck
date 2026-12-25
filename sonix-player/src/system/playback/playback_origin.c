#include "playback_origin.h"

#include <string.h>

/* Total static RAM: 264 + 12 = 276 bytes (< 300 B budget). */
static active_playback_origin_t g_origin;
static ui_return_context_t g_return_ctx;

const active_playback_origin_t *playback_origin_get(void) {
	return &g_origin;
}

void playback_origin_clear(void) {
	memset(&g_origin, 0, sizeof(g_origin));
}

void playback_origin_set_id(playback_origin_type_t type, uint32_t db_id, int32_t track_index) {
	memset(&g_origin, 0, sizeof(g_origin));
	g_origin.origin_type = (uint8_t)type;
	g_origin.track_index = track_index;
	g_origin.ref.db_id = db_id;
}

void playback_origin_set_path(playback_origin_type_t type, const char *path, int32_t track_index) {
	memset(&g_origin, 0, sizeof(g_origin));
	g_origin.origin_type = (uint8_t)type;
	g_origin.track_index = track_index;
	if (path && path[0]) {
		strncpy(g_origin.ref.path, path, sizeof(g_origin.ref.path) - 1);
		g_origin.ref.path[sizeof(g_origin.ref.path) - 1] = '\0';
	}
}

void playback_origin_set_index(int32_t track_index) {
	if (g_origin.origin_type != SRC_NONE) {
		g_origin.track_index = track_index;
	}
}

const ui_return_context_t *ui_return_ctx_get(void) {
	return &g_return_ctx;
}

void ui_return_ctx_set(uint32_t screen_id, uint32_t subview_id, int32_t scroll_y) {
	g_return_ctx.prev_screen_id = screen_id;
	g_return_ctx.prev_subview_id = subview_id;
	g_return_ctx.prev_scroll_y = scroll_y;
}
