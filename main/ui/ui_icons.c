// Иконки интерфейса: имя -> глиф. Строки в UTF-8, шрифт Montserrat
// содержит базовые символы LVGL; эмодзи рисует системный шрифт.
#include "lvgl.h"
#include <string.h>

typedef struct {
    const char *name;
    const char *glyph;
} ui_icon_t;

static const ui_icon_t s_icons[] = {
    {"back",     LV_SYMBOL_LEFT},
    {"next",     LV_SYMBOL_RIGHT},
    {"up",       LV_SYMBOL_UP},
    {"down",     LV_SYMBOL_DOWN},
    {"ok",       LV_SYMBOL_OK},
    {"close",    LV_SYMBOL_CLOSE},
    {"home",     LV_SYMBOL_HOME},
    {"settings", LV_SYMBOL_SETTINGS},
    {"save",     LV_SYMBOL_SAVE},
    {"trash",    LV_SYMBOL_TRASH},
    {"edit",     LV_SYMBOL_EDIT},
    {"warning",  LV_SYMBOL_WARNING},
    {"bell",     LV_SYMBOL_BELL},
    {"wifi",     LV_SYMBOL_WIFI},
    {"battery",  LV_SYMBOL_BATTERY_FULL},
    {"play",     LV_SYMBOL_PLAY},
    {"pause",    LV_SYMBOL_PAUSE},
    {"stop",     LV_SYMBOL_STOP},
    {"refresh",  LV_SYMBOL_REFRESH},
    {"list",     LV_SYMBOL_LIST},
    {"chart",    "📈"},
    {"file",     LV_SYMBOL_FILE},
    {"dir",      LV_SYMBOL_DIRECTORY},
    {"image",    LV_SYMBOL_IMAGE},
    {"valve",    "🎚"},
    {"temp",     "🌡"},
    {"drop",     "💧"},
    {"beer",     "🍺"},
    {"heat",     "🔥"},
};

const char* ui_icon_get(const char *name) {
    if (!name) return LV_SYMBOL_DUMMY;
    for (size_t i = 0; i < sizeof(s_icons) / sizeof(s_icons[0]); i++) {
        if (strcmp(name, s_icons[i].name) == 0) return s_icons[i].glyph;
    }
    return LV_SYMBOL_DUMMY;
}
