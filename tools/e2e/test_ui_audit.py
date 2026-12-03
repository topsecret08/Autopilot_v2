"""Аудит доступности и единообразия PWA."""

from __future__ import annotations


def _audit_ids(page):
    return page.evaluate("""
      () => {
        const seen = new Set();
        const duplicates = [];
        document.querySelectorAll('[id]').forEach((el) => {
          if (seen.has(el.id)) duplicates.push(el.id);
          seen.add(el.id);
        });
        return duplicates;
      }
    """)


def test_no_duplicate_ids(make_page, base_url):
    page = make_page()
    for path in ("/?page=dashboard", "/?page=hardware", "/?tab=prepare"):
        page.goto(base_url + path)
        page.wait_for_timeout(150)
        assert _audit_ids(page) == [], path

    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector("#chart-card")
    page.locator("#chart-card").click()
    page.wait_for_selector("#temp-modal.open")
    assert _audit_ids(page) == []


def test_controls_have_types_and_labels(make_page, base_url):
    page = make_page()
    for path in ("/?page=dashboard", "/?page=hardware", "/?page=calibration",
                 "/?page=autotune", "/?page=selection"):
        page.goto(base_url + path)
        page.wait_for_timeout(120)
        result = page.evaluate("""
          () => ({
            buttons: Array.from(document.querySelectorAll('button'))
              .filter((b) => !b.getAttribute('type')).length,
            images: Array.from(document.querySelectorAll('img'))
              .filter((img) => !img.hasAttribute('alt')).length,
            emptyLinks: Array.from(document.querySelectorAll('a'))
              .filter((a) => !a.textContent.trim() && !a.getAttribute('aria-label'))
              .length
          })
        """)
        assert result == {"buttons": 0, "images": 0, "emptyLinks": 0}, path


def test_no_horizontal_overflow_on_phone(make_page, base_url):
    page = make_page()
    page.set_viewport_size({"width": 360, "height": 640})
    for path in ("/?page=dashboard", "/?page=hardware", "/?page=calibration"):
        page.goto(base_url + path)
        page.wait_for_timeout(150)
        overflow = page.evaluate(
            "document.documentElement.scrollWidth - document.documentElement.clientWidth"
        )
        assert overflow <= 1, f"{path}: overflow {overflow}px"


def test_menu_groups_have_at_most_four_tasks(make_page, base_url):
    page = make_page()
    for group in ("work", "prepare", "diagnose", "system"):
        page.goto(base_url + f"/?tab={group}")
        page.wait_for_selector(".menu-tile")
        assert page.locator(".menu-tile").count() <= 4, group


def test_modal_focus_and_escape(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector("#chart-card")
    page.locator("#chart-card").click()
    page.wait_for_selector("#temp-modal.open")

    assert page.evaluate("document.activeElement.id") == "temp-close"
    assert page.locator("#chart-card").get_attribute("aria-expanded") == "true"

    page.keyboard.press("Escape")
    page.wait_for_function(
        "!document.querySelector('#temp-modal').classList.contains('open')"
    )
    assert page.locator("#chart-card").get_attribute("aria-expanded") == "false"


def test_dynamic_sensor_tiles(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('[data-sensor="pressure"]')
    assert page.locator('[data-sensor="flow"]').count() == 1
    assert page.locator('[data-sensor="level"]').count() == 0
    assert page.locator('[data-sensor="vacuum"]').count() == 0


def test_parameter_editor_opens_and_closes(make_page, base_url):
    page = make_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector('[data-param="reflux"]')
    page.locator('[data-param="reflux"]').click()
    page.wait_for_selector("#param-modal.open")
    assert page.locator("#param-input").input_value()
    page.keyboard.press("Escape")
    page.wait_for_function(
        "!document.querySelector('#param-modal').classList.contains('open')"
    )


def test_parameter_editor_step_matches_last_digit(make_page, base_url):
    cases = [
        ("t_fix", 78.5, "0.01", 78.51),
        ("hysteresis", 1.25, "0.01", 1.26),
        ("reflux", 2.3, "0.1", 2.4),
        ("decrement", 12, "1", 13),
    ]
    page = make_page()
    page.goto(base_url + "/?page=dashboard")
    for name, initial, step, after_plus in cases:
        page.locator(f'[data-param="{name}"]').click()
        page.wait_for_selector("#param-modal.open")
        inp = page.locator("#param-input")
        assert float(inp.input_value()) == initial, name
        assert inp.get_attribute("step") == step, name
        page.locator("#param-plus").click()
        assert abs(float(inp.input_value()) - after_plus) < 1e-6, name
        page.keyboard.press("Escape")
        page.wait_for_function(
            "!document.querySelector('#param-modal').classList.contains('open')"
        )


def test_dark_theme_is_default(context, base_url):
    page = context.new_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector("#chart-card")
    result = page.evaluate("""() => ({
      bg: getComputedStyle(document.body).backgroundColor,
      scheme: document.querySelector('meta[name="color-scheme"]')?.content
    })""")
    assert result["scheme"] == "dark"
    assert result["bg"] in ("rgb(18, 24, 32)", "rgba(18, 24, 32, 1)")


def test_theme_toggle_persists(context, base_url):
    page = context.new_page()
    page.goto(base_url + "/?page=dashboard")
    page.wait_for_selector("#ux-theme-btn")
    page.locator("#ux-theme-btn").click()

    result = page.evaluate("""() => ({
      theme: document.documentElement.dataset.theme,
      scheme: document.querySelector('meta[name="color-scheme"]')?.content,
      bg: getComputedStyle(document.body).backgroundColor
    })""")
    assert result["theme"] == "light"
    assert result["scheme"] == "light"
    assert result["bg"] in ("rgb(244, 246, 248)", "rgba(244, 246, 248, 1)")

    page.reload()
    page.wait_for_selector("#ux-theme-btn")
    assert page.evaluate("document.documentElement.dataset.theme") == "light"
