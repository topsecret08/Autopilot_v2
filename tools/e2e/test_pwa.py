"""Сценарные тесты PWA без платы (Playwright + мок API)."""

from __future__ import annotations

import json
import re


def test_dashboard_renders_telemetry(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")

    page.wait_for_function(
        "document.querySelector('#temp-cube')?.textContent === '78.5'"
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


def test_api_key_is_sent(make_page, base_url, api_requests):
    page = make_page(api_key="E2E-KEY-123")
    page.goto(base_url + "/?page=dashboard")

    page.wait_for_function(
        "document.querySelector('#temp-cube')?.textContent === '78.5'"
    )
    state_calls = [r for r in api_requests if r["path"] == "/api/state"]
    assert state_calls, "PWA не запросила /api/state"
    assert state_calls[0]["headers"].get("x-api-key") == "E2E-KEY-123"


def test_start_posts_to_device(make_page, base_url, api_requests):
    page = make_page({"running": 0}, api_key="E2E-KEY-123")
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('#start-btn')

    page.locator('#start-btn').click()
    page.locator('#mode-picker [data-mode="rectify"]').click()
    page.wait_for_timeout(300)

    posts = [r for r in api_requests
             if r["path"] == "/api/start" and r["method"] == "POST"]
    assert posts, "выбор режима не отправил POST /api/start"
    assert json.loads(posts[-1]["body"] or "{}").get("mode") == "rectify"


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
    page = make_page(api_key="E2E-KEY-123")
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
    assert posts[-1]["headers"].get("x-api-key") == "E2E-KEY-123"


def test_health_shows_hmi_storage_capability(make_page, base_url, api_requests):
    page = make_page()
    page.goto(base_url + "/?page=health")

    page.wait_for_selector("#storage-status .card-row")
    text = page.locator("#storage-status").inner_text()
    assert "HMI TF" in text
    assert "Bulk-передача: доступна" in text
    assert any(r["path"] == "/api/storage/status" for r in api_requests)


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
        "document.querySelector('#temp-cube')?.textContent === '78.5'"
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
    assert data["name"].startswith("Automatika")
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
