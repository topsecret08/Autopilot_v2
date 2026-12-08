#include "db_manager.h"
#include "esp_log.h"

/*
 * Импорт CSV в БД контроллера не поддерживается: SQLite-БД, файлы и история
 * перенесены на HMI TF, локальная SD контроллера отключена (core/storage.c).
 * Раньше функция возвращала true, и вызывающий код считал импорт успешным,
 * хотя ничего не происходило. Возвращаем false, чтобы отказ был виден.
 */
bool db_import_csv(const char *path)
{
    ESP_LOGW("DB_IMPORT", "CSV import unsupported: db migrated to HMI TF (%s)",
             path ? path : "-");
    return false;
}
