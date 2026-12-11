#pragma once
#include <stdbool.h>
void  pt506_poll(void);              /* вызывается expansion-задачей */
float pt506_pressure_bar(void);      /* кэш последнего опроса; NAN при обрыве */
bool  pt506_is_ready(void);
