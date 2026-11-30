#include "ui.h"
#include "ui_builder.h"
#include "ui_theme.h"
#include "ota/fota.h"
#include <stdio.h>

extern lv_obj_t* ui_make_page(const char *title);
extern void ui_toast(const char *msg);

static void cb_fota_url(void*)    { ui_toast("URL через Web"); }
static void cb_fota_qr(void*)     { ui_toast("Сканируйте QR"); }
static void cb_fota_rollback(void*){ fota_rollback(); }

void ui_fota_menu(void) {
    lv_obj_t *c = ui_make_page("Обновление прошивки");

    lv_obj_t *l = lv_label_create(c);
    char buf[256];
    snprintf(buf, sizeof(buf), "Текущая версия: %s\n\n%s\n\n"
             "Каналы: OTA из релиза, USB/веб (файл или HTTPS).",
             fota_running_version(), fota_partition_status());
    lv_label_set_text(l, buf);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 0);

    static ui_button_t btns[] = {
        {"URL", "🌐", 0x34C759, NULL, NULL},
        {"QR",  "📷", 0xAF52DE, NULL, NULL},
        {"Откат","⟲", 0xFF9500, NULL, NULL},
    };
    btns[0].on_click = cb_fota_url;
    btns[1].on_click = cb_fota_qr;
    btns[2].on_click = cb_fota_rollback;
    ui_build_button_bar(c, btns, 3);
}

void ui_fota_progress(void) {
    lv_obj_t *c = ui_make_page("Прошивка...");
    fota_progress_t *p = fota_get_progress();

    lv_obj_t *bar = lv_bar_create(c);
    lv_obj_set_size(bar, 400, 30);
    lv_bar_set_range(bar, 0, 100);
    lv_obj_align(bar, LV_ALIGN_CENTER, 0, 0);

    lv_obj_t *lbl = lv_label_create(c);
    lv_obj_align(lbl, LV_ALIGN_CENTER, 0, 50);
    char buf[64];
    snprintf(buf, sizeof(buf), "%u / %u байт (%u%%)",
             (unsigned)p->written_bytes, (unsigned)p->total_bytes,
             (unsigned)p->percent);
    lv_label_set_text(lbl, buf);
}