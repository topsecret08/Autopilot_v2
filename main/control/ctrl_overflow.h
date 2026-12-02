#pragma once

#include <stdbool.h>
#include "core/state.h"

// Единая реакция на переполнение приёмной ёмкости.
//
// Требование технологии: нагрев НЕ снимается полностью (кроме прямого
// перегона), потому что колонна должна остаться на равновесии. Поэтому:
//   1) закрываются клапаны отбора (жёсткий замок, режим не может их открыть);
//   2) один раз выдаётся предупреждение (событие + Telegram);
//   3) мощность нагрева снижается на 10 % в колонных режимах;
//   4) в режимах прямого перегона нагрев выключается.
//
// Защёлка снимается началом нового процесса или явным сбросом аварии.

void ctrl_overflow_init(void);
void ctrl_overflow_engage(const char *source);
bool ctrl_overflow_active(void);
void ctrl_overflow_clear(void);

// Прямой перегон: дистилляция, двойная перегонка, метод Габриэля.
// Ректификация, НБК и вакуум — колонные режимы (держат равновесие).
static inline bool ctrl_overflow_direct_distill(process_type_t type) {
    switch (type) {
    case PROCESS_DISTILL:
    case PROCESS_DOUBLE:
    case PROCESS_GABRIEL:
        return true;
    default:
        return false;
    }
}
