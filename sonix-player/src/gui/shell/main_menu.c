#include "main_menu.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "src/gui/library/audiobooks.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/morepage.h"
#include "src/gui/library/music.h"
#include "src/gui/settings/settings.h"
#include "src/gui/streaming/streaming.h"
#include "src/gui/wireless/wireless.h"
#include "src/gui/shell/switcher.h"
#include "src/system/core/config.h"

#include "lvgl/lvgl.h"

lv_obj_t *main_menu_screen;

static int resolve_tiles(const grid_entry_t *registry, int reg_count, const char *order_key,
                         const char *default_order, grid_entry_t *out, int out_cap) {
        const char *order = config_get("tiles", order_key, default_order);
        if (!order || !*order) order = default_order;

        char buf[256];
        snprintf(buf, sizeof(buf), "%s", order);

        int n = 0;
        char *saveptr = NULL;
        for (char *tok = strtok_r(buf, ",", &saveptr); tok && n < out_cap; tok = strtok_r(NULL, ",", &saveptr)) {
                while (*tok == ' ' || *tok == '\t') tok++;
                size_t len = strlen(tok);
                while (len > 0 && (tok[len - 1] == ' ' || tok[len - 1] == '\t')) tok[--len] = '\0';
                if (len == 0) continue;

                char show_key[64];
                snprintf(show_key, sizeof(show_key), "show_%s", tok);
                if (!config_get_bool("tiles", show_key, true)) continue;

                for (int i = 0; i < reg_count; i++) {
                        if (strcmp(registry[i].label, tok) == 0) {
                                out[n++] = registry[i];
                                break;
                        }
                }
        }
        return n;
}

void main_menu_init(gui_config_t *cfg) {
        const grid_entry_t registry[] = {
                {"music", &icon_menu_music, &music_screen, NULL},
                {"streaming", &icon_menu_streaming, &streaming_screen, NULL},
                {"wireless", &icon_menu_wireless, &wireless_screen, NULL},
                {"audiobooks", &icon_menu_audiobooks, &audiobooks_screen, NULL},
                {"more", &icon_menu_more, &morepage_screen, NULL},
                {"settings", &icon_menu_settings, &settings_screen, NULL},
        };
        const int reg_count = (int)(sizeof(registry) / sizeof(registry[0]));
        grid_entry_t active[6];
        int count = resolve_tiles(registry, reg_count, "main_order",
                                  "music,streaming,wireless,audiobooks,more,settings", active, reg_count);
        if (count == 0) {
                memcpy(active, registry, sizeof(registry));
                count = reg_count;
        }

        gridpage_build(main_menu_screen, cfg, active, count, 2, 3, false);
}
