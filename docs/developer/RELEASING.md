# Релиз двух прошивок

Версии задаются в [`VERSION.json`](../../VERSION.json). Теги создаются только
после зелёного CI и успешного первого запуска.

## Порядок

1. Обновить `VERSION.json` (`controller.version`, `hmi.version`, `protocol.version`).
2. `python3 tools/gen_version_header.py --write` — обновить `main/version.h`.
3. `python3 protocol/tools/gen_protocol_version.py` — обновить заголовок.
4. Поднять версию Android: `versionCode` +1 и `versionName` в
   `android/app/build.gradle` (сейчас 15 / 2.3.0).
5. `python3 tools/gen_android_menu.py` — если менялось дерево меню.
6. `python3 firmware_hmi/tools/gen_ui.py` — перегенерировать экраны из
   `firmware_hmi/ui_tree/menu_tree.json`.
7. Проверить рендер 10 превью и закоммитить изменения.
8. Обновить заметки: `CHANGELOG.md`, `CHANGES.md`, `docs/RELEASES.md`,
   `sdcard_src/help/90_whatsnew.md` (+ `python3 tools/gen_android_assets.py`),
   затем `python3 tools/check_versions.py --check`.
9. Создать один тег — контроллер и HMI выходят вместе, одной версией:

```bash
git tag -a v2.3.0 -m "Controller + HMI: CAN HMI, единая версия"
git push origin v2.3.0
```

## Артефакты

- Контроллер: `automatika-v2.3.0.zip` (workflow `release.yml`), внутри
  `automatika_v2.bin`, bootloader, таблица разделов, `assets.bin`,
  `build-info.json`, `sbom.spdx.json`, `SHA256SUMS.txt`.
- Windows-конфигуратор: `Automatika-v2.3.0.exe` + `SHA256SUMS-app.txt` +
  `licenses-app.zip` (workflow `app.yml`).
- Android: `Automatika-v2.3.0.apk` + `SHA256SUMS-apk.txt`
  (workflow `android.yml`).
- HMI: `hmi_panel.bin` — `release.yml` собирает `firmware_hmi_project`,
  кладёт в `automatika-<тег>.zip` и прикрепляет отдельным файлом к релизу.

## Правило

Не выпускать HMI-тег без контроллерного тега с поддержкой `POLL 200 мс` (`HMI_POLL_MS=200`).
Несовместимость версий протокола означает «НЕТ СВЯЗИ» на панели.
