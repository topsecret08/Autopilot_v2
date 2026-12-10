# -*- coding: utf-8 -*-
"""E2E конструктора экранов HMI: локальный сервер + headless Chromium."""

from __future__ import annotations

import shutil
import struct
import sys
import tempfile
import threading
import json
import zipfile
import zlib
from pathlib import Path

import pytest
from playwright.sync_api import sync_playwright

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "hmi_designer"))

import serve  # noqa: E402


def png_bytes(w=2, h=2):
    raw = b"".join(b"\x00" + b"\xff\x00\x00" * w for _ in range(h))

    def chunk(kind, data):
        body = struct.pack(">I", len(data)) + kind + data
        return body + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    return (serve.PNG_SIG +
            chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


@pytest.fixture(scope="module")
def designer():
    tmp = Path(tempfile.mkdtemp(prefix="hmi_designer_e2e_"))
    serve.LAYOUTS = tmp / "layouts"
    serve.BACKUPS = tmp / "backups"
    serve.APPARATUS = tmp / "apparatus"
    serve.LIBRARY = tmp / "library"
    serve.LAYOUTS.mkdir(parents=True)
    parts_img = serve.LIBRARY / "parts" / "cat01" / "part.png"
    parts_img.parent.mkdir(parents=True)
    thumb = serve.LIBRARY / "thumbs" / "cat01__part.png"
    thumb.parent.mkdir(parents=True)
    parts_img.write_bytes(png_bytes(16, 24))
    thumb.write_bytes(png_bytes(8, 12))
    parts_img2 = serve.LIBRARY / "parts" / "cat01" / "part2.png"
    thumb2 = serve.LIBRARY / "thumbs" / "cat01__part2.png"
    parts_img2.write_bytes(png_bytes(18, 26))
    thumb2.write_bytes(png_bytes(9, 13))
    (serve.LIBRARY / "index.json").write_text(json.dumps({
        "version": 1,
        "categories": [{"id": "cat01", "name": "Тест", "count": 2}],
        "parts": [
            {"id": "cat01/part", "cat": "cat01",
             "file": "parts/cat01/part.png",
             "thumb": "thumbs/cat01__part.png",
             "w": 16, "h": 24, "label": "Тест · 1"},
            {"id": "cat01/part2", "cat": "cat01",
             "file": "parts/cat01/part2.png",
             "thumb": "thumbs/cat01__part2.png",
             "w": 18, "h": 26, "label": "Тест · 2"},
        ],
    }, ensure_ascii=False), encoding="utf-8")
    httpd = serve.create_server(0)
    port = httpd.server_address[1]
    th = threading.Thread(target=httpd.serve_forever, daemon=True)
    th.start()
    try:
        yield "http://127.0.0.1:%d" % port, tmp
    finally:
        httpd.shutdown()
        httpd.server_close()
        th.join(timeout=5)
        shutil.rmtree(tmp, ignore_errors=True)


@pytest.fixture(scope="module")
def browser():
    with sync_playwright() as p:
        b = p.chromium.launch()
        yield b
        b.close()


@pytest.fixture()
def page(browser, designer):
    base, _ = designer
    ctx = browser.new_context(viewport={"width": 1500, "height": 950})
    page = ctx.new_page()
    errors = []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.goto(base + "/")
    page.wait_for_selector("#palette .pal-btn")
    page.wait_for_timeout(150)
    yield page, errors
    assert not errors, "ошибки JavaScript: %s" % errors
    ctx.close()


def add(page, name):
    page.locator("#palette .pal-btn", has_text=name).first.click()


def test_loads_editor(page):
    p, _ = page
    assert "Конструктор" in p.title()
    assert p.locator("#palette .pal-btn").count() == 12
    assert p.locator("#rulerH").is_visible()

    add(p, "Датчик")
    assert p.locator(".layer.sensor").count() == 1
    assert p.locator("#inspector").inner_text().find("Датчик") >= 0


def test_new_widgets_and_save(page, designer):
    p, _ = page
    base, tmp = designer
    for name in ("Шкала", "График", "Слайдер", "Ввод", "Аварии"):
        add(p, name)
    assert p.locator(".layer.bar").count() == 1
    assert p.locator(".layer.chart").count() == 1
    assert p.locator(".layer.slider").count() == 1
    assert p.locator(".layer.input").count() == 1
    assert p.locator(".layer.alarm").count() == 1

    p.locator("#btnSave").click()
    p.wait_for_function("document.querySelector('#status').textContent.includes('Сохранено')")
    f = tmp / "layouts" / "my_distill" / "layout.json"
    assert f.is_file()
    text = f.read_text(encoding="utf-8")
    for t in ("bar", "chart", "slider", "input", "alarm"):
        assert '"type": "%s"' % t in text


def test_multiselect_align(page):
    p, _ = page
    add(p, "Текст")
    add(p, "Текст")
    layers = p.locator(".layer.text")
    layers.nth(0).click(position={"x": 5, "y": 5})
    layers.nth(1).click(position={"x": 5, "y": 5}, modifiers=["Shift"])
    assert "выбрано: 2" in p.locator("#inspector").inner_text().lower()
    p.locator("#inspector button[title='По левому краю']").click()
    xs = p.evaluate("state.layout.layers.filter(l => l.type === 'text').map(l => l.x)")
    assert len(set(xs)) == 1


def test_preview_and_validate(page):
    p, _ = page
    add(p, "Кнопка")
    p.locator("#btnPreview").click()
    assert p.locator("body.preview").count() == 1
    p.locator(".layer.button").first.click()
    assert p.locator(".preview-toast").is_visible()
    p.locator("#btnPreview").click()

    p.locator("#btnCheck").click()
    p.wait_for_selector("#validateModal:not([hidden])")
    assert p.locator("#validateTitle").inner_text()
    assert p.locator("#validateList").inner_text()
    p.locator("#validateClose").click()


def test_template_and_autosave(page):
    p, _ = page
    p.on("dialog", lambda d: d.accept())
    p.locator("#btnTemplates").click()
    p.locator("#tplBeer").click()
    p.wait_for_timeout(300)
    assert p.locator(".layer").count() >= 6
    p.wait_for_timeout(1200)  # автосохранение
    p.reload()
    p.wait_for_selector("#palette .pal-btn")
    p.wait_for_function("document.querySelector('#status').textContent.includes('Восстановлено')")
    assert p.locator(".layer").count() >= 6


def test_apparatus_constructor(page):
    p, _ = page
    p.locator("#viewApparatus").click()
    p.wait_for_selector(".app-part-card")
    p.locator(".app-part-card").nth(0).click()
    p.wait_for_timeout(300)
    p.locator(".app-part-card").nth(1).click()
    p.wait_for_timeout(400)
    assert p.locator(".app-part").count() == 2

    p.locator("#appPipe").click()
    for idx in (0, 1):
        box = p.locator(".app-part").nth(idx).bounding_box()
        assert box and box["width"] > 0 and box["height"] > 0
        p.mouse.click(box["x"] + box["width"] / 2, box["y"] + box["height"] / 2)
    p.wait_for_timeout(200)
    assert p.locator(".app-pipe").count() == 1

    p.locator("#appGroup").click()
    p.wait_for_timeout(1200)
    assert p.locator("#screensMain").is_visible()
    assert p.locator("#layers li").count() >= 3

