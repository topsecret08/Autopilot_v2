"""UX v3: готовность, проверка, QR-этикетка и виджет."""

from __future__ import annotations


def test_readiness_ready_state(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")

    page.wait_for_selector("#v3-readiness .v3-ready")
    text = page.locator("#v3-readiness").inner_text()
    assert "можно запускать" in text
    assert page.locator('[data-v3-action="start"]').is_visible()


def test_readiness_lists_blockers(make_page, base_url):
    page = make_page(
        {"estop": 1, "safety": 0, "running": 0},
    )
    page.goto(base_url + "/?page=dashboard")

    page.wait_for_function(
        "document.querySelector('#v3-readiness')?.textContent.includes('E-STOP нажат')"
    )
    text = page.locator("#v3-readiness").inner_text()
    assert "Авария не сброшена" in text
    assert page.locator('[data-v3-action="estop"]').is_visible()


def test_dashboard_hint_tracks_stage(make_page, base_url):
    page = make_page({"stage": 4})
    page.goto(base_url + "/?page=dashboard")

    page.wait_for_function(
        "document.querySelector('#v3-context-hint')?.textContent.includes('Отбор тела')"
    )


def test_qr_label_opens_and_renders(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('[data-v3-label="current"]')

    page.locator('[data-v3-label="current"]').click()
    page.wait_for_selector("#v3-label-modal.open")

    assert page.locator("#v3-label-modal").inner_text().startswith("QR-этикетка")
    assert page.locator("#v3-label-modal svg.v3-qr").count() == 1
    page.keyboard.press("Escape")
    page.wait_for_function(
        "!document.querySelector('#v3-label-modal').classList.contains('open')"
    )


def test_health_check_all_lists_results(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=health")
    page.wait_for_selector('[data-v3-action="checkall"]')

    page.locator('[data-v3-action="checkall"]').click()
    page.wait_for_selector("#v3-checkall-results .v3-check-row")
    assert page.locator("#v3-checkall-results .v3-check-row").count() >= 8


def test_health_shows_safety_thresholds(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=health")
    page.wait_for_selector("#v3-readiness")

    text = page.locator("#app").inner_text()
    assert "110 °C" in text
    assert "100 °C" in text
    assert "0.8 бар" in text
    assert "0.3 л/мин" in text


def test_health_compares_runs(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=health")
    page.wait_for_selector("#v3-run-a")

    page.select_option("#v3-run-a", "0")
    page.select_option("#v3-run-b", "1")
    page.locator("[data-v3-compare]").click()
    page.wait_for_selector("#v3-compare-result table")

    text = page.locator("#v3-compare-result").inner_text()
    assert "Объём" in text
    assert "Во втором прогоне объём больше" in text


def test_scale_wizard_posts_real_commands(make_page, base_url, api_requests):
    page = make_page()
    page.goto(base_url + "/?page=health")
    page.wait_for_selector('[data-v3-scale="tare"]')

    page.locator('[data-v3-scale="tare"]').click()
    page.wait_for_timeout(300)
    assert any(r["path"] == "/api/calib/scale/tare"
               and r["method"] == "POST" for r in api_requests)

    page.locator('[data-v3-scale="start"]').click()
    page.wait_for_timeout(300)
    calls = [r for r in api_requests
             if r["path"] == "/api/calib/scale/start" and r["method"] == "POST"]
    assert calls
    assert "x-api-key" not in calls[-1]["headers"]


def test_widget_renders_live_state(make_page, base_url):
    page = make_page()
    page.set_viewport_size({"width": 360, "height": 640})
    page.goto(base_url + "/widget.html")

    page.wait_for_function(
        "document.querySelector('#widget-col')?.textContent === '55.2'"
    )
    assert page.locator("#widget-cube").inner_text() == "78.5 °C"
    assert page.locator("#widget-power").inner_text() == "42%"
    assert "760" in page.locator("#widget-volume").inner_text()
    assert page.locator("#widget-mode").inner_text() == "Перегон"
    assert "Тело" in page.locator("#widget-stage").inner_text()

    overflow = page.evaluate(
        "document.documentElement.scrollWidth - document.documentElement.clientWidth"
    )
    assert overflow <= 1, f"widget: overflow {overflow}px"


def test_widget_explains_offline(make_page, base_url):
    page = make_page(api_offline=True)
    page.goto(base_url + "/widget.html")

    page.wait_for_function(
        "document.querySelector('#widget-note')?.textContent.includes('Нет связи с платой')"
    )
    assert page.locator("#widget-status").get_attribute("data-state") == "off"


def test_widget_works_without_key(make_page, base_url, api_requests):
    page = make_page()
    page.goto(base_url + "/widget.html")

    page.wait_for_function(
        "document.querySelector('#widget-note')?.textContent.includes('Процесс идёт')"
    )
    assert page.locator("#widget-status").get_attribute("data-state") == "on"
    calls = [r for r in api_requests if r["path"] == "/api/state"]
    assert calls
    assert all("x-api-key" not in r["headers"] for r in calls)
