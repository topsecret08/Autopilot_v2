# Мини-readme: `main/ai`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `action_predictor.c`, `action_predictor.h` | Прогнозирование. |
| `anomaly.c`, `anomaly.h` | Исходный код C. |
| `cache_manager.c`, `cache_manager.h` | Исходный код C. |
| `nn_pie.c` | Полносвязный int8-инференс через esp-nn (PIE/SIMD на ESP32-S3), скалярный запасной путь вне ESP-IDF. |
| `page_predictor.c`, `page_predictor.h` | Прогнозирование. |
| `screen_registry.c`, `screen_registry.h` | Исходный код C. |
| `screen_serialize.c` | Сериализация телеметрии экрана и её восстановление из кэша |
| `tinyml_predict.c`, `tinyml_predict.h` | Прогноз остатка времени: онлайн-обучение и int8-инференс через `nn_pie` (esp-nn). |
| `ui_preloader.c`, `ui_preloader.h` | Исходный код C. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
