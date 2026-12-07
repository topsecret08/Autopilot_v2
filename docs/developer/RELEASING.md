# Релиз двух прошивок

Версии задаются в [`VERSION.json`](../../VERSION.json). Теги создаются только
после зелёного CI и успешного первого запуска.

## Порядок

1. Обновить `VERSION.json` (`controller.version`, `hmi.version`, `protocol.version`).
2. `python3 protocol/tools/gen_protocol_version.py` — обновить заголовок.
3. `python3 firmware_hmi/tools/gen_ui.py` — перегенерировать экраны из
   `firmware_hmi/ui_tree/menu_tree.json`.
4. Проверить рендер 10 превью и закоммитить изменения.
5. Создать два тега:

```bash
git tag -a v2.2.0-ctrl1 -m "Controller: CAN HMI slave"
git tag -a v2.2.0-hmi7  -m "HMI panel: first 800x480 build"
git push origin v2.2.0-ctrl1 v2.2.0-hmi7
```

## Артефакты

- Контроллер: `automatika-v2.2.0-ctrl1.zip` (существующий workflow `release.yml`).
- HMI: `hmi_2.2.0-hmi7.zip` — добавляется отдельным job в `release.yml`
  на следующем этапе; пока архив собирается вручную из
  `firmware_hmi_project/build/` + `firmware_hmi/preview/ten/`.

## Правило

Не выпускать HMI-тег без контроллерного тега с поддержкой `POLL 200 мс` (`HMI_POLL_MS=200`).
Несовместимость версий протокола означает «НЕТ СВЯЗИ» на панели.
