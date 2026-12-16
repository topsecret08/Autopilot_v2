#!/usr/bin/env python3
"""Небольшой дашборд статистики GitHub-репозитория.

Показывает всё, что отдаёт GitHub API:
  * звёзды, форки, watchers, открытые issue/PR;
  * просмотры и клоны за последние 14 дней (traffic API);
  * популярные источники переходов и страницы;
  * скачивания ассетов релизов (download_count);
  * последние релизы, теги и данные репозитория.

Запуск:
    python tools/github_stats.py --repo topsecret08/Autopilot_v2 --open
    python tools/github_stats.py --serve --port 8765
    python tools/github_stats.py --json

Токен берётся из GITHUB_TOKEN / GH_TOKEN или `gh auth token`.
Без токена публичные данные тоже работают, но traffic (просмотры/клоны)
GitHub отдаёт только владельцу/коллаборатору с push-доступом.
"""

from __future__ import annotations

import argparse
import html
import json
import os
import re
import shutil
import subprocess
import sys
import webbrowser
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen

API = "https://api.github.com"
DEFAULT_REPO = "topsecret08/Autopilot_v2"
USER_AGENT = "autopilot-github-stats/1.0"


class ApiError(RuntimeError):
    def __init__(self, status: int, message: str):
        super().__init__(message)
        self.status = status


def _request(path: str, token: str | None) -> Any:
    headers = {
        "Accept": "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28",
        "User-Agent": USER_AGENT,
    }
    if token:
        headers["Authorization"] = f"Bearer {token}"
    req = Request(API + path, headers=headers)
    try:
        with urlopen(req, timeout=30) as resp:
            raw = resp.read().decode("utf-8")
            return json.loads(raw) if raw else None
    except HTTPError as exc:
        detail = ""
        try:
            detail = exc.read().decode("utf-8", "replace")
        except Exception:
            pass
        raise ApiError(exc.code, detail or str(exc)) from exc
    except URLError as exc:
        raise ApiError(0, str(exc)) from exc


def _safe(path: str, token: str | None, errors: dict[str, str], key: str) -> Any:
    try:
        return _request(path, token)
    except ApiError as exc:
        if exc.status == 404:
            errors[key] = "нет данных или недостаточно прав"
        elif exc.status in (401, 403):
            errors[key] = "нужен токен с доступом к репозиторию (traffic API)"
        else:
            errors[key] = f"GitHub API: {exc.status or 'network'}"
        return None


def detect_repo() -> str:
    try:
        out = subprocess.run(
            ["git", "config", "--get", "remote.origin.url"],
            capture_output=True, text=True, timeout=10,
        ).stdout.strip()
    except Exception:
        return DEFAULT_REPO
    return parse_remote(out) or DEFAULT_REPO


def parse_remote(url: str) -> str | None:
    if not url:
        return None
    m = re.search(r"github\.com[/:]([^/]+)/([^/]+?)(?:\.git)?/?$", url.strip())
    if not m:
        return None
    owner, name = m.group(1), m.group(2)
    if not owner or not name:
        return None
    return f"{owner}/{name}"


def gh_token() -> str | None:
    if not shutil.which("gh"):
        return None
    try:
        out = subprocess.run(
            ["gh", "auth", "token"], capture_output=True, text=True, timeout=15,
        )
        return out.stdout.strip() or None if out.returncode == 0 else None
    except Exception:
        return None


def _releases(repo: str, token: str | None, errors: dict[str, str]) -> list[dict[str, Any]]:
    result: list[dict[str, Any]] = []
    for page in range(1, 6):
        chunk = _safe(f"/repos/{repo}/releases?per_page=100&page={page}",
                      token, errors, "releases")
        if not chunk:
            break
        result.extend(chunk)
        if len(chunk) < 100:
            break
    return result


def collect(repo: str, token: str | None) -> dict[str, Any]:
    errors: dict[str, str] = {}
    info = _safe(f"/repos/{repo}", token, errors, "repo")
    if info is None:
        raise SystemExit(f"Не удалось прочитать репозиторий {repo}: "
                         f"{errors.get('repo', 'нет доступа')}")

    views = _safe(f"/repos/{repo}/traffic/views", token, errors, "views")
    clones = _safe(f"/repos/{repo}/traffic/clones", token, errors, "clones")
    referrers = _safe(f"/repos/{repo}/traffic/popular/referrers", token,
                      errors, "referrers")
    paths = _safe(f"/repos/{repo}/traffic/popular/paths", token, errors, "paths")
    releases = _releases(repo, token, errors)
    rate = _safe("/rate_limit", token, errors, "rate")

    release_rows: list[dict[str, Any]] = []
    total_downloads = 0
    total_assets = 0
    for rel in releases:
        assets = rel.get("assets") or []
        rel_downloads = sum(int(a.get("download_count") or 0) for a in assets)
        total_downloads += rel_downloads
        total_assets += len(assets)
        release_rows.append({
            "tag": rel.get("tag_name") or "—",
            "name": rel.get("name") or rel.get("tag_name") or "—",
            "published_at": rel.get("published_at") or rel.get("created_at"),
            "prerelease": bool(rel.get("prerelease")),
            "draft": bool(rel.get("draft")),
            "url": rel.get("html_url") or "",
            "downloads": rel_downloads,
            "assets": [{
                "name": a.get("name") or "—",
                "size": int(a.get("size") or 0),
                "downloads": int(a.get("download_count") or 0),
                "url": a.get("browser_download_url") or "",
                "updated_at": a.get("updated_at") or "",
            } for a in assets],
        })

    return {
        "repo": repo,
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "info": {
            "full_name": info.get("full_name") or repo,
            "description": info.get("description") or "",
            "html_url": info.get("html_url") or f"https://github.com/{repo}",
            "stars": int(info.get("stargazers_count") or 0),
            "forks": int(info.get("forks_count") or 0),
            "watchers": int(info.get("subscribers_count") or 0),
            "open_issues": int(info.get("open_issues_count") or 0),
            "size_kb": int(info.get("size") or 0),
            "created_at": info.get("created_at"),
            "pushed_at": info.get("pushed_at"),
            "default_branch": info.get("default_branch") or "main",
            "license": (info.get("license") or {}).get("spdx_id") or "—",
            "topics": info.get("topics") or [],
        },
        "views": views,
        "clones": clones,
        "referrers": referrers or [],
        "paths": paths or [],
        "releases": release_rows,
        "totals": {
            "downloads": total_downloads,
            "assets": total_assets,
            "releases": len(release_rows),
            "views": None if views is None else int(views.get("count") or 0),
            "view_uniques": None if views is None else int(views.get("uniques") or 0),
            "clones": None if clones is None else int(clones.get("count") or 0),
            "clone_uniques": None if clones is None else int(clones.get("uniques") or 0),
        },
        "rate": None if rate is None else rate.get("rate"),
        "errors": errors,
    }


def format_int(value: Any) -> str:
    if value is None:
        return "—"
    try:
        return f"{int(value):,}".replace(",", " ")
    except (TypeError, ValueError):
        return "—"


def format_size(size: int) -> str:
    if size >= 1024 * 1024:
        return f"{size / (1024 * 1024):.1f} МБ"
    if size >= 1024:
        return f"{size / 1024:.1f} КБ"
    return f"{size} Б"


def format_date(value: str | None) -> str:
    if not value:
        return "—"
    try:
        dt = datetime.fromisoformat(value.replace("Z", "+00:00"))
        return dt.strftime("%d.%m.%Y")
    except ValueError:
        return value[:10]


def _date_label(ts: str) -> str:
    try:
        return datetime.fromisoformat(ts.replace("Z", "+00:00")).strftime("%d.%m")
    except ValueError:
        return ts[:10]


def _series(views: Any, clones: Any) -> list[dict[str, Any]]:
    days: dict[str, dict[str, Any]] = {}
    for src, key in ((views, "views"), (clones, "clones")):
        for item in (src or {}).get(key, []) if isinstance(src, dict) else []:
            day = str(item.get("timestamp") or "")[:10]
            if not day:
                continue
            row = days.setdefault(day, {"day": day, "views": 0, "clones": 0})
            row["views" if key == "views" else "clones"] = int(item.get("count") or 0)
    return [days[k] for k in sorted(days)]


def _esc(value: Any) -> str:
    return html.escape("" if value is None else str(value), quote=True)


def _bar(value: int, maximum: int) -> str:
    width = 0 if maximum <= 0 else max(0, min(100, round(value * 100 / maximum)))
    return f'<span class="bar" style="width:{width}%"></span>'


def render_html(data: dict[str, Any]) -> str:
    repo = data["info"]
    totals = data["totals"]
    series = _series(data.get("views"), data.get("clones"))
    max_day = max([max(r["views"], r["clones"]) for r in series] or [0])

    errors = data.get("errors") or {}
    traffic_note = ""
    if errors.get("views") or errors.get("clones"):
        traffic_note = (
            '<div class="notice">Просмотры и клоны GitHub отдаёт только за '
            'последние 14 дней и только владельцу/коллаборатору с push-доступом. '
            'Запустите с токеном: <code>GITHUB_TOKEN=…</code> или '
            '<code>gh auth token</code>.</div>'
        )

    def card(label: str, value: Any, hint: str = "") -> str:
        return (f'<div class="card"><div class="label">{_esc(label)}</div>'
                f'<div class="value">{_esc(value)}</div>'
                f'<div class="hint">{_esc(hint)}</div></div>')

    cards = "".join([
        card("Звёзды", format_int(repo["stars"])),
        card("Форки", format_int(repo["forks"])),
        card("Watchers", format_int(repo["watchers"])),
        card("Открытые issue/PR", format_int(repo["open_issues"])),
        card("Просмотры, 14 дней", format_int(totals["views"]),
             f"уникальных: {format_int(totals['view_uniques'])}"),
        card("Клоны, 14 дней", format_int(totals["clones"]),
             f"уникальных: {format_int(totals['clone_uniques'])}"),
        card("Скачивания релизов", format_int(totals["downloads"]),
             f"ассетов: {format_int(totals['assets'])}"),
        card("Релизы", format_int(totals["releases"]),
             f"лицензия: {repo['license']}"),
    ])

    if series:
        rows = "".join(
            f'<tr><td>{_esc(_date_label(r["day"]))}</td>'
            f'<td class="num">{_esc(format_int(r["views"]))}</td>'
            f'<td class="grow">{_bar(r["views"], max_day)}</td>'
            f'<td class="num">{_esc(format_int(r["clones"]))}</td>'
            f'<td class="grow">{_bar(r["clones"], max_day)}</td></tr>'
            for r in series
        )
        traffic = (
            '<h2>Просмотры и клоны по дням</h2>'
            '<div class="table-wrap"><table><thead><tr>'
            '<th>Дата</th><th>Просмотры</th><th></th><th>Клоны</th><th></th>'
            f'</tr></thead><tbody>{rows}</tbody></table></div>'
        )
    else:
        traffic = '<h2>Просмотры и клоны</h2><div class="empty">Нет данных traffic.</div>'

    release_rows: list[str] = []
    for rel in data.get("releases") or []:
        assets = rel.get("assets") or []
        if not assets:
            release_rows.append(
                f'<tr><td><a href="{_esc(rel["url"])}">{_esc(rel["tag"])}</a></td>'
                f'<td>{_esc(rel["name"])}</td><td>{_esc(format_date(rel["published_at"]))}</td>'
                f'<td colspan="6" class="muted">без ассетов</td></tr>'
            )
            continue
        for i, asset in enumerate(assets):
            tag_cell = (f'<a href="{_esc(rel["url"])}">{_esc(rel["tag"])}</a>'
                        if i == 0 else "")
            release_rows.append(
                f'<tr><td>{tag_cell}</td>'
                f'<td>{_esc(rel["name"]) if i == 0 else ""}</td>'
                f'<td>{_esc(format_date(rel["published_at"])) if i == 0 else ""}</td>'
                f'<td><a href="{_esc(asset["url"])}">{_esc(asset["name"])}</a></td>'
                f'<td class="num">{_esc(format_int(asset["downloads"]))}</td>'
                f'<td class="num">{_esc(format_size(asset["size"]))}</td></tr>'
            )
    releases_table = (
        '<h2>Скачивания релизов</h2>'
        '<div class="table-wrap"><table><thead><tr>'
        '<th>Релиз</th><th>Название</th><th>Дата</th><th>Файл</th>'
        '<th>Скачиваний</th><th>Размер</th></tr></thead><tbody>'
        f'{"".join(release_rows) or "<tr><td colspan=6 class=empty>нет релизов</td></tr>"}'
        '</tbody></table></div>'
        '<div class="footnote">GitHub считает скачивания только у ассетов релизов. '
        'Скачивания source-zip/source-tar через API не отдаются.</div>'
    )

    def simple_table(title: str, rows: list[dict[str, Any]], key: str,
                     label: str) -> str:
        body = "".join(
            f'<tr><td>{_esc(r.get(key) or r.get("title") or "—")}</td>'
            f'<td class="num">{_esc(format_int(r.get("count")))}</td>'
            f'<td class="num">{_esc(format_int(r.get("uniques")))}</td></tr>'
            for r in rows[:20]
        )
        empty = '<tr><td colspan="3" class="empty">нет данных</td></tr>'
        return (f'<h2>{_esc(title)}</h2><div class="table-wrap"><table><thead><tr>'
                f'<th>{_esc(label)}</th><th>Переходы</th><th>Уникальные</th>'
                f'</tr></thead><tbody>{body or empty}</tbody></table></div>')

    referrers = simple_table("Источники переходов", data.get("referrers") or [],
                             "referrer", "Источник")
    paths = simple_table("Популярные страницы", data.get("paths") or [],
                         "path", "Страница")

    errors_html = ""
    if errors:
        items = "".join(f"<li><b>{_esc(k)}</b>: {_esc(v)}</li>"
                        for k, v in errors.items())
        errors_html = f'<div class="notice warn"><b>Не всё удалось получить:</b><ul>{items}</ul></div>'

    rate = data.get("rate") or {}
    rate_text = ""
    if rate:
        rate_text = (f'GitHub API: {format_int(rate.get("remaining"))} / '
                     f'{format_int(rate.get("limit"))} запросов осталось.')

    generated = format_date(data.get("generated_at"))
    topics = "".join(f'<span class="tag">{_esc(t)}</span>' for t in repo.get("topics") or [])

    return f"""<!doctype html>
<html lang="ru">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="refresh" content="300">
<title>{_esc(repo["full_name"])} — статистика GitHub</title>
<style>
:root {{ color-scheme: dark; --bg:#0b1120; --card:#111a2e; --line:#24324d;
  --text:#e6edf7; --muted:#8ea0bd; --accent:#5eead4; --accent2:#60a5fa; }}
* {{ box-sizing:border-box; }}
body {{ margin:0; padding:24px; background:var(--bg); color:var(--text);
  font:15px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif; }}
main {{ max-width:1180px; margin:0 auto; }}
h1 {{ margin:0 0 4px; font-size:28px; }}
h2 {{ margin:28px 0 10px; font-size:18px; }}
a {{ color:var(--accent); text-decoration:none; }}
a:hover {{ text-decoration:underline; }}
.muted, .hint, .footnote {{ color:var(--muted); font-size:13px; }}
.cards {{ display:grid; grid-template-columns:repeat(auto-fit,minmax(170px,1fr));
  gap:12px; margin:18px 0; }}
.card {{ background:var(--card); border:1px solid var(--line); border-radius:14px;
  padding:14px 16px; }}
.card .label {{ color:var(--muted); font-size:13px; }}
.card .value {{ font-size:28px; font-weight:650; margin-top:2px; }}
.table-wrap {{ overflow:auto; border:1px solid var(--line); border-radius:12px; }}
table {{ width:100%; border-collapse:collapse; font-size:14px; }}
th, td {{ padding:9px 12px; border-bottom:1px solid var(--line); text-align:left;
  vertical-align:top; }}
th {{ color:var(--muted); font-weight:600; background:#0e1728; }}
tr:last-child td {{ border-bottom:0; }}
.num {{ text-align:right; white-space:nowrap; font-variant-numeric:tabular-nums; }}
.grow {{ width:38%; min-width:120px; }}
.bar {{ display:block; height:8px; border-radius:99px;
  background:linear-gradient(90deg,var(--accent2),var(--accent)); }}
.notice {{ background:#13233d; border:1px solid #2b4a74; border-radius:12px;
  padding:12px 14px; margin:12px 0; font-size:14px; }}
.notice.warn {{ background:#2a1d14; border-color:#6b4a24; }}
.notice ul {{ margin:6px 0 0 18px; padding:0; }}
code {{ background:#0a1222; border:1px solid var(--line); border-radius:6px;
  padding:1px 5px; }}
.empty {{ color:var(--muted); padding:12px; }}
.tag {{ display:inline-block; margin:3px 6px 0 0; padding:2px 8px; border-radius:99px;
  border:1px solid var(--line); color:var(--muted); font-size:12px; }}
</style>
</head>
<body><main>
<h1>{_esc(repo["full_name"])}</h1>
<div class="muted">{_esc(repo["description"])}</div>
<div class="muted">Обновлено: {_esc(generated)} · GitHub API · звёзды/форки/релизы/трафик</div>
{topics}
{traffic_note}
<div class="cards">{cards}</div>
{traffic}
{releases_table}
{referrers}
{paths}
{errors_html}
<div class="footnote">Traffic API хранит только 14 дней. Скачивания source-архивов
GitHub не отдаёт. Данные не кэшируются: при открытии страницы делается новый запрос.</div>
<div class="footnote">{_esc(rate_text)}</div>
</main></body></html>"""


def _serve(repo: str, token: str | None, port: int) -> None:
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self) -> None:  # noqa: N802
            try:
                data = collect(repo, token)
                body = render_html(data).encode("utf-8")
                code = 200
            except Exception as exc:  # noqa: BLE001
                body = (f"<h1>Ошибка</h1><pre>{html.escape(str(exc))}</pre>"
                        .encode("utf-8"))
                code = 500
            self.send_response(code)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_args: Any) -> None:
            return

    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    url = f"http://127.0.0.1:{port}/"
    print(f"Дашборд: {url}  (Ctrl+C — остановить)")
    webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Статистика GitHub-репозитория")
    parser.add_argument("--repo", default=None, help="owner/name (по умолчанию из git remote)")
    parser.add_argument("--token", default=None, help="GitHub token (лучше GITHUB_TOKEN/gh auth)")
    parser.add_argument("--out", default="dist/github_stats.html", help="куда сохранить HTML")
    parser.add_argument("--json", action="store_true", help="вывести JSON вместо HTML")
    parser.add_argument("--serve", action="store_true", help="локальный дашборд с обновлением")
    parser.add_argument("--port", type=int, default=8765, help="порт для --serve")
    parser.add_argument("--open", action="store_true", help="открыть HTML/дашборд в браузере")
    args = parser.parse_args(argv)

    repo = args.repo or detect_repo()
    token = args.token or os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
    if not token:
        token = gh_token()
    if not token:
        print("⚠ Токен не найден: просмотры/клоны будут недоступны (traffic API).",
              file=sys.stderr)

    data = collect(repo, token)
    if args.json:
        print(json.dumps(data, ensure_ascii=False, indent=2))
        return 0

    if args.serve:
        _serve(repo, token, args.port)
        return 0

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(render_html(data), encoding="utf-8")
    print(f"Сохранено: {out}")
    if args.open:
        webbrowser.open(out.resolve().as_uri())
    return 0


if __name__ == "__main__":
    for _stream in (sys.stdout, sys.stderr):
        if hasattr(_stream, "reconfigure"):
            _stream.reconfigure(encoding="utf-8", errors="replace")
    raise SystemExit(main())
