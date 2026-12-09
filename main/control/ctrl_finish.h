#pragma once
#include <stdbool.h>
#include <stdint.h>

// Конец работы.
//
// Останавливает процесс и оставляет только охлаждение и насос флегмы
// (по поплавку) на CTRL_FINISH_COOL_S секунд: печь, клапаны, дозатор и
// прочие выходы выключены. Перед выключением сохраняется снимок сессии,
// в журнал пишется итоговая запись.
//
// Процесс завершается сразу: state->is_running = false. Насос флегмы
// продолжает работать по поплавку, пока идёт выдержка охлаждения.

#define CTRL_FINISH_COOL_S 180

void ctrl_finish_init(void);
// Остановить процесс и включить выдержку охлаждения. false = запрещено
// (E-STOP, bench-режим).
bool ctrl_finish_start(void);
// Отменить выдержку (новый запуск процесса). Выходы не трогает.
void ctrl_finish_cancel(void);
void ctrl_finish_poll(void);          // вызывать периодически (safety)

bool ctrl_finish_active(void);
int  ctrl_finish_left_s(void);        // сколько секунд охлаждения осталось

// Результат сохранения журнала при последнем запуске. Каждый запуск
// пишет новый файл /lfs/logs/events_finish_<метка>.csv, старые остаются.
bool        ctrl_finish_log_saved(void);
int         ctrl_finish_log_lines(void);
const char *ctrl_finish_log_path(void);
