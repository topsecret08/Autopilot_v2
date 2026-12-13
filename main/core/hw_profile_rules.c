#include "hw_profile_rules.h"
#include "config.h"

#include <stdio.h>

// Роль считается назначенной, если задан индекс в её источнике. Для старых
// карт без temp_src (src == NONE) источник выводится из индексов.
static bool temp_valid(const hw_profile_t *p, hw_temp_role_t role,
                       uint8_t count) {
    uint8_t src = p->temp_src[role];
    if (src == HW_TEMP_SRC_NTC) {
        int idx = p->temp_ntc[role];
        int bidx = p->temp_ntc_backup[role];
        return (idx >= 0 && idx < NTC_CHANNELS) ||
               (bidx >= 0 && bidx < NTC_CHANNELS);
    }
    if (src == HW_TEMP_SRC_ONEWIRE) {
        int idx = p->temp[role];
        int bidx = p->temp_backup[role];
        return (idx >= 0 && idx < (int)count) ||
               (bidx >= 0 && bidx < (int)count);
    }
    // src == NONE: карта без поля источника.
    int idx = p->temp[role];
    int bidx = p->temp_backup[role];
    if ((idx >= 0 && idx < (int)count) || (bidx >= 0 && bidx < (int)count))
        return true;
    int nidx = p->temp_ntc[role];
    int nbidx = p->temp_ntc_backup[role];
    return (nidx >= 0 && nidx < NTC_CHANNELS) ||
           (nbidx >= 0 && nbidx < NTC_CHANNELS);
}

void hw_profile_check(const hw_profile_t *p, uint8_t onewire_count,
                      process_type_t type, hw_mode_status_t *out) {
    if (!out) return;
    out->ready = false;
    out->reason[0] = '\0';
    if (!p) {
        snprintf(out->reason, sizeof(out->reason), "нет карты оборудования");
        return;
    }

    bool cube = temp_valid(p, HW_TEMP_CUBE, onewire_count);
    bool column = temp_valid(p, HW_TEMP_COLUMN, onewire_count);
    bool jacket = temp_valid(p, HW_TEMP_JACKET, onewire_count);
    bool tank = temp_valid(p, HW_TEMP_TANK, onewire_count);

    bool reflux = p->devices & (1u << HW_DEV_REFLUX);
    bool valves = p->devices & (1u << HW_DEV_VALVES);
    bool doser = p->devices & (1u << HW_DEV_DOSER);
    bool vacuum = p->devices & (1u << HW_DEV_VACUUM);
    bool vac_pump = p->devices & (1u << HW_DEV_VACUUM_PUMP);

    const char *reason = NULL;
    switch (type) {
    case PROCESS_RECTIFY:
        // В ректификации главный датчик — колонна. Куб нужен только для
        // расчёта остатка спирта, поэтому он не обязателен.
        if (!column) reason = "нужен датчик колонны";
        else if (!reflux && !valves) reason = "нужен reflux или клапаны";
        break;
    case PROCESS_NBK:
        if (!cube) reason = "нужен датчик куба";
        else if (!column) reason = "нужен датчик колонны";
        else if (!doser) reason = "нужен дозатор/подача";
        break;
    case PROCESS_PVK:
        if (!jacket) reason = "нужен датчик рубашки";
        break;
    case PROCESS_VACUUM:
        if (!cube) reason = "нужен датчик куба";
        else if (!vacuum) reason = "нужен датчик вакуума";
        else if (!vac_pump) reason = "нужен вакуумный насос";
        break;
    case PROCESS_FERMENT:
        if (!cube && !tank) reason = "нужен датчик температуры";
        break;
    case PROCESS_BEER:
        // Пивоварня работает от датчика куба или от датчика бака (ЦКТ):
        // mode_beer.c читает куб, а если его нет — бак.
        if (!cube && !tank) reason = "нужен датчик куба или бака";
        break;
    case PROCESS_DISTILL:
    case PROCESS_DOUBLE:
    case PROCESS_GABRIEL:
        if (!cube) reason = "нужен датчик куба";
        break;
    default:
        if (!cube) reason = "нужен датчик температуры";
        break;
    }

    if (reason) {
        snprintf(out->reason, sizeof(out->reason), "%s", reason);
        return;
    }
    out->ready = true;
}
