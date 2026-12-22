"""Сценарные тесты PWA без платы (Playwright + мок API)."""

from __future__ import annotations

import json
import re


def test_dashboard_renders_telemetry(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")

    page.wait_for_function(
        "document.querySelector('#temp-cube')?.textContent === '78.50'"
    )
    assert page.locator("#power-value").inner_text() == "42"
    assert page.locator("#tab-bar a").count() == 4
    assert page.locator('#start-btn').is_visible()


def test_alarm_banner_and_status(make_page, base_url):
    page = make_page({"safety": 0, "estop": 1})
    page.goto(base_url + "/?page=dashboard")

    page.wait_for_function(
        "document.querySelector('#connection-label')?.textContent === 'Авария'"
    )
    banner = page.locator("#safety-banner")
    assert banner.is_visible()
    assert "E-STOP" in banner.inner_text()


def test_api_requests_have_no_key_header(make_page, base_url, api_requests):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")

    page.wait_for_function(
        "document.querySelector('#temp-cube')?.textContent === '78.50'"
    )
    state_calls = [r for r in api_requests if r["path"] == "/api/state"]
    assert state_calls, "PWA не запросила /api/state"
    assert all("x-api-key" not in r["headers"] for r in api_requests)


def test_start_posts_to_device(make_page, base_url, api_requests):
    page = make_page({"running": 0})
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('#start-btn')

    page.locator('#start-btn').click()
    page.locator('#mode-picker [data-mode="rectify"]').click()

    # Старт опасен: перед POST появляется подтверждение из ux.js.
    page.wait_for_selector('#ux-confirm.open')
    page.locator('#ux-confirm-ok').click()
    page.wait_for_timeout(300)

    posts = [r for r in api_requests
             if r["path"] == "/api/start" and r["method"] == "POST"]
    assert posts, "выбор режима не отправил POST /api/start"
    assert json.loads(posts[-1]["body"] or "{}").get("mode") == "rectify"


def test_start_can_be_cancelled(make_page, base_url, api_requests):
    page = make_page({"running": 0})
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('#start-btn')

    page.locator('#start-btn').click()
    page.locator('#mode-picker [data-mode="rectify"]').click()
    page.wait_for_selector('#ux-confirm.open')
    page.locator('#ux-confirm-cancel').click()
    page.wait_for_timeout(300)

    posts = [r for r in api_requests
             if r["path"] == "/api/start" and r["method"] == "POST"]
    assert not posts, "отмена подтверждения не должна отправлять POST /api/start"


def test_overflow_banner_and_reset(make_page, base_url, api_requests):
    page = make_page({"overflow_latched": 1, "running": 0})
    page.goto(base_url + "/?page=dashboard")

    banner = page.locator("#overflow-banner")
    page.wait_for_selector("#overflow-banner:not(.hidden)")
    assert "Переполнение" in banner.inner_text()
    page.wait_for_function(
        "document.querySelector('#connection-label')?.textContent === 'Перелив'"
    )

    page.locator('#overflow-banner [data-action="overflow-reset"]').click()
    page.wait_for_selector('#ux-confirm.open')
    page.locator('#ux-confirm-ok').click()
    page.wait_for_timeout(300)

    posts = [r for r in api_requests
             if r["path"] == "/api/overflow/reset" and r["method"] == "POST"]
    assert posts, "кнопка сброса не отправила POST /api/overflow/reset"


def test_observer_mode_blocks_commands(make_page, base_url, api_requests):
    page = make_page({"running": 0})
    page.add_init_script(
        "localStorage.setItem('autopilot.ux.observer', 'true');"
    )
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('#start-btn')

    page.locator('#start-btn').click()
    page.locator('#mode-picker [data-mode="rectify"]').click()
    page.wait_for_timeout(300)

    assert page.locator('#ux-confirm.open').count() == 0
    posts = [r for r in api_requests
             if r["path"] == "/api/start" and r["method"] == "POST"]
    assert not posts, "режим наблюдателя не должен отправлять команды"


def test_mode_tiles_are_always_visible_and_highlight_active(make_page, base_url):
    page = make_page({"mode": "rectify"})
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_function(
        "document.querySelector('#temp-cube')?.textContent === '78.50'"
    )

    picker = page.locator("#mode-picker")
    assert picker.is_visible()
    # Плитки — тот же набор из 8 режимов, что отдаёт /api/hardware.
    assert page.locator("#mode-picker [data-mode]").count() == 8
    active = page.locator('#mode-picker [data-mode="rectify"]')
    assert "active" in (active.get_attribute("class") or "")
    assert active.get_attribute("aria-pressed") == "true"
    assert page.locator("#mode-cancel").count() == 0
    assert "Ректификация" in page.locator("#mode-status").inner_text()


def test_start_scrolls_to_visible_mode_picker(make_page, base_url):
    page = make_page({"running": 0})
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('#start-btn')

    page.locator("#start-btn").click()
    assert page.locator("#mode-picker").is_visible()
    assert page.evaluate(
        "document.activeElement === document.querySelector('#mode-picker .mode-tile')"
    )


def test_setup_ap_banner_and_scan_without_key(make_page, base_url,
                                              api_requests):
    page = make_page(wifi_state="fallback-ap")
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector("#setup-banner", state="visible")

    assert "режиме настройки" in page.locator("#setup-banner").inner_text()
    assert not page.locator("#api-key-modal.open").count()

    page.goto(base_url + "/?page=network")
    page.wait_for_selector("#wifi-scan")
    assert "точка доступа" in page.locator("#wifi-status").inner_text()
    assert page.locator("#network-setup-hint").is_visible()

    page.locator("#wifi-scan").click()
    page.wait_for_selector('[data-ssid="Home-2.4"]')

    scan_calls = [r for r in api_requests
                  if r["path"] == "/api/wifi/scan"]
    assert scan_calls, "PWA не отправила запрос сканирования"
    assert all("x-api-key" not in r["headers"] for r in scan_calls)
    assert not page.locator("#api-key-modal.open").count()


def test_system_group_navigation(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?tab=system")

    ota_link = page.locator('[data-page-link="ota"]')
    assert ota_link.is_visible()
    ota_link.click()

    page.wait_for_selector("#ota-url")
    assert page.locator("#page-title").inner_text()


def test_hardware_page_lists_roles(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=hardware")

    page.wait_for_selector("#hw-temp-cube")
    assert page.locator("#hw-temp-column").count() == 1
    assert page.locator("#hw-dev-reflux").count() == 1
    assert page.locator("#hw-save").is_visible()
    assert page.locator("select").count() >= 4


def test_network_scan_and_manual_connect(make_page, base_url, api_requests):
    page = make_page()
    page.goto(base_url + "/?page=network")
    page.wait_for_selector("#wifi-scan")
    assert "Old-Net" in page.locator("#wifi-status").inner_text()

    page.locator("#wifi-scan").click()
    page.wait_for_selector('[data-ssid="Home-2.4"]')
    assert page.locator(".wifi-network").count() == 2

    page.locator('[data-ssid="Home-2.4"]').click()
    assert page.locator("#wifi-ssid").input_value() == "Home-2.4"
    page.locator("#wifi-pass").fill("password123")
    page.locator("#wifi-form button[type=submit]").click()
    page.wait_for_function(
        "document.querySelector('#wifi-status')?.textContent.includes('Home-2.4')"
    )
    posts = [r for r in api_requests
             if r["path"] == "/api/wifi" and r["method"] == "POST"]
    assert posts, "PWA не отправила POST /api/wifi"
    assert json.loads(posts[-1]["body"]) == {
        "ssid": "Home-2.4", "pass": "password123",
    }
    assert any(r["path"] == "/api/wifi/scan" and r["method"] == "POST"
               for r in api_requests)
    assert "x-api-key" not in posts[-1]["headers"]


def test_health_shows_hmi_storage_capability(make_page, base_url, api_requests):
    page = make_page()
    page.goto(base_url + "/?page=health")

    page.wait_for_selector("#storage-status .card-row")
    text = page.locator("#storage-status").inner_text()
    assert "HMI TF" in text
    assert "Bulk-передача: доступна" in text
    assert any(r["path"] == "/api/storage/status" for r in api_requests)

    # data_service.hmi_capabilities из ответа контроллера виден в UI.
    assert "Сервис HMI: v2 · available · TF готова" in text
    assert "HMI файлы: чтение — да, запись — нет" in text
    assert "HMI БД: export — да, backup — нет" in text
    assert "HMI bulk: transfer — да, import — нет" in text
    assert "HMI TF: свободно 3.0 ГБ из 29.9 ГБ" in text
    assert "Проба: 1 с назад" in text
    assert "ответ обрезан" not in text

    # Действия выводятся из флагов: экспорт есть, запись на HMI выключена.
    assert not page.get_by_role("button", name="История HMI").is_disabled()
    assert not page.get_by_role("button", name="CSV истории").is_disabled()
    assert page.get_by_role("button", name="Загрузить рецепт").is_disabled()


def test_health_disables_actions_when_capability_missing(make_page, base_url):
    page = make_page(storage_status={
        "data_service": {
            "status": "available",
            "reason": "ok",
            "transport": "wifi_http",
            "base_url": "http://192.168.1.51:8080",
            "hmi_capabilities": {
                "probed": True,
                "version": 2,
                "status": "available",
                "hmi_sd_ready": True,
                "file_read": True,
                "file_write": False,
                "db_export": False,
                "db_backup": False,
                "bulk_transfer": False,
                "write_enabled": False,
                "age_ms": 500,
            },
        },
    })
    page.goto(base_url + "/?page=health")

    page.wait_for_selector("#storage-status .card-row")
    text = page.locator("#storage-status").inner_text()
    assert "HMI БД: export — нет, backup — нет" in text
    assert page.get_by_role("button", name="История HMI").is_disabled()
    assert page.get_by_role("button", name="CSV истории").is_disabled()
    assert page.get_by_role("button", name="Загрузить рецепт").is_disabled()


def test_health_marks_capabilities_unprobed(make_page, base_url):
    page = make_page(storage_status={
        "data_service": {
            "status": "configured",
            "reason": "endpoint_configured_not_probed",
            "transport": "wifi_http",
            "base_url": "http://192.168.1.51:8080",
            "hmi_capabilities": {"probed": False},
        },
    })
    page.goto(base_url + "/?page=health")

    page.wait_for_selector("#storage-status .card-row")
    text = page.locator("#storage-status").inner_text()
    assert "Сервис HMI: endpoint задан, возможности не получены" in text
    assert "HMI БД:" not in text
    assert page.get_by_role("button", name="История HMI").is_disabled()


def test_health_shows_degraded_storage_reason(make_page, base_url):
    page = make_page(storage_status={
        "capabilities": {
            "bulk_transfer": "unavailable",
            "hmi_data_service": "unavailable",
            "hmi_can_control": True,
        },
        "data_service": {
            "status": "unavailable",
            "reason": "not_configured",
            "transport": "",
            "base_url": "",
        },
    })
    page.goto(base_url + "/?page=health")

    page.wait_for_selector("#storage-status .card-row")
    text = page.locator("#storage-status").inner_text()
    assert "сервис недоступен" in text
    assert "not_configured" in text
    assert "Bulk-передача: недоступна" in text


def test_health_does_not_claim_local_controller_storage(make_page, base_url):
    page = make_page(storage_status={
        "storage_owner": "controller_local",
        "storage_migrated_to_hmi": False,
        "data_service": {"status": "unavailable", "reason": "not_configured"},
    })
    page.goto(base_url + "/?page=health")

    page.wait_for_selector("#storage-status .card-row")
    text = page.locator("#storage-status").inner_text()
    assert "Локальные SD/БД контроллера" not in text
    assert "controller_local · ожидается HMI TF" in text


def test_temperature_chart_opens_log(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_function(
        "document.querySelector('#temp-cube')?.textContent === '78.50'"
    )

    page.locator("#chart-card").click()
    page.wait_for_selector("#temp-modal.open")
    assert page.locator("#temp-log .temp-row").count() >= 1
    assert page.locator("#temp-summary").inner_text()
    assert page.locator("#temp-title").inner_text()


def test_temperature_log_highlights_invalid_sensor(make_page, base_url):
    page = make_page({"cube": -127, "col": -127})
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector("#chart-card")
    page.wait_for_timeout(500)

    page.locator("#chart-card").click()
    page.wait_for_selector("#temp-modal.open")
    assert page.locator("#temp-log .temp-row.alarm").count() >= 1


def test_manifest_and_offline_assets(base_url, context):
    manifest = context.request.get(base_url + "/manifest.json")
    assert manifest.ok
    data = manifest.json()
    assert data["name"].startswith("Autopilot")
    assert data["display"] in ("standalone", "fullscreen", "minimal-ui")

    offline = context.request.get(base_url + "/offline.html")
    assert offline.ok
    assert re.search(r"offline|офлайн|сеть", offline.text(), re.IGNORECASE)


def test_generated_design_tokens_are_served(base_url, context):
    tokens = context.request.get(base_url + "/css/tokens.css")
    assert tokens.ok
    assert "tokens.generated.css" in tokens.text()

    generated = context.request.get(base_url + "/css/tokens.generated.css")
    assert generated.ok
    assert "--ds-color-accent" in generated.text()


def test_dashboard_gear_opens_mode_settings(make_page, base_url, api_requests):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('#mode-picker [data-settings="mode"]')

    page.locator('#mode-picker [data-settings="mode"]').click()
    page.wait_for_selector('#device-settings.open')
    # Данные вкладки подгружаются асинхронно (/api/hardware, /api/config,
    # /api/param): ждём отрисовки тела, иначе проверяем ещё «Загрузка…».
    page.wait_for_selector('#ds-mode')
    assert "Режим" in page.locator("#ds-title").inner_text()

    # Матрица режима: обязательные данные, функции и настройки.
    # Заголовки блоков выводятся капсом (text-transform), поэтому сравниваем
    # без учёта регистра.
    body = page.locator("#ds-body")
    text = body.inner_text().lower()
    assert "обязательные данные" in text
    assert "функции режима" in text
    assert "что настраивается" in text
    # Список режимов в листе — все 8, как у плиток дашборда.
    assert page.locator("#ds-mode option").count() == 8

    # Переключение на датчики: роли 1-Wire и порог ТСА.
    page.locator('[data-ds-tab="sensors"]').click()
    assert page.locator('[data-ds-temp="cube"]').count() == 1
    assert page.locator("#ds-tsa").is_visible()

    # Исполнители: чекбоксы приводов из фикстуры.
    page.locator('[data-ds-tab="actuators"]').click()
    assert page.locator('[data-ds-dev="reflux"]').is_checked()
    assert not page.locator('[data-ds-dev="vacuum_pump"]').is_checked()

    page.locator('[data-ds-dev="vacuum_pump"]').check()
    page.locator("#ds-save").click()
    page.wait_for_timeout(300)

    posts = [r for r in api_requests
             if r["path"] == "/api/hardware" and r["method"] == "POST"]
    assert posts, "сохранение исполнителей не отправило POST /api/hardware"
    # Сохраняется только активная вкладка: карта датчиков не уходит.
    payload = json.loads(posts[-1]["body"])
    assert "temp" not in payload
    assert "temp_backup" not in payload
    assert set(payload["devices"]) == {
        "reflux", "cooling", "water_valve", "vacuum_pump",
        "stirrer", "doser", "valves",
    }


def test_dashboard_gear_saves_sensor_roles(make_page, base_url, api_requests):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('#mode-picker [data-settings="mode"]')

    page.locator('#mode-picker [data-settings="mode"]').click()
    page.wait_for_selector('#device-settings.open')
    page.locator('[data-ds-tab="sensors"]').click()

    page.select_option('[data-ds-temp="tank"]', "2")
    page.select_option('[data-ds-temp-backup="tank"]', "3")
    page.locator("#ds-save").click()
    page.wait_for_timeout(300)

    posts = [r for r in api_requests
             if r["path"] == "/api/hardware" and r["method"] == "POST"]
    assert posts, "сохранение датчиков не отправило POST /api/hardware"
    body = json.loads(posts[-1]["body"])
    assert body["temp_backup"]["tank"] == 3
    assert body["temp"]["tank"] == 2
    # Приводы с вкладки «Исполнители» этим сохранением не трогаются.
    assert "reflux" not in body["devices"]


def test_each_process_mode_has_a_distinct_dashboard(make_page, base_url):
    cases = {
        "distill": ("Дистилляция", "tc", True),
        "rectify": ("Ректификация", "ts", True),
        "nbk": ("Непрерывная бражная колонна", "tc", False),
        "vacuum": ("Вакуумная перегонка", "vacuum", False),
        "double": ("Двойная / дробная перегонка", "tc", True),
        "beer": ("Пивоварение", "tc", False),
        "pvk": ("ПВК", "jacket", False),
        "ferment": ("Брожение", "tank", False),
    }
    metric_signatures = set()

    for mode, (title, primary_metric, uses_fraction_controls) in cases.items():
        page = make_page({"mode": mode})
        page.goto(base_url + "/?page=dashboard")
        page.wait_for_function(
            "document.querySelector('#mode-overview')?.dataset.mode === " +
            json.dumps(mode)
        )
        panel = page.locator("#mode-overview")
        assert panel.locator("h2").inner_text() == title
        assert page.locator(
            f'#mode-overview [data-mode-value="{primary_metric}"]'
        ).count() == 1
        assert panel.locator(".mode-sequence").is_visible()
        assert page.locator("#legacy-temp-kpis").is_hidden()
        assert page.locator("#legacy-rate-kpis").is_hidden()
        assert page.locator("#fraction-control-card").is_visible() == uses_fraction_controls

        signature = tuple(
            page.locator("#mode-overview [data-mode-value]").evaluate_all(
                "(nodes) => nodes.map((node) => node.dataset.modeValue)"
            )
        )
        metric_signatures.add(signature)

    assert len(metric_signatures) == len(cases), (
        "у каждого режима должен быть собственный набор показателей"
    )


def test_sensor_settings_can_configure_mixed_type_redundancy(
        make_page, base_url, api_requests):
    page = make_page({"running": 0})
    page.goto(base_url + "/?page=dashboard")
    page.locator('[data-settings="actuators"]').click()
    page.wait_for_selector("#device-settings.open")
    page.locator('[data-ds-tab="sensors"]').click()
    page.wait_for_selector('[data-ntc-channel="0"]')
    assert any(request["path"] == "/api/ntc" for request in api_requests)

    page.locator('[data-ds-temp-src="cube"]').select_option("2")
    page.locator('[data-ds-temp-ntc="cube"]').select_option("0")
    page.locator('[data-ds-temp-ntc-backup="cube"]').select_option("1")
    page.locator('[data-ds-temp="cube"]').select_option("0")

    with page.expect_request(
            lambda request: request.url.endswith("/api/hardware")
            and request.method == "POST") as request_info:
        page.locator("#ds-save").click()
    payload = json.loads(request_info.value.post_data or "{}")
    assert payload["temp_src"]["cube"] == 2
    assert payload["temp_ntc"]["cube"] == 0
    assert payload["temp_ntc_backup"]["cube"] == 1
    assert payload["temp"]["cube"] == 0



def test_websocket_drives_live_dashboard(make_page, base_url):
    page = make_page({"running": 0, "mode": "distill"})
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_function(
        "window.__autopilotMockWs?.readyState === window.WebSocket.OPEN"
    )
    page.wait_for_function("window.__autopilotMockWs?.lastSent === 'get'")

    page.evaluate("""() => {
      const frame = {
        tc: 80.1, ts: 56.3, p: 35, p_auto: 50, p_manual: 0, m: 2.5,
        sa: 1, es: 0, lv: -1, r: 1, stg: 4, paused: 1, mode: "rectify",
        pressure: -1, vacuum: -1, heads: 100, body: 500, tails: 0,
        jacket: -1, tank: -1, elapsed: 120, estop_healthy: 1,
        level_required_fault: 0, actions_blocked: 0, overflow_latched: 0,
        scale_g: -1, scale_ml: -1, scale_flow: -1, fl: 0, eq: 0,
        vg: 0, nf: 0, vo: 0, ph: 0, qs: 85, boost_active: 0,
        cool_guard: 0, finish_active: 0, finish_left_s: 0,
        boost_power: 50, boost_stop_cube: 70, boost_stop_col: 80,
        mb_abv: 0, abv_est_valid: 1
      };
      window.__autopilotMockWs.onmessage({
        data: JSON.stringify(frame)
      });
    }""")

    page.wait_for_function(
        "document.querySelector('#temp-cube')?.textContent === '80.10'"
    )
    assert page.locator("#temp-steam").inner_text() == "56.30"
    assert page.locator("#power-value").inner_text() == "35"
    page.wait_for_function(
        "document.querySelector('#mode-overview')?.dataset.mode === 'rectify'"
    )
    assert page.locator("#connection-label").inner_text() == "Online"
