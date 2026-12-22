#include "morepage.h"
#include "src/gui/shell/cyberpunk_icons.h"
#include "src/gui/shell/cyberpunk_bgs.h"

#include <stdio.h>
#include <string.h>

#include "lvgl/lvgl.h"

#include "src/gui/audio/dacpage.h"
#include "src/gui/audio/metronomepage.h"
#include "src/gui/ebook/ebookpage.h"
#include "src/gui/flappybird/flappybird.h"
#include "src/gui/library/audiobooks.h"
#include "src/gui/gearboy/gearboypage.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/system/core/config.h"

lv_obj_t *morepage_screen;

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

void morepage_init(gui_config_t *cfg) {
        const grid_entry_t registry[] = {
                {"dac", &cp_icon_dac, &dacpage_screen, NULL},
#if GB_CORE
                {"gearboy", &cp_icon_gearboy, &gearboypage_screen, NULL},
#endif
                {"books", &cp_icon_books, NULL, ebookpage_open},
                {"audiobooks", &cp_icon_audiobooks, &audiobooks_screen, NULL},
                {"flappy_bird", &cp_icon_flappy_bird, NULL, flappybird_open},
                {"metronome", &cp_icon_metronome, &metronomepage_screen, NULL},
        };
        const int reg_count = (int)(sizeof(registry) / sizeof(registry[0]));
        grid_entry_t active[6];
        int count = resolve_tiles(registry, reg_count, "more_order",
                                  "dac,gearboy,books,audiobooks,flappy_bird,metronome", active, reg_count);
        if (count == 0) {
                memcpy(active, registry, sizeof(registry));
                count = reg_count;
        }

        gridpage_build_cyber(morepage_screen, cfg, active, count, 2, 3, true, &background_bg, false);
        settingsrow_title(morepage_screen, cfg, "more");
}
