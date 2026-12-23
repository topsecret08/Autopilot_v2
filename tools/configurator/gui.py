"""Tkinter-интерфейс конфигуратора Autopilot."""

from __future__ import annotations

import csv
import datetime
import json
import os
import sys
import threading
import time
import tkinter as tk
import webbrowser
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

from . import (appupdate, embed, i18n, idf_installer, release, settings_file,
               source_build, storage, store, usb)
from .i18n import t
from .version import APP_VERSION
from .param_step import adjust_text
from .core import DeviceClient, DeviceError, file_sha256
from .theme import (ACCENT, ACCENT_HOVER, BG, BORDER, BUTTON_HOVER, CARD, CARD_ALT, CONTROL_BG,
                    DANGER, DANGER_CONTAINER, DANGER_HOVER, FONT_FAMILY, INPUT_BG, MONO_FALLBACK,
                    MUTED, ON_ACCENT, ON_DANGER_CONTAINER, SIDEBAR, SIDEBAR_ACTIVE, SUBTLE, SUCCESS,
                    TEXT, WARNING, apply_theme, card)

ICON_PATH = (Path(sys._MEIPASS) / "tools" if getattr(sys, "frozen", False)
             else Path(__file__).resolve().parent.parent) / "autopilot.ico"
ASSETS_DIR = ((Path(sys._MEIPASS) / "tools" / "configurator" / "assets")
              if getattr(sys, "frozen", False)
              else Path(__file__).resolve().parent / "assets")
LOGO_PATH = ASSETS_DIR / "logo.png"

# Один список полей на всё приложение: используется экспортом/импортом
# настроек; отдельной страницы «Параметры» больше нет.
CONTROL_FIELDS = [
    ("ctrl_mode", "Режим управления", "0"),
    ("out_dev", "Устройство отбора (0 valve / 1 pump)", "0"),
    ("hys", "Гистерезис, °C", "0.5"),
    ("rate_mlmin", "Скорость отбора, мл/мин", "60"),
    ("flow_mlmin", "Полный поток, мл/мин", "60"),
    ("steps_per_ml", "Шагов на мл", "1000"),
    ("adaptive_pid", "Адаптивный PID (0/1)", "0"),
]

REGULATOR_FIELDS = [
    ("regulator", "Тип регулятора (0..5)", "0"),
    ("reg_gpio", "GPIO регулятора", "-1"),
    ("reg_freq", "Частота PWM, Гц", "5000"),
    ("reg_resolution", "Разрешение PWM", "10"),
    ("reg_inverted", "Инверсия PWM (0/1)", "0"),
    ("reg_baud", "UART baud (для UART-регулятора)", "9600"),
    ("analog_range", "Аналоговый диапазон", "0"),
    ("analog_min_pct", "Аналог min, %", "0"),
    ("analog_max_pct", "Аналог max, %", "100"),
    ("ssvr_power_sqrt", "SSVR power sqrt (0/1)", "0"),
    ("tsa_threshold_c", "Порог TSA, °C", "0"),
]

# Устройство ждёт эти поля как JSON-логические, а не как числа.
BOOL_FIELDS = {"adaptive_pid", "reg_inverted", "ssvr_power_sqrt"}


def parse_field_values(vars_dict) -> dict:
    """Значения формы -> тело запроса. Пустые поля пропускаются.

    Бросает ValueError с именем поля при некорректном числе.
    """
    body: dict = {}
    for key, var in vars_dict.items():
        raw = str(var.get()).strip().replace(",", ".")
        if raw == "":
            continue
        if key in BOOL_FIELDS:
            body[key] = raw not in ("0", "false", "False", "нет", "no")
            continue
        try:
            body[key] = float(raw) if "." in raw else int(raw)
        except ValueError as exc:
            raise ValueError(key) from exc
    return body


def _font(size=10, weight="normal"):
    return (FONT_FAMILY, size, weight)


def _mono(size=10):
    return (MONO_FALLBACK, size)


def _log_selection(widget) -> str:
    """Текст выделения в логе; пустая строка, если выделения нет."""
    try:
        return str(widget.get("sel.first", "sel.last"))
    except tk.TclError:
        return ""


def _follow_log_end(widget) -> bool:
    """Автопрокрутка разрешена только если пользователь не выделил текст
    и не ушёл от конца лога."""
    try:
        if widget.tag_ranges("sel"):
            return False
    except tk.TclError:
        pass
    try:
        _first, last = widget.yview()
    except (tk.TclError, TypeError, ValueError):
        return True
    return last >= 0.999


class App(tk.Tk):
    def __init__(self) -> None:
        super().__init__()
        apply_theme(self)
        try:
            self.iconbitmap(default=str(ICON_PATH))
        except tk.TclError:
            pass
        self.title(f"{t('Autopilot — Конфигуратор')} {APP_VERSION}")
        self.geometry("1180x760")
        self.minsize(980, 640)
        self.configure(bg=BG)

        ui_cfg = store.load_ui()
        i18n.set_language(ui_cfg["lang"])
        self.lang_code = i18n.get_language()

        data = store.load()
        last = data.get("last", {})
        build_cfg = store.load_build()
        self.host_var = tk.StringVar(value=last.get("host", "autopilot.local"))
        self.card_dir_var = tk.StringVar(value=ui_cfg["card_dir"])
        self.status_var = tk.StringVar(value=t("Не подключено"))
        self.repo_url_var = tk.StringVar(value=build_cfg["repo_url"])
        self.branch_var = tk.StringVar(value=build_cfg["branch"])
        self.source_dir_var = tk.StringVar(value=build_cfg["source_dir"])
        self.idf_shortcut_var = tk.StringVar(value=build_cfg["idf_shortcut"])
        self.idf_status_var = tk.StringVar(value=t("IDF: не проверено"))
        self.fw_path = tk.StringVar()
        self.fw_info = tk.StringVar(value=t("Файл не выбран"))
        self.update_status_var = tk.StringVar(
            value=t("Установленная версия: {version}", version=APP_VERSION))
        self.card_images_var = tk.StringVar(value=t("Карта не выбрана"))
        self.include_secrets = tk.BooleanVar(value=False)
        self.latest_version = ""
        self.latest_url = ""
        self.require_idle = tk.BooleanVar(value=True)
        self.wait_reboot = tk.BooleanVar(value=True)
        self.verify_tls = tk.BooleanVar(value=True)
        self.progress = tk.DoubleVar(value=0.0)
        self.busy = False
        self.release_dir: Path | None = None
        self.port_var = tk.StringVar()
        self.cancel_event = threading.Event()
        self.monitor_after = None
        self.monitor_enabled = tk.BooleanVar(value=False)
        self.monitor_power = tk.StringVar(value="0")
        # Скрытый набор control-полей: используется экспортом/импортом настроек.
        self.param_vars = self._field_vars("param_vars", CONTROL_FIELDS)
        self.device_auto = tk.BooleanVar(value=False)
        self.device_after = None
        self.events_auto = tk.BooleanVar(value=True)
        self.events_after = None
        self.events_level = tk.StringVar(value="Все")
        self.events_query = tk.StringVar()
        self.events_rows: dict[str, dict] = {}
        self._lua_server = None
        self._designer_server = None
        self._designer_url = ""
        self._lua_url = ""
        self._tool_frames: dict[str, tk.Frame] = {}
        self.current_page = "quick"

        self.client = DeviceClient(self.host_var.get())
        self._pages: dict[str, tk.Frame] = {}
        self._nav_buttons: dict[str, tk.Button] = {}
        self._web_panels: dict[str, embed.WebPanel] = {}
        self._build()
        self.protocol("WM_DELETE_WINDOW", self._on_close)
        self.after(800, self._check_update)

    # ------------------------------------------------------------------
    # Icons / visuals
    # ------------------------------------------------------------------
    def _icon_path(self, name: str) -> Path:
        base = Path(sys._MEIPASS) / "tools" / "configurator" / "assets" / "icons" / "lucide" if getattr(sys, "frozen", False) else Path(__file__).resolve().parent / "assets" / "icons" / "lucide"
        return base / f"{name}.svg"

    def _set_icon(self, widget, name: str, size: int = 18, color: str = TEXT) -> None:
        if not hasattr(self, "_icons"):
            self._icons = {}
        key = (name, size, color)
        if key not in self._icons:
            path = self._icon_path(name)
            if not path.exists():
                self._icons[key] = None
            else:
                try:
                    import tksvg
                    svg = path.read_text(encoding="utf-8")
                    svg = svg.replace("currentColor", color)
                    self._icons[key] = tksvg.SvgImage(data=svg.encode("utf-8"), scaletoheight=size)
                except Exception:
                    self._icons[key] = None
        img = self._icons.get(key)
        if img is not None:
            try:
                widget.configure(image=img, compound="left")
                if not hasattr(widget, "_icon_refs"):
                    widget._icon_refs = []
                widget._icon_refs.append(img)
            except Exception:
                pass

    def _client(self) -> DeviceClient:
        self.client = DeviceClient(
            self.host_var.get().strip(),
            verify_tls=self.verify_tls.get())
        return self.client

    # ------------------------------------------------------------------
    # Layout
    # ------------------------------------------------------------------
    def _build(self) -> None:
        for child in self.winfo_children():
            child.destroy()
        self._pages = {}
        self._nav_buttons = {}
        self._web_panels = {}
        self._tool_frames = {}
        root = tk.Frame(self, bg=BG)
        root.pack(fill="both", expand=True)

        self.sidebar = tk.Frame(root, bg=SIDEBAR, width=240,
                                highlightbackground=BORDER, highlightthickness=1)
        self.sidebar.pack(side="left", fill="y")
        self.sidebar.pack_propagate(False)

        self.main = tk.Frame(root, bg=BG)
        self.main.pack(side="left", fill="both", expand=True)

        self._build_sidebar()
        self._build_topbar()
        self._build_pages()
        self.show_page("quick")
        # Одно колесо на всё окно: прокручивается только страница под
        # указателем, а не все восемь холстов сразу.
        self.bind_all("<MouseWheel>", self._wheel)

    def _build_sidebar(self) -> None:
        brand = tk.Frame(self.sidebar, bg=SIDEBAR)
        brand.pack(fill="x", padx=18, pady=(20, 14))
        try:
            self._logo = tk.PhotoImage(file=str(LOGO_PATH))
            if self._logo.width() > 40:
                self._logo = self._logo.subsample(
                    max(1, self._logo.width() // 40))
            tk.Label(brand, image=self._logo, bg=SIDEBAR).pack(side="left",
                                                               padx=(0, 10))
        except tk.TclError:
            self._logo = None
        title = tk.Frame(brand, bg=SIDEBAR)
        title.pack(side="left", fill="x", expand=True)
        tk.Label(title, text="Autopilot", bg=SIDEBAR, fg=TEXT,
                 font=_font(17, "bold")).pack(anchor="w")
        tk.Label(title, text=t("Панель управления"), bg=SIDEBAR, fg=MUTED,
                 font=_font(9)).pack(anchor="w", pady=(2, 0))

        tk.Frame(self.sidebar, bg=BORDER, height=1).pack(fill="x", padx=14, pady=(0, 10))

        nav = tk.Frame(self.sidebar, bg=SIDEBAR)
        nav.pack(fill="x", padx=10)
        items = [
            (t("Работа"), [
                ("quick", "Обзор", "layout-dashboard"),
                ("monitor", "Мониторинг", "activity"),
                ("events", "События", "scroll-text"),
            ]),
            (t("Устройство"), [
                ("device", "Устройство", "cpu"),
                ("setup", "Настройки", "settings"),
                ("firmware", "Прошивка", "upload"),
            ]),
            (t("Инструменты"), [
                ("lua", "Lua-скрипты", "code"),
                ("designer", "Экраны HMI", "monitor"),
            ]),
        ]
        for title, rows in items:
            tk.Label(nav, text=title.upper(), bg=SIDEBAR, fg=SUBTLE,
                     font=_font(8, "bold")).pack(anchor="w", padx=10, pady=(10, 4))
            for key, label, icon in rows:
                btn = tk.Button(nav, text=f"  {label}", anchor="w", relief="flat", bd=0,
                                bg=SIDEBAR, fg=MUTED, activebackground=CARD_ALT,
                                activeforeground=TEXT, font=_font(10),
                                padx=10, pady=9, cursor="hand2", compound="left",
                                command=lambda k=key: self.show_page(k))
                self._set_icon(btn, icon, size=17)
                btn._icon_name = icon
                btn.pack(fill="x", pady=1)
                btn.bind("<Enter>", lambda _e, b=btn: b.configure(bg=CARD_ALT))
                btn.bind("<Leave>", lambda _e, b=btn, k=key: b.configure(
                    bg=CARD_ALT if self.current_page == k else SIDEBAR))
                self._nav_buttons[key] = btn

        bottom = tk.Frame(self.sidebar, bg=SIDEBAR)
        bottom.pack(side="bottom", fill="x", padx=16, pady=14)
        tk.Label(bottom, text=t("USB / Wi-Fi / OTA"), bg=SIDEBAR, fg=MUTED,
                 font=_font(9)).pack(anchor="w")
        lang_row = tk.Frame(bottom, bg=SIDEBAR)
        lang_row.pack(fill="x", pady=(6, 0))
        for code, code_label in i18n.LANGUAGE_LABELS.items():
            self._lang_btn(lang_row, code, code_label).pack(side="left", padx=(0, 4))

    def _build_topbar(self) -> None:
        top = tk.Frame(self.main, bg=BG)
        top.pack(fill="x", padx=24, pady=(18, 6))
        conn = card(top)
        conn.pack(fill="x")
        inner = tk.Frame(conn, bg=CARD)
        inner.pack(fill="x", padx=16, pady=12)

        tk.Label(inner, text=t("Адрес устройства"), bg=CARD, fg=MUTED, font=_font(9)).grid(row=0, column=0, sticky="w")
        host_entry = tk.Entry(inner, textvariable=self.host_var, bg=CONTROL_BG, fg=TEXT,
                              insertbackground=TEXT, relief="flat", highlightthickness=1,
                              highlightbackground=BORDER, highlightcolor=ACCENT, font=_font(10))
        host_entry.grid(row=1, column=0, sticky="we", pady=(4, 0), ipady=6)

        actions = tk.Frame(inner, bg=CARD)
        actions.grid(row=1, column=1, padx=(12, 0), pady=(4, 0), sticky="e")
        self._btn(actions, t("Найти"), self.discover, icon="wifi").pack(side="left", padx=(0, 6))
        self._btn(actions, t("Подключить"), self.refresh_device, accent=True, icon="play").pack(side="left")

        opts = tk.Frame(inner, bg=CARD)
        opts.grid(row=2, column=0, columnspan=2, sticky="w", pady=(8, 0))
        tk.Checkbutton(opts, text=t("Проверять TLS"), variable=self.verify_tls,
                       bg=CARD, fg=MUTED, selectcolor=CONTROL_BG, activebackground=CARD,
                       activeforeground=TEXT, highlightthickness=0, font=_font(9)).pack(side="left")
        inner.columnconfigure(0, weight=3)
        inner.columnconfigure(1, weight=2)

        status_row = tk.Frame(self.main, bg=BG)
        status_row.pack(fill="x", padx=26, pady=(2, 0))
        self.status_dot = tk.Label(status_row, text="●", bg=BG, fg=MUTED, font=_font(10))
        self.status_dot.pack(side="left")
        tk.Label(status_row, textvariable=self.status_var, bg=BG, fg=MUTED,
                 font=_font(9)).pack(side="left", padx=(6, 0))

        header = tk.Frame(self.main, bg=BG)
        header.pack(fill="x", padx=24, pady=(14, 0))
        self.page_title_var = tk.StringVar(value=t("Обзор"))
        self.page_sub_var = tk.StringVar(value="")
        tk.Label(header, textvariable=self.page_title_var, bg=BG, fg=TEXT,
                 font=_font(20, "bold")).pack(anchor="w")
        tk.Label(header, textvariable=self.page_sub_var, bg=BG, fg=MUTED,
                 font=_font(10)).pack(anchor="w", pady=(2, 0))

    PAGE_META = {
        "quick": ("Обзор", "Подключение, состояние процесса и быстрые действия."),
        "monitor": ("Мониторинг", "Телеметрия и ручное управление."),
        "events": ("События", "Аварии и журнал устройства."),
        "device": ("Устройство", "Связь, процесс, безопасность и хранилище."),
        "setup": ("Настройки", "Сеть, интеграции и конфигурация."),
        "firmware": ("Прошивка", "Обновление контроллера по USB или Wi-Fi."),
        "lua": ("Lua-скрипты", "Встроенный конструктор блоков Lua."),
        "designer": ("Экраны HMI", "Конструктор экранов и аппарата HMI."),
    }

    def _build_pages(self) -> None:
        container = tk.Frame(self.main, bg=BG)
        container.pack(fill="both", expand=True, padx=24, pady=(10, 18))
        container.grid_rowconfigure(0, weight=1)
        container.grid_columnconfigure(0, weight=1)
        for name, builder in [
            ("device", self._build_device_page),
            ("quick", self._build_quick_page),
            ("monitor", self._build_monitor_page),
            ("events", self._build_events_page),
            ("setup", self._build_setup_page),
            ("firmware", self._build_firmware_page),
            ("lua", self._build_lua_page),
            ("designer", self._build_designer_page),
        ]:
            page = tk.Frame(container, bg=BG)
            page.grid(row=0, column=0, sticky="nsew")
            builder(page)
            self._pages[name] = page

    def show_page(self, name: str) -> None:
        page = self._pages.get(name)
        if not page:
            return
        self.current_page = name
        page.tkraise()
        title, subtitle = self.PAGE_META.get(name, ("", ""))
        self.page_title_var.set(t(title))
        self.page_sub_var.set(t(subtitle))
        for key, btn in self._nav_buttons.items():
            active = key == name
            color = TEXT if active else MUTED
            btn.configure(bg=CARD_ALT if active else SIDEBAR,
                          fg=color,
                          font=_font(10, "bold" if active else "normal"))
            icon = getattr(btn, "_icon_name", None)
            if icon:
                self._set_icon(btn, icon, size=17, color=color)
        for key, panel in getattr(self, "_web_panels", {}).items():
            panel.set_visible(key == name)
        if name in ("lua", "designer"):
            self._open_tool_page(name)
        if name != "events" and self.events_after:
            self.after_cancel(self.events_after)
            self.events_after = None
        if name != "device" and self.device_after:
            self.after_cancel(self.device_after)
            self.device_after = None
        if name == "quick":
            self.refresh_device(silent=True)
        if name == "monitor" and self.monitor_enabled.get():
            self.refresh_monitor()
        if name == "events" and self.events_auto.get():
            self.load_events(silent=True)
            self._schedule_events()
        if name == "device" and self.device_auto.get():
            self.refresh_device(silent=True)
            self._schedule_device()
    # ------------------------------------------------------------------
    # UI helpers
    # ------------------------------------------------------------------
    def _btn(self, parent, text, command, accent=False, kind="default", icon=None):
        styles = {
            "default": {"bg": CARD_ALT, "fg": TEXT, "abg": BUTTON_HOVER, "icon": TEXT},
            "accent": {"bg": ACCENT, "fg": ON_ACCENT, "abg": ACCENT_HOVER, "icon": ON_ACCENT},
            "danger": {"bg": DANGER_CONTAINER, "fg": ON_DANGER_CONTAINER,
                        "abg": DANGER_HOVER, "icon": ON_DANGER_CONTAINER},
        }
        style = styles["accent" if accent else kind]
        btn = tk.Button(parent, text=t(text), command=command, relief="flat", bd=0,
                        bg=style["bg"], fg=style["fg"], activebackground=style["abg"],
                        activeforeground=style["fg"], font=_font(10, "bold" if accent or kind == "accent" else "normal"),
                        padx=12, pady=7, cursor="hand2",
                        highlightthickness=1, highlightbackground=BORDER)
        if icon:
            self._set_icon(btn, icon, size=16, color=style["icon"])
        btn.bind("<Enter>", lambda _e, b=btn, c=style["abg"]: b.configure(bg=c))
        btn.bind("<Leave>", lambda _e, b=btn, c=style["bg"]: b.configure(bg=c))
        return btn

    def _lang_btn(self, parent, code: str, label: str):
        active = code == self.lang_code
        return tk.Button(parent, text=label, relief="flat", bd=0,
                         bg=ACCENT if active else CARD_ALT,
                         fg=ON_ACCENT if active else MUTED,
                         activebackground=ACCENT_HOVER, activeforeground=ON_ACCENT,
                         font=_font(9, "bold"), padx=10, pady=3, cursor="hand2",
                         command=lambda: self.set_language(code))

    def set_language(self, code: str) -> None:
        """Переключить язык интерфейса и перестроить окно."""
        if i18n.set_language(code) == self.lang_code:
            return
        self.lang_code = i18n.get_language()
        store.remember_ui(lang=self.lang_code)
        self.title(f"{t('Autopilot — Конфигуратор')} {APP_VERSION}")
        self._build()

    def _entry(self, parent, textvariable=None, show=None, width=None):
        kw = dict(bg=CONTROL_BG, fg=TEXT, insertbackground=TEXT, relief="flat",
                  highlightthickness=1, highlightbackground=BORDER,
                  highlightcolor=ACCENT, font=_font(10))
        if textvariable is not None:
            kw["textvariable"] = textvariable
        if show is not None:
            kw["show"] = show
        if width is not None:
            kw["width"] = width
        return tk.Entry(parent, **kw)

    def _card(self, parent, title, subtitle=None):
        c = card(parent)
        c.pack(fill="x", pady=(0, 12))
        inner = tk.Frame(c, bg=CARD)
        inner.pack(fill="x", padx=16, pady=14)
        tk.Label(inner, text=t(title), bg=CARD, fg=TEXT, font=_font(12, "bold")).pack(anchor="w")
        if subtitle:
            tk.Label(inner, text=t(subtitle), bg=CARD, fg=MUTED, font=_font(9),
                     wraplength=820, justify="left").pack(anchor="w", pady=(2, 0))
        body = tk.Frame(inner, bg=CARD)
        body.pack(fill="x", pady=(12, 0))
        return c, body

    def _log_text(self, parent, **kwargs):
        """Текстовое поле вывода: выделение и копирование через ПКМ/Ctrl+C."""
        widget = tk.Text(parent, **kwargs)
        menu = tk.Menu(widget, tearoff=0, bg=CARD, fg=TEXT,
                       activebackground=ACCENT, activeforeground=ON_ACCENT)
        menu.add_command(label=t("Копировать выделенное"),
                         command=lambda: self._copy_log(widget))
        menu.add_command(label=t("Копировать весь лог"),
                         command=lambda: self._copy_log(widget, all_text=True))
        menu.add_separator()
        menu.add_command(label=t("Очистить"),
                         command=lambda: widget.delete("1.0", "end"))
        widget._copy_menu = menu
        widget.bind("<Button-3>", lambda e: menu.tk_popup(e.x_root, e.y_root))
        return widget

    def _log_actions(self, parent, widget) -> None:
        row = tk.Frame(parent, bg=CARD)
        row.pack(fill="x", pady=(6, 0))
        self._btn(row, t("Копировать выделенное"),
                  lambda: self._copy_log(widget)).pack(side="left")
        self._btn(row, t("Копировать весь лог"),
                  lambda: self._copy_log(widget, all_text=True)).pack(side="left", padx=8)
        self._btn(row, t("Очистить"),
                  lambda: widget.delete("1.0", "end")).pack(side="left", padx=8)
        tk.Label(row, text=t("Ctrl+A — выделить всё, Ctrl+C — скопировать, ПКМ — меню"),
                 bg=CARD, fg=MUTED, font=_font(8)).pack(side="left", padx=(10, 0))

    def _copy_log(self, widget, all_text=False) -> None:
        text = (widget.get("1.0", "end-1c") if all_text
                else (_log_selection(widget) or widget.get("1.0", "end-1c")))
        if not text:
            return
        self.clipboard_clear()
        self.clipboard_append(text)
        self.status_var.set(t("Скопировано в буфер обмена"))

    def _append_log(self, widget, message: str) -> None:
        follow = _follow_log_end(widget)
        widget.insert("end", message + "\n")
        if follow:
            widget.see("end")

    def _scroll_page(self, parent):
        canvas = tk.Canvas(parent, bg=BG, highlightthickness=0, bd=0)
        vsb = ttk.Scrollbar(parent, orient="vertical", command=canvas.yview)
        canvas.configure(yscrollcommand=vsb.set)
        vsb.pack(side="right", fill="y")
        canvas.pack(side="left", fill="both", expand=True)
        frame = tk.Frame(canvas, bg=BG)
        win = canvas.create_window((0, 0), window=frame, anchor="nw")
        frame.bind("<Configure>", lambda _e: canvas.configure(scrollregion=canvas.bbox("all")))
        canvas.bind("<Configure>", lambda e: canvas.itemconfigure(win, width=e.width))
        return frame

    def _wheel(self, event):
        """Колесо мыши: прокрутить холст страницы под указателем."""
        widget = self.winfo_containing(event.x_root, event.y_root)
        while isinstance(widget, tk.Misc):
            if isinstance(widget, tk.Text):
                return None
            if isinstance(widget, tk.Canvas):
                first, last = widget.yview()
                if first <= 0.0 and last >= 1.0:
                    return None
                widget.yview_scroll(int(-1 * (event.delta / 120)), "units")
                return "break"
            widget = widget.master
        return None

    def _var(self, name: str, default: str = "") -> tk.StringVar:
        """Переменная, которая переживает перестроение окна."""
        var = getattr(self, name, None)
        if not isinstance(var, tk.StringVar):
            var = tk.StringVar(value=default)
            setattr(self, name, var)
        return var

    def _field_vars(self, name: str, fields) -> dict[str, tk.StringVar]:
        existing = getattr(self, name, None)
        if not isinstance(existing, dict):
            existing = {}
            setattr(self, name, existing)
        for key, _label, default in fields:
            existing.setdefault(key, tk.StringVar(value=default))
        return existing

    def _form_row(self, parent, label, var, show=None, numeric=False):
        row = tk.Frame(parent, bg=CARD)
        row.pack(fill="x", pady=3)
        tk.Label(row, text=t(label), bg=CARD, fg=MUTED, font=_font(9), width=34, anchor="w").pack(side="left")
        if numeric:
            controls = tk.Frame(row, bg=CARD)
            controls.pack(side="left", fill="x", expand=True)
            e = self._entry(controls, textvariable=var, show=show)
            e.pack(side="left", fill="x", expand=True, ipady=4)
            tk.Button(controls, text="−", command=lambda: var.set(adjust_text(var.get(), -1)),
                      width=2, relief="flat", bd=0, bg=CARD_ALT, fg=TEXT,
                      activebackground=BUTTON_HOVER, font=_font(10, "bold")).pack(side="left", padx=(4, 2))
            tk.Button(controls, text="+", command=lambda: var.set(adjust_text(var.get(), +1)),
                      width=2, relief="flat", bd=0, bg=CARD_ALT, fg=TEXT,
                      activebackground=BUTTON_HOVER, font=_font(10, "bold")).pack(side="left")
        else:
            e = self._entry(row, textvariable=var, show=show)
            e.pack(side="left", fill="x", expand=True, ipady=4)
        return e

    # ------------------------------------------------------------------
    # Pages
    # ------------------------------------------------------------------
    def _build_quick_page(self, parent) -> None:
        page = self._scroll_page(parent)
        _, overview = self._card(page, "Контроллер",
                                 "Ключевые показатели устройства в одном месте.")
        self.overview_vars = self._stat_grid(overview, [
            ("state", "Связь"), ("running", "Процесс"),
            ("stage", "Этап"), ("power", "Мощность"),
            ("cube", "Куб"), ("column", "Колонна"),
            ("safety", "Защита"), ("estop", "E-STOP"),
        ], columns=4)
        self._btn(overview, "Открыть мониторинг", lambda: self.show_page("monitor"),
                  accent=True, icon="activity").pack(anchor="e", pady=(8, 0))

        _, body = self._card(page, "Обновление прошивки",
                             "Порт, последний релиз и запись по USB.")
        row = tk.Frame(body, bg=CARD)
        row.pack(fill="x")
        tk.Label(row, text=t("Порт прошивки"), bg=CARD, fg=MUTED, font=_font(9)).pack(side="left")
        self.port_box = ttk.Combobox(row, textvariable=self.port_var, width=16, state="readonly")
        self.port_box.pack(side="left", padx=8)
        self._btn(row, "Обновить порты", self.refresh_ports, icon="refresh-cw").pack(side="left", padx=(0, 6))
        self._btn(row, "Найти плату", self.find_usb, icon="cpu").pack(side="left")
        actions = tk.Frame(body, bg=CARD)
        actions.pack(fill="x", pady=(12, 0))
        self._btn(actions, "Обновить с последнего релиза", self.quick_update, accent=True, icon="refresh-cw").pack(side="left")
        self._btn(actions, "Скачать последний релиз", self.download_release, icon="folder-open").pack(side="left", padx=8)
        self._btn(actions, "Выбрать папку прошивки", self.pick_release_folder, icon="folder-open").pack(side="left")

        _, upd_body = self._card(page, "Обновление приложения",
                                 "Проверка новой версии Autopilot.exe на GitHub.")
        tk.Label(upd_body, textvariable=self.update_status_var, bg=CARD, fg=MUTED,
                 font=_font(9), wraplength=760, justify="left").pack(anchor="w")
        upd_row = tk.Frame(upd_body, bg=CARD)
        upd_row.pack(fill="x", pady=(8, 0))
        self._btn(upd_row, "Проверить обновление", self._check_update).pack(side="left")
        self.update_btn = self._btn(upd_row, "Скачать и установить",
                                    self.install_update, accent=True)
        self.update_btn.pack(side="left", padx=8)
        self.update_btn.configure(state="disabled")

        _, log_body = self._card(page, "Лог", "Сообщения USB, скачивания и прошивки.")
        self.quick_log = self._log_text(
            log_body, height=16, wrap="word", bg=CONTROL_BG, fg=TEXT,
            insertbackground=TEXT, relief="flat", highlightthickness=1,
            highlightbackground=BORDER, font=_mono(10))
        self.quick_log.pack(fill="both", expand=True)
        self._log_actions(log_body, self.quick_log)
        self.refresh_ports(quiet=True)

    def _build_device_page(self, parent) -> None:
        page = self._scroll_page(parent)

        top = tk.Frame(page, bg=BG)
        top.pack(fill="x", pady=(0, 10))
        tk.Checkbutton(top, text=t("Автообновление (5 с)"), variable=self.device_auto,
                       command=self._toggle_device_auto, bg=BG, fg=MUTED,
                       selectcolor=CONTROL_BG, activebackground=BG,
                       activeforeground=TEXT, highlightthickness=0,
                       font=_font(9)).pack(side="left")
        self._btn(top, "Обновить", self.refresh_device, accent=True,
                  icon="refresh-cw").pack(side="left", padx=8)
        self._btn(top, "Диагностика", self._toggle_device_raw).pack(side="left")

        _, conn = self._card(page, "Подключение",
                             "Версия прошивки, время работы и свободная память.")
        self.device_vars = self._stat_grid(conn, [
            ("state", "Состояние связи"),
            ("version", "Версия"),
            ("uptime", "Время работы"),
            ("heap", "Свободная память"),
            ("host", "Адрес"),
            ("tls", "TLS"),
        ], columns=3)

        _, proc = self._card(page, "Процесс",
                             "Что происходит на аппарате прямо сейчас.")
        self.process_vars = self._stat_grid(proc, [
            ("running", "Процесс"),
            ("stage", "Этап"),
            ("power", "Мощность"),
            ("cube", "Куб"),
            ("column", "Колонна"),
        ], columns=3)

        _, safe = self._card(page, "Безопасность",
                            "Состояние safety-цепи и аварий.")
        self.safety_vars = self._stat_grid(safe, [
            ("safety", "Safety"),
            ("estop", "E-STOP"),
            ("alarms", "Аварии"),
        ], columns=3)

        _, store_card = self._card(page, "Хранилище",
                                  "Кто владеет данными и доступна ли карта.")
        self.storage_vars = self._stat_grid(store_card, [
            ("owner", "Владелец"),
            ("sd", "TF-карта"),
            ("free", "Свободно"),
            ("reason", "Причина"),
        ], columns=2)

        _, actions = self._card(page, "Управление", "Команды выполняются сразу.")
        row = tk.Frame(actions, bg=CARD)
        row.pack(fill="x")
        self._btn(row, "Старт", lambda: self._action("start"), accent=True,
                  icon="play").pack(side="left")
        self._btn(row, "Стоп", lambda: self._action("stop"), kind="danger",
                  icon="square").pack(side="left", padx=8)
        self._btn(row, "Сброс safety", lambda: self._action("safety")).pack(side="left")

        raw_card, raw_body = self._card(
            page, "Диагностика", "Сырые ответы /api/health, /api/state и /api/safety.")
        self.device_raw_card = raw_card
        self.device_info = self._log_text(
            raw_body, height=14, wrap="word", bg=CONTROL_BG, fg=TEXT,
            insertbackground=TEXT, relief="flat", highlightthickness=1,
            highlightbackground=BORDER, font=_mono(10))
        self.device_info.pack(fill="both", expand=True)
        self.device_raw_visible = False
        raw_card.pack_forget()

    def _stat_grid(self, parent, fields, columns: int = 3) -> dict[str, tk.StringVar]:
        grid = tk.Frame(parent, bg=CARD)
        grid.pack(fill="x")
        vars_map: dict[str, tk.StringVar] = {}
        for i, (key, label) in enumerate(fields):
            cell = tk.Frame(grid, bg=INPUT_BG, highlightbackground=BORDER,
                            highlightthickness=1)
            cell.grid(row=i // columns, column=i % columns, padx=4, pady=4,
                      sticky="nsew")
            tk.Label(cell, text=t(label), bg=INPUT_BG, fg=MUTED,
                     font=_font(9)).pack(anchor="w", padx=10, pady=(8, 0))
            var = tk.StringVar(value="—")
            vars_map[key] = var
            tk.Label(cell, textvariable=var, bg=INPUT_BG, fg=TEXT,
                     font=_font(13, "bold")).pack(anchor="w", padx=10, pady=(2, 8))
        for c in range(columns):
            grid.grid_columnconfigure(c, weight=1)
        return vars_map

    def _toggle_device_raw(self) -> None:
        self.device_raw_visible = not self.device_raw_visible
        if self.device_raw_visible:
            self.device_raw_card.pack(fill="x", pady=(0, 12))
        else:
            self.device_raw_card.pack_forget()

    def _toggle_device_auto(self) -> None:
        if self.device_auto.get():
            self.refresh_device()
        elif self.device_after:
            self.after_cancel(self.device_after)
            self.device_after = None

    def _schedule_device(self) -> None:
        if self.device_after:
            self.after_cancel(self.device_after)
        if not self.device_auto.get() or self.current_page != "device":
            self.device_after = None
            return
        self.device_after = self.after(5000, self._device_tick)

    def _device_tick(self) -> None:
        self.device_after = None
        if self.device_auto.get() and self.current_page == "device":
            self.refresh_device(silent=True)
            self._schedule_device()

    def _build_setup_page(self, parent) -> None:
        page = self._scroll_page(parent)
        _, api_body = self._card(page, "Устройство", "Параметры и состояние устройства.")
        api_row = tk.Frame(api_body, bg=CARD)
        api_row.pack(fill="x")
        self._btn(api_row, "Загрузить конфиг", self.load_setup, accent=True).pack(side="left")

        _, wifi_body = self._card(page, "Wi-Fi", "Сохраняет SSID/пароль в NVS устройства. Для применения обычно требуется перезагрузка.")
        self.wifi_ssid = self._var("wifi_ssid")
        self.wifi_pass = self._var("wifi_pass")
        self._form_row(wifi_body, "SSID", self.wifi_ssid)
        self._form_row(wifi_body, "Пароль (пусто = открыть)", self.wifi_pass, show="•")
        self._btn(wifi_body, "Сохранить Wi-Fi", self.save_wifi, accent=True).pack(anchor="w", pady=(8, 0))

        _, reg_body = self._card(page, "Регулятор и безопасность", "Параметры регулятора и выхода. Изменяйте пороги безопасности осознанно.")
        self.setup_vars = self._field_vars("setup_vars", REGULATOR_FIELDS)
        for key, label, _default in REGULATOR_FIELDS:
            self._form_row(reg_body, label, self.setup_vars[key])
        self._btn(reg_body, "Сохранить параметры", self.save_setup_control, accent=True).pack(anchor="w", pady=(8, 0))

        _, mqtt_body = self._card(page, "MQTT", "Настройка MQTT-интеграции.")
        self.mqtt_uri = self._var("mqtt_uri")
        self.mqtt_user = self._var("mqtt_user")
        self.mqtt_pass = self._var("mqtt_pass")
        self._form_row(mqtt_body, "URI", self.mqtt_uri)
        self._form_row(mqtt_body, "Пользователь", self.mqtt_user)
        self._form_row(mqtt_body, "Пароль", self.mqtt_pass, show="•")
        self._btn(mqtt_body, "Сохранить MQTT", self.save_mqtt, accent=True).pack(anchor="w", pady=(8, 0))

        _, tg_body = self._card(page, "Telegram", "Токен бота, chat_id и webhook secret. Значения с устройства не читаются.")
        self.tg_token = self._var("tg_token")
        self.tg_chat = self._var("tg_chat")
        self.tg_secret = self._var("tg_secret")
        self._form_row(tg_body, "Token", self.tg_token, show="•")
        self._form_row(tg_body, "Chat ID", self.tg_chat)
        self._form_row(tg_body, "Webhook secret", self.tg_secret, show="•")
        tk.Label(tg_body, text=t("Секреты с устройства не читаются: пустое поле не стирает сохранённое значение."),
                 bg=CARD, fg=MUTED, font=_font(8), wraplength=760,
                 justify="left").pack(anchor="w", pady=(6, 0))
        tg_actions = tk.Frame(tg_body, bg=CARD)
        tg_actions.pack(fill="x", pady=(8, 0))
        self._btn(tg_actions, "Сохранить Telegram", self.save_telegram, accent=True).pack(side="left")
        self._btn(tg_actions, "Тест", self.test_telegram).pack(side="left", padx=8)

        _, file_body = self._card(page, "Файл настроек",
                                  "Сохраните настройки в файл, чтобы перенести их на другую плату.")
        tk.Checkbutton(file_body, text=t("Включить секреты"), variable=self.include_secrets,
                       bg=CARD, fg=TEXT, selectcolor=CONTROL_BG, activebackground=CARD,
                       activeforeground=TEXT, highlightthickness=0,
                       font=_font(9)).pack(anchor="w")
        file_row = tk.Frame(file_body, bg=CARD)
        file_row.pack(fill="x", pady=(8, 0))
        self._btn(file_row, "Экспорт в файл", self.export_settings, accent=True).pack(side="left")
        self._btn(file_row, "Импорт из файла", self.import_settings).pack(side="left", padx=8)

        _, card_body = self._card(page, "Карта TF в компьютере",
                                  "Вставьте карту панели в компьютер и выберите её папку (например, D:\\).")
        card_row = tk.Frame(card_body, bg=CARD)
        card_row.pack(fill="x")
        self._entry(card_row, textvariable=self.card_dir_var).pack(
            side="left", fill="x", expand=True, ipady=4)
        self._btn(card_row, "Выбрать карту", self.pick_card).pack(side="left", padx=8)
        card_actions = tk.Frame(card_body, bg=CARD)
        card_actions.pack(fill="x", pady=(8, 0))
        self._btn(card_actions, "Записать настройки на карту",
                  self.write_settings_to_card, accent=True).pack(side="left")
        self._btn(card_actions, "Прочитать настройки с карты",
                  self.read_settings_from_card).pack(side="left", padx=8)
        card_actions2 = tk.Frame(card_body, bg=CARD)
        card_actions2.pack(fill="x", pady=(8, 0))
        self._btn(card_actions2, "Добавить картинки на карту",
                  self.add_images_to_card).pack(side="left")
        self._btn(card_actions2, "Показать картинки",
                  self.show_card_images).pack(side="left", padx=8)
        tk.Label(card_body, textvariable=self.card_images_var, bg=CARD, fg=MUTED,
                 font=_font(9)).pack(anchor="w", pady=(8, 0))
        self._refresh_card_images_label()

    def _build_firmware_page(self, parent) -> None:
        page = self._scroll_page(parent)
        _, body = self._card(page, "Прошивка по Wi-Fi (OTA)", "Загрузка одного файла autopilot_v2.bin в устройство.")
        row = tk.Frame(body, bg=CARD)
        row.pack(fill="x")
        self._entry(row, textvariable=self.fw_path).pack(side="left", fill="x", expand=True, ipady=4)
        self._btn(row, "Выбрать", self.pick_firmware).pack(side="left", padx=8)
        tk.Label(body, textvariable=self.fw_info, bg=CARD, fg=MUTED, font=_font(9)).pack(anchor="w", pady=(8, 0))
        opts = tk.Frame(body, bg=CARD)
        opts.pack(fill="x", pady=(8, 0))
        tk.Checkbutton(opts, text=t("Требовать остановленный процесс"), variable=self.require_idle,
                       bg=CARD, fg=TEXT, selectcolor=CONTROL_BG, activebackground=CARD,
                       activeforeground=TEXT, highlightthickness=0, font=_font(9)).pack(side="left")
        tk.Checkbutton(opts, text=t("Ждать перезагрузку"), variable=self.wait_reboot,
                       bg=CARD, fg=TEXT, selectcolor=CONTROL_BG, activebackground=CARD,
                       activeforeground=TEXT, highlightthickness=0, font=_font(9)).pack(side="left", padx=12)
        ttk.Progressbar(body, variable=self.progress, maximum=100).pack(fill="x", pady=10)
        actions = tk.Frame(body, bg=CARD)
        actions.pack(fill="x")
        self.upload_btn = self._btn(actions, "Загрузить по Wi-Fi", self.upload, accent=True)
        self.upload_btn.pack(side="left")
        self._btn(actions, "Отмена", self.cancel_upload).pack(side="left", padx=8)
        self.fw_log = self._log_text(
            body, height=12, wrap="word", bg=CONTROL_BG, fg=TEXT,
            insertbackground=TEXT, relief="flat", highlightthickness=1,
            highlightbackground=BORDER, font=_mono(10))
        self.fw_log.pack(fill="both", expand=True, pady=(10, 0))
        self._log_actions(body, self.fw_log)

    def _build_source_page(self, parent) -> None:
        page = self._scroll_page(parent)
        _, body = self._card(
            page, "Сборка из исходников GitHub",
            "Клонирование репозитория → сборка через IDF_v5.3.2_Powershell → "
            "прошивка через esptool. Прошивка запускается только после подтверждения.")
        self._form_row(body, "URL репозитория", self.repo_url_var)
        self._form_row(body, "Ветка", self.branch_var)
        self._form_row(body, "Папка исходников", self.source_dir_var)
        self._form_row(body, "Ярлык IDF (пусто = авто)", self.idf_shortcut_var)

        idf_row = tk.Frame(body, bg=CARD)
        idf_row.pack(fill="x", pady=(8, 0))
        tk.Label(idf_row, textvariable=self.idf_status_var, bg=CARD, fg=MUTED,
                 font=_font(9), wraplength=620, justify="left").pack(side="left",
                                                                     fill="x", expand=True)
        self._btn(idf_row, "Проверить IDF", self.check_idf).pack(side="left", padx=(6, 0))
        self._btn(idf_row, "Установить ESP-IDF 5.3.2", self.install_idf,
                  icon="download").pack(side="left", padx=(6, 0))
        self._btn(idf_row, "Выбрать папку", self.pick_source_dir).pack(side="left", padx=(6, 0))
        tk.Label(
            body,
            text=t("Официальный установщик Espressif. Установка версии 5.3.2 требует интернета."),
            bg=CARD, fg=MUTED, font=_font(9), wraplength=760, justify="left",
        ).pack(anchor="w", pady=(5, 0))

        port_row = tk.Frame(body, bg=CARD)
        port_row.pack(fill="x", pady=(8, 0))
        tk.Label(port_row, text=t("Порт прошивки"), bg=CARD, fg=MUTED,
                 font=_font(9)).pack(side="left")
        self.source_port_box = ttk.Combobox(port_row, textvariable=self.port_var,
                                            width=18, state="readonly")
        self.source_port_box.pack(side="left", padx=8)
        self._btn(port_row, "Обновить порты", self.refresh_ports,
                  icon="refresh-cw").pack(side="left")
        tk.Label(port_row, text=t("Авто или из списка"), bg=CARD, fg=MUTED,
                 font=_font(9)).pack(side="left", padx=(8, 0))

        actions = tk.Frame(body, bg=CARD)
        actions.pack(fill="x", pady=(12, 0))
        self._btn(actions, "Скачать репозиторий", self.clone_source,
                  icon="folder-open").pack(side="left")
        self._btn(actions, "Обновить репозиторий", self.update_source,
                  icon="refresh-cw").pack(side="left", padx=8)
        self._btn(actions, "Собрать прошивку", self.build_firmware_source,
                  accent=True, icon="zap").pack(side="left", padx=8)

        actions2 = tk.Frame(body, bg=CARD)
        actions2.pack(fill="x", pady=(8, 0))
        self._btn(actions2, "Прошить собранную", self.flash_built_firmware,
                  kind="danger", icon="upload").pack(side="left")
        self._btn(actions2, "Скачать → собрать → прошить", self.full_source_pipeline,
                  accent=True, icon="play").pack(side="left", padx=8)

        actions_hmi = tk.Frame(body, bg=CARD)
        actions_hmi.pack(fill="x", pady=(8, 0))
        self._btn(actions_hmi, "Собрать HMI-панель", self.build_hmi_source,
                  icon="monitor").pack(side="left")
        self._btn(actions_hmi, "Открыть папку HMI", self.open_hmi_folder,
                  icon="folder-open").pack(side="left", padx=8)
        tk.Label(actions_hmi,
                 text=t("firmware_hmi_project → hmi_panel.bin"),
                 bg=CARD, fg=MUTED, font=_font(9)).pack(side="left", padx=8)

        _, log_body = self._card(
            page, "Лог сборки", "Клонирование, вывод idf.py и шаги прошивки.")
        self.build_log = self._log_text(
            log_body, height=16, wrap="word", bg="#1E1E22",
            fg=TEXT, insertbackground=TEXT, relief="flat",
            highlightthickness=1, highlightbackground=BORDER,
            font=_mono(10))
        self.build_log.pack(fill="both", expand=True)
        self._log_actions(log_body, self.build_log)
        self._refresh_idf_status()
        self.refresh_ports(quiet=True)

    def _build_events_page(self, parent) -> None:
        page = tk.Frame(parent, bg=BG)
        page.pack(fill="both", expand=True)

        bar = tk.Frame(page, bg=BG)
        bar.pack(fill="x", pady=(0, 8))
        tk.Checkbutton(bar, text=t("Автообновление (5 с)"), variable=self.events_auto,
                       command=self._toggle_events_auto, bg=BG, fg=MUTED,
                       selectcolor=CONTROL_BG, activebackground=BG,
                       activeforeground=TEXT, highlightthickness=0,
                       font=_font(9)).pack(side="left")
        self._btn(bar, "Обновить", self.load_events, accent=True,
                  icon="refresh-cw").pack(side="left", padx=8)
        tk.Label(bar, text=t("Уровень"), bg=BG, fg=MUTED,
                 font=_font(9)).pack(side="left", padx=(8, 4))
        level_box = ttk.Combobox(bar, textvariable=self.events_level, width=8,
                                 state="readonly", values=("Все", "INFO", "WARN", "ERROR"))
        level_box.pack(side="left")
        level_box.bind("<<ComboboxSelected>>", lambda _e: self._render_events())
        search = self._entry(bar, textvariable=self.events_query, width=22)
        search.pack(side="left", padx=8, ipady=3)
        search.bind("<KeyRelease>", lambda _e: self._render_events())
        self._btn(bar, "Экспорт CSV", self.export_events).pack(side="left")

        wrap = tk.Frame(page, bg=CARD, highlightbackground=BORDER, highlightthickness=1)
        wrap.pack(fill="both", expand=True)
        columns = ("time", "level", "type", "msg")
        self.events_tree = ttk.Treeview(wrap, columns=columns, show="headings",
                                        selectmode="browse")
        for key, title, width in (
                ("time", t("Время"), 120), ("level", t("Уровень"), 80),
                ("type", t("Тип"), 150), ("msg", t("Сообщение"), 520)):
            self.events_tree.heading(key, text=title)
            self.events_tree.column(key, width=width, anchor="w",
                                    stretch=(key == "msg"))
        self.events_tree.tag_configure("error", foreground="#FF9B9B")
        self.events_tree.tag_configure("warn", foreground=WARNING)
        self.events_tree.tag_configure("info", foreground=TEXT)
        scroll = ttk.Scrollbar(wrap, orient="vertical", command=self.events_tree.yview)
        self.events_tree.configure(yscrollcommand=scroll.set)
        self.events_tree.pack(side="left", fill="both", expand=True)
        scroll.pack(side="right", fill="y")
        self.events_tree.bind("<Double-1>", self._show_event_details)

    def _toggle_events_auto(self) -> None:
        if self.events_auto.get():
            self.load_events()
        elif self.events_after:
            self.after_cancel(self.events_after)
            self.events_after = None

    def _schedule_events(self) -> None:
        if self.events_after:
            self.after_cancel(self.events_after)
        if not self.events_auto.get() or self.current_page != "events":
            self.events_after = None
            return
        self.events_after = self.after(5000, self._events_tick)

    def _events_tick(self) -> None:
        self.events_after = None
        if self.events_auto.get() and self.current_page == "events":
            self.load_events(silent=True)
            self._schedule_events()

    @staticmethod
    def _event_time(item: dict) -> float:
        for key in ("timestamp_ms", "ts_ms", "timestamp", "ts", "time", "at"):
            value = item.get(key)
            if value is None:
                continue
            try:
                number = float(value)
            except (TypeError, ValueError):
                continue
            if number > 1e11:
                number /= 1000.0
            return number
        return 0.0

    @staticmethod
    def _event_level(item: dict) -> str:
        raw = item.get("level", item.get("severity", item.get("type", "")))
        text = str(raw).upper()
        if any(word in text for word in ("ERROR", "CRIT", "FAULT", "ALARM")):
            return "ERROR"
        if any(word in text for word in ("WARN", "ALERT")):
            return "WARN"
        if text in ("2", "3"):
            return "ERROR"
        if text == "1":
            return "WARN"
        return "INFO"

    def _parse_events(self, data, uptime_ms: float, now: float | None = None) -> list[dict]:
        now = time.time() if now is None else now
        if isinstance(data, dict):
            events = data.get("events")
        else:
            events = data
        if not isinstance(events, list):
            events = []
        rows = []
        for item in events:
            if isinstance(item, dict):
                raw_ts = self._event_time(item)
                wall = now - max(0.0, (uptime_ms - raw_ts) / 1000.0) if uptime_ms else 0.0
                rows.append({
                    "ts": wall,
                    "level": self._event_level(item),
                    "type": str(item.get("name") or item.get("type", "")),
                    "msg": str(item.get("msg", item.get("message", item.get("text", "")))),
                })
            elif isinstance(item, str):
                rows.append({"ts": 0.0, "level": "INFO", "type": "", "msg": item})
        rows.sort(key=lambda r: r["ts"], reverse=True)
        seen = set()
        unique = []
        for row in rows:
            key = (round(row["ts"], 3), row["type"], row["msg"])
            if key in seen:
                continue
            seen.add(key)
            unique.append(row)
        return unique

    def load_events(self, silent: bool = False) -> None:
        def work():
            client = self._client()
            events = client.events(200)
            try:
                uptime_ms = float(client.health().get("uptime_s", 0)) * 1000.0
            except Exception:  # noqa: BLE001
                uptime_ms = 0.0
            return events, uptime_ms
        def done(result):
            data, uptime_ms = result
            self.events_rows = self._parse_events(data, uptime_ms)
            self._render_events()
            self._schedule_events()
        self._async(work, done, silent=silent)

    def _render_events(self) -> None:
        if not hasattr(self, "events_tree"):
            return
        level = self.events_level.get()
        query = self.events_query.get().strip().lower()
        self.events_tree.delete(*self.events_tree.get_children())
        for row in self.events_rows:
            if level != "Все" and row["level"] != level:
                continue
            if query and query not in (row["msg"] + " " + row["type"]).lower():
                continue
            when = (datetime.datetime.fromtimestamp(row["ts"]).strftime("%d.%m %H:%M:%S")
                    if row["ts"] else "—")
            tag = row["level"].lower()
            self.events_tree.insert("", "end", values=(when, row["level"], row["type"],
                                                       row["msg"]), tags=(tag,))

    def _show_event_details(self, _event=None) -> None:
        item = self.events_tree.focus()
        if not item:
            return
        values = self.events_tree.item(item, "values")
        messagebox.showinfo(t("Событие"), "\n".join(str(v) for v in values))

    def export_events(self) -> None:
        if not self.events_rows:
            return
        path = filedialog.asksaveasfilename(
            title=t("Экспорт событий"), defaultextension=".csv",
            filetypes=[("CSV", "*.csv")], initialfile="events.csv")
        if not path:
            return
        try:
            with open(path, "w", encoding="utf-8-sig", newline="") as handle:
                writer = csv.writer(handle, delimiter=";")
                writer.writerow([t("Время"), t("Уровень"), t("Тип"), t("Сообщение")])
                for row in self.events_rows:
                    when = (datetime.datetime.fromtimestamp(row["ts"]).strftime("%Y-%m-%d %H:%M:%S")
                            if row["ts"] else "")
                    writer.writerow([when, row["level"], row["type"], row["msg"]])
            self.status_var.set(t("События сохранены: {path}", path=path))
        except OSError as exc:
            messagebox.showerror("Autopilot", str(exc))

    # ------------------------------------------------------------------
    # Embedded tools: Lua and HMI designer
    # ------------------------------------------------------------------
    def _build_tool_page(self, parent, name: str, title: str, subtitle: str,
                         buttons, hint: str):
        page = tk.Frame(parent, bg=BG)
        page.pack(fill="both", expand=True)
        self._tool_frames[name] = page
        bar = tk.Frame(page, bg=BG)
        bar.pack(fill="x", pady=(0, 8))
        panel = embed.WebPanel(page, BG, on_error=lambda msg, n=name: self._tool_error(n, msg))
        self._web_panels[name] = panel
        panel.pack(fill="both", expand=True)
        for label, command, accent in buttons:
            self._btn(bar, label, command, accent=accent).pack(side="left", padx=(0, 8))
        tk.Label(bar, text=hint, bg=BG, fg=MUTED, font=_font(9)).pack(side="left", padx=8)
        return panel

    def _tool_error(self, name: str, message: str) -> None:
        frame = self._tool_frames.get(name)
        if frame is None:
            return
        for child in frame.winfo_children():
            if isinstance(child, tk.Label) and child.cget("fg") == DANGER:
                child.destroy()
        tk.Label(frame, text=t("WebView2 недоступен: {error}", error=message),
                 bg=BG, fg=DANGER, font=_font(10), wraplength=760,
                 justify="left").pack(anchor="w", pady=8)

    def _build_lua_page(self, parent) -> None:
        self.lua_panel = self._build_tool_page(
            parent, "lua", "Lua-скрипты", "Конструктор блоков",
            [("Перезагрузить", lambda: self.lua_panel.reload(), False),
             ("Открыть в браузере", lambda: self._open_browser(self._lua_url), False),
             ("Папка скриптов", self._open_scripts_folder, False)],
            t("Готовый код сохраняется кнопкой «Скачать .lua» в редакторе."))

    def _build_designer_page(self, parent) -> None:
        self.designer_panel = self._build_tool_page(
            parent, "designer", "Экраны HMI", "Конструктор экранов",
            [("Перезагрузить", lambda: self.designer_panel.reload(), False),
             ("Открыть в браузере", lambda: self._open_browser(self._designer_url), False),
             ("Импорт деталей", self.import_designer_parts, False),
             ("Папка схем", lambda: self._open_folder(embed.data_root() / "layouts"), False),
             ("Папка аппаратов",
              lambda: self._open_folder(embed.data_root() / "apparatus"), False)],
            t("Схемы и аппараты сохраняются в профиль пользователя."))

    def import_designer_parts(self) -> None:
        folder = filedialog.askdirectory(title=t("Папка с деталями (категории)"))
        if not folder:
            return
        embed.set_parts_source(folder)

        def work():
            return embed.import_parts(self._designer_url)

        def done(data):
            self.status_var.set(t("Детали импортированы: {n}",
                                  n=data.get("parts", 0)))
            self.designer_panel.reload()

        self._async(work, done)

    def _open_tool_page(self, name: str) -> None:
        try:
            if name == "lua":
                if not self._lua_url:
                    directory = embed.app_root() / "tools" / "lua_block_editor"
                    self._lua_server, self._lua_url = embed.start_static_server(directory)
                self.lua_panel.open(self._lua_url)
            elif name == "designer":
                if not self._designer_url:
                    self._designer_server, self._designer_url = embed.start_designer_server()
                self.designer_panel.open(self._designer_url)
        except Exception as exc:  # noqa: BLE001
            self._tool_error(name, str(exc))

    @staticmethod
    def _open_browser(url: str) -> None:
        if url:
            webbrowser.open(url)

    @staticmethod
    def _open_folder(path: Path) -> None:
        try:
            path.mkdir(parents=True, exist_ok=True)
            if os.name == "nt":
                os.startfile(str(path))  # type: ignore[attr-defined]
        except OSError:
            pass

    def _open_scripts_folder(self) -> None:
        folder = Path.home() / "Downloads"
        self._open_folder(folder)

    def _on_close(self) -> None:
        for server in (self._lua_server, self._designer_server):
            try:
                if server is not None:
                    server.shutdown()
                    server.server_close()
            except Exception:  # pragma: no cover - defensive
                pass
        self.destroy()

    # ------------------------------------------------------------------
    # Logging / async
    # ------------------------------------------------------------------
    def qlog(self, message: str) -> None:
        self._append_log(self.quick_log, message)

    def _qlog_async(self, message: str) -> None:
        self.after(0, lambda: self.qlog(message))

    def log(self, message: str) -> None:
        self._append_log(self.fw_log, message)

    def blog(self, message: str) -> None:
        self._append_log(self.build_log, message)

    def _blog_async(self, message: str) -> None:
        self.after(0, lambda: self.blog(message))

    def _set_port_values(self, devices: list[str]) -> None:
        self.port_box["values"] = devices
        source_box = getattr(self, "source_port_box", None)
        if source_box is not None:
            source_box["values"] = devices

    def _async(self, work, done=None, silent: bool = False) -> None:
        if self.busy:
            return
        self.busy = True
        self.status_var.set(t("Выполняется..."))
        self.status_dot.configure(fg=WARNING)
        def runner():
            try:
                result = work()
                error = None
            except Exception as exc:  # noqa: BLE001
                result, error = None, exc
            self.after(0, lambda: self._finish(result, error, done, silent))
        threading.Thread(target=runner, daemon=True).start()

    def _finish(self, result, error, done, silent: bool = False) -> None:
        self.busy = False
        if error is not None:
            self.status_var.set(t("Ошибка: {error}", error=error))
            self.status_dot.configure(fg=DANGER)
            if not silent:
                messagebox.showerror("Autopilot", str(error))
            return
        self.status_var.set(t("Готово"))
        self.status_dot.configure(fg=SUCCESS)
        if done:
            done(result)

    # ------------------------------------------------------------------
    # Discovery / device
    # ------------------------------------------------------------------
    def discover(self) -> None:
        def work():
            from tools.autopilot_cli import discover_devices
            return discover_devices()
        def done(devices):
            if not devices:
                self.status_var.set(t("Устройства не найдены"))
                self.status_dot.configure(fg=MUTED)
                return
            self.host_var.set(devices[0]["host"])
            self.status_var.set(t("Найдено: {count}", count=len(devices)))
            store.remember(devices[0]["host"])
        self._async(work, done)

    @staticmethod
    def _fmt_uptime(seconds) -> str:
        try:
            seconds = int(seconds)
        except (TypeError, ValueError):
            return "—"
        if seconds < 60:
            return "%d с" % seconds
        if seconds < 3600:
            return "%d мин" % (seconds // 60)
        return "%d ч %d мин" % (seconds // 3600, (seconds % 3600) // 60)

    @staticmethod
    def _fmt_bytes(value) -> str:
        try:
            value = int(value)
        except (TypeError, ValueError):
            return "—"
        if value >= 1024 * 1024:
            return "%.1f МБ" % (value / (1024 * 1024))
        if value >= 1024:
            return "%.0f КБ" % (value / 1024)
        return "%d Б" % value

    def refresh_device(self, silent: bool = False) -> None:
        def work():
            client = self._client()
            health, state, safety = client.health(), client.state(), client.safety()
            try:
                info = storage.parse_storage_status(client.storage_status())
            except DeviceError:
                info = None  # старая прошивка без discovery endpoint
            return health, state, safety, info
        def done(result):
            health, state, safety, info = result
            self.device_vars["state"].set(t("Подключено"))
            self.device_vars["version"].set(str(health.get("version", "?")))
            self.device_vars["uptime"].set(self._fmt_uptime(health.get("uptime_s", 0)))
            self.device_vars["heap"].set(self._fmt_bytes(health.get("free_heap", 0)))
            self.device_vars["host"].set(self.host_var.get().strip() or "—")
            self.device_vars["tls"].set(t("Да") if self.verify_tls.get() else t("Нет"))

            running = bool(state.get("running"))
            self.process_vars["running"].set(t("Запущен") if running else t("Остановлен"))
            stage = state.get("stage") or state.get("stage_name") or "—"
            self.process_vars["stage"].set(str(stage))
            self.process_vars["power"].set("%s %%" % state.get("power", 0))
            self.process_vars["cube"].set("%s °C" % state.get("cube", "—"))
            self.process_vars["column"].set("%s °C" % state.get("col", "—"))

            if hasattr(self, "overview_vars"):
                self.overview_vars["state"].set("Подключено")
                self.overview_vars["running"].set("Запущен" if running else "Остановлен")
                self.overview_vars["stage"].set(str(stage) if running else "—")
                self.overview_vars["power"].set("%s %%" % state.get("power", 0) if running else "0 %")
                self.overview_vars["cube"].set("%s °C" % state.get("cube", "—") if running else "—")
                self.overview_vars["column"].set("%s °C" % state.get("col", "—") if running else "—")

            estop = bool(safety.get("estop"))
            self.safety_vars["safety"].set(t("OK") if safety.get("safety", 1) else t("Авария"))
            self.safety_vars["estop"].set(t("Нажат") if estop else t("Отпущен"))
            alarms = safety.get("alarm_count")
            if alarms is None:
                alarms = state.get("alarm_count", 0)
            self.safety_vars["alarms"].set(str(alarms))
            if hasattr(self, "overview_vars"):
                self.overview_vars["safety"].set("Авария" if not safety.get("safety", 1) else "OK")
                self.overview_vars["estop"].set("Нажат" if estop else "Отпущен")

            if info:
                self.storage_vars["owner"].set(info["owner"])
                sd = t("Доступна") if info["bulk_available"] else t("Недоступна")
                self.storage_vars["sd"].set(sd)
                self.storage_vars["free"].set("—")
                self.storage_vars["reason"].set(info["reason"] or "—")
            else:
                for key in self.storage_vars:
                    self.storage_vars[key].set("—")

            raw = {
                "health": health,
                "state": state,
                "safety": safety,
                "storage": info,
            }
            self.device_info.delete("1.0", "end")
            self.device_info.insert("1.0", json.dumps(raw, ensure_ascii=False, indent=1))
            self.status_dot.configure(fg=SUCCESS)
            self.status_var.set(t("Подключено: {host}", host=self.host_var.get().strip()))
            store.remember(self.host_var.get())
            self._schedule_device()
        self._async(work, done, silent=silent)

    def _action(self, name: str) -> None:
        def work():
            client = self._client()
            if name == "start": return client.start()
            if name == "stop": return client.stop()
            return client.reset_safety()
        def done(result):
            self.status_var.set(str(result))
            self.refresh_device()
        self._async(work, done)

    # ------------------------------------------------------------------
    # USB / release
    # ------------------------------------------------------------------
    def refresh_ports(self, quiet: bool = False) -> None:
        try:
            ports = usb.list_ports()
        except DeviceError as exc:
            if not quiet:
                messagebox.showerror("Autopilot", str(exc))
            return
        devices = [p.device for p in ports]
        self._set_port_values(devices)
        if devices and not self.port_var.get():
            self.port_var.set(usb.guess_flash_port(ports))
        if not quiet:
            self.qlog(t("Порты найдены: {ports}",
                        ports=", ".join(devices) or t("нет")))

    def find_usb(self) -> None:
        def work():
            ports = usb.list_ports()
            found = usb.find_device(ports)
            return ports, found
        def done(result):
            ports, found = result
            self._set_port_values([p.device for p in ports])
            if found is None:
                ports_desc = ", ".join(f"{p.device} ({p.description})" for p in ports) or t("нет")
                self.qlog(t(
                    "Плата Autopilot не ответила. Найдены порты: {ports}. "
                    "Для прошивки выберите порт вручную и нажмите «Обновить с последнего релиза». "
                    "Для авто-определения нужна прошивка V1.0.1+ с USB-командой AUTOPILOT?.",
                    ports=ports_desc))
                return
            port, info = found
            self.port_var.set(usb.guess_flash_port(ports, port.device))
            store.remember(self.host_var.get().strip() or "autopilot.local")
            state = t("запущен") if info.get("running") else t("остановлен")
            self.qlog(t("Найдено на {port}: версия {version}, процесс {state}.",
                        port=port.device, version=info.get('version', '?'), state=state))
        self._async(work, done)

    def download_release(self) -> None:
        def work():
            return release.fetch_release_folder()
        def done(result):
            tag, folder = result
            self.release_dir = folder
            self.qlog(t("Скачан {tag} в папку: {folder}", tag=tag, folder=folder))
        self._async(work, done)

    def pick_release_folder(self) -> None:
        path = filedialog.askdirectory(
            title=t("Папка с прошивкой (bootloader.bin, partition-table.bin, ...)"))
        if not path:
            return
        folder = Path(path)
        try:
            usb.locate_artifacts(folder)
        except DeviceError as exc:
            messagebox.showerror("Autopilot", str(exc))
            return
        self.release_dir = folder
        self.qlog(t("Выбрана папка прошивки: {path}", path=folder))

    def quick_update(self) -> None:
        if not messagebox.askyesno(
                "Autopilot",
                t("Обновить прошивку с последнего релиза?\n\n"
                  "Процесс должен быть остановлен. Настройки и история сохранятся.")):
            return
        def work():
            ports = usb.list_ports()
            found = usb.find_device(ports)
            info = found[1] if found else None
            cdc_device = found[0].device if found else ""
            if info is not None:
                usb.check_idle(info)
            else:
                try:
                    state = self._client().state()
                    if state.get("running"):
                        raise DeviceError("Процесс запущен: остановите его перед обновлением")
                except DeviceError as exc:
                    self._qlog_async(t("Wi-Fi проверка недоступна: {error}", error=exc))

            folder = self.release_dir
            if folder is None or not folder.is_dir():
                self._qlog_async(t("Скачиваю последний релиз..."))
                _tag, folder = release.fetch_release_folder()
                self.release_dir = folder
                self._qlog_async(t("Файлы прошивки: {folder}", folder=folder))

            flash_port = self.port_var.get() or usb.guess_flash_port(ports, cdc_device)
            if flash_port and flash_port != cdc_device:
                self._qlog_async(t("Прошивка по USB через {port} (bootloader, таблица разделов, приложение, assets)...", port=flash_port))
                usb.flash_usb(flash_port, folder, info=info, log=lambda line: self._qlog_async(line))
                self._qlog_async(t("USB-прошивка завершена, плата перезагружается."))
                return "usb"

            self._qlog_async(t("USB-порт прошивки не найден: загружаю приложение по Wi-Fi. Assets при этом способе не обновляются."))
            result = self._client().upload_firmware(folder / "autopilot_v2.bin", require_idle=True)
            self._qlog_async(t("Отправлено {size} байт, SHA-256 {sha}",
                               size=result.size, sha=result.sha256))
            return "wifi"
        def done(method):
            self.qlog(t("Обновление завершено ({method}).", method=method))
            self.refresh_device()
        self._async(work, done)

    # ------------------------------------------------------------------
    # Build from source (GitHub → IDF 5.3.2 → esptool)
    # ------------------------------------------------------------------
    def _save_source_settings(self) -> None:
        store.remember_build(
            repo_url=self.repo_url_var.get().strip(),
            branch=self.branch_var.get().strip(),
            source_dir=self.source_dir_var.get().strip(),
            idf_shortcut=self.idf_shortcut_var.get().strip(),
        )

    def _source_paths(self) -> tuple[str, str, Path]:
        self._save_source_settings()
        url = source_build.validate_repo_url(self.repo_url_var.get())
        branch = source_build.validate_branch(self.branch_var.get())
        dest = source_build.validate_source_dir(self.source_dir_var.get())
        return url, branch, dest

    def _source_idf(self) -> source_build.IdfEnv:
        return source_build.find_idf(self.idf_shortcut_var.get().strip() or None)

    def _refresh_idf_status(self) -> None:
        try:
            env = self._source_idf()
            self.idf_status_var.set(t("IDF 5.3.2: {profile}", profile=env.profile))
        except DeviceError as exc:
            self.idf_status_var.set(t("IDF не найден: {error}", error=exc))

    def check_idf(self) -> None:
        try:
            env = self._source_idf()
        except DeviceError as exc:
            self.idf_status_var.set(t("IDF не найден"))
            self.blog(str(exc))
            messagebox.showerror("Autopilot", str(exc))
            return
        self.idf_status_var.set(t("IDF 5.3.2: {profile}", profile=env.profile))
        self.blog(t("IDF найден: ярлык {shortcut}, профиль {profile}",
                    shortcut=env.shortcut, profile=env.profile))

    def install_idf(self) -> None:
        """Download the official, signed Espressif installer and run its wizard."""
        if self.busy:
            messagebox.showwarning(
                "Autopilot",
                t("Сначала дождитесь завершения текущей операции."),
                parent=self,
            )
            return
        if os.name != "nt":
            messagebox.showerror(
                "Autopilot",
                t("Установка ESP-IDF через это приложение доступна только в Windows."),
                parent=self,
            )
            return

        try:
            current = self._source_idf()
        except DeviceError:
            try:
                current = source_build.find_idf()
            except DeviceError:
                current = None
        if current is not None:
            self.idf_shortcut_var.set(str(current.shortcut))
            self._save_source_settings()
            self.idf_status_var.set(t("IDF 5.3.2 уже установлен: {profile}",
                                      profile=current.profile))
            messagebox.showinfo(
                "Autopilot",
                t("ESP-IDF 5.3.2 уже найден. Переустановка не требуется."),
                parent=self,
            )
            return

        confirmed = messagebox.askyesno(
            "Autopilot",
            t(
                "Будет скачан официальный онлайн-установщик Espressif. "
                "Он установит ESP-IDF 5.3.2 и инструменты сборки. "
                "Потребуется интернет и несколько гигабайт свободного места. "
                "В мастере оставьте включённым создание ярлыка "
                "IDF_v5.3.2_Powershell. Продолжить?"
            ),
            parent=self,
        )
        if not confirmed:
            return

        self.idf_status_var.set(t("Загрузка установщика ESP-IDF 5.3.2..."))

        def work():
            try:
                installer = idf_installer.download_installer(log=self._blog_async)
                return idf_installer.run_installer(installer, log=self._blog_async)
            except Exception as exc:
                self.after(
                    0,
                    lambda error=exc: self.idf_status_var.set(
                        t("Ошибка установки ESP-IDF: {error}", error=error)
                    ),
                )
                raise

        def done(_result):
            previous_shortcut = self.idf_shortcut_var.get()
            self.idf_shortcut_var.set("")
            try:
                env = self._source_idf()
            except DeviceError as exc:
                self.idf_shortcut_var.set(previous_shortcut)
                self.idf_status_var.set(t("ESP-IDF 5.3.2 пока не найден"))
                self.blog(t("Мастер завершился, но окружение не найдено: {error}",
                            error=exc))
                messagebox.showwarning(
                    "Autopilot",
                    t(
                        "Мастер установки завершился, но конфигуратор не нашёл "
                        "ярлык IDF_v5.3.2_Powershell и профиль PowerShell. "
                        "Проверьте, что в мастере выбран ESP-IDF v5.3.2 и создание "
                        "ярлыка PowerShell, затем нажмите «Проверить IDF»."
                    ),
                    parent=self,
                )
                return

            self.idf_shortcut_var.set(str(env.shortcut))
            self._save_source_settings()
            self.idf_status_var.set(t("IDF 5.3.2: {profile}", profile=env.profile))
            self.blog(t("ESP-IDF 5.3.2 установлен: {profile}", profile=env.profile))
            messagebox.showinfo(
                "Autopilot",
                t("ESP-IDF 5.3.2 установлен и готов к сборке прошивки."),
                parent=self,
            )

        self._async(work, done)

    def pick_source_dir(self) -> None:
        path = filedialog.askdirectory(title=t("Папка для исходников autopilot_v2"))
        if not path:
            return
        self.source_dir_var.set(path)
        self._save_source_settings()
        self.blog(t("Папка исходников: {path}", path=path))

    def _selected_flash_port(self) -> str:
        port = self.port_var.get().strip()
        if not port:
            messagebox.showwarning(
                "Autopilot", t("Выберите COM-порт (кнопка «Обновить порты»)"),
                parent=self)
            return ""
        return port

    def _device_state_for_flash(self) -> dict | None:
        ports = usb.list_ports()
        found = usb.find_device(ports)
        info = found[1] if found else None
        usb.check_idle(info)
        return info

    def clone_source(self) -> None:
        try:
            url, branch, dest = self._source_paths()
        except DeviceError as exc:
            messagebox.showerror("Autopilot", str(exc), parent=self)
            return

        def work():
            self._blog_async(t("Скачиваю {url}, ветка {branch} ...",
                               url=url, branch=branch))
            root = source_build.prepare_source(url, branch, dest, self._blog_async)
            self._blog_async(t("Исходники готовы: {root}", root=root))
            return root

        def done(root):
            self.blog(t("Папка исходников: {path}", path=root))

        self._async(work, done)

    def update_source(self) -> None:
        try:
            _url, branch, dest = self._source_paths()
        except DeviceError as exc:
            messagebox.showerror("Autopilot", str(exc), parent=self)
            return

        def work():
            self._blog_async(t("Обновляю репозиторий до origin/{branch} ...", branch=branch))
            root = source_build.update_repo(dest, branch, self._blog_async)
            self._blog_async(t("Репозиторий обновлён: {root}", root=root))
            return root

        self._async(work, lambda root: self.blog(t("Обновлено: {root}", root=root)))

    def build_firmware_source(self) -> None:
        try:
            _url, branch, dest = self._source_paths()
            env = self._source_idf()
        except DeviceError as exc:
            messagebox.showerror("Autopilot", str(exc), parent=self)
            return
        if not (dest / "CMakeLists.txt").is_file():
            messagebox.showwarning(
                "Autopilot",
                t("Сначала скачайте репозиторий кнопкой «Скачать репозиторий»"),
                parent=self)
            return

        def work():
            self._blog_async(t("Сборка в {dest} через {profile} ...",
                               dest=dest, profile=env.profile))
            build_dir = source_build.build_source(dest, env.profile, self._blog_async)
            self._blog_async(t("Готово: {path}", path=build_dir))
            return build_dir

        def done(build_dir):
            self.blog(t("Прошивка собрана: {dir}", dir=build_dir))
            self.refresh_ports(quiet=True)

        self._async(work, done)

    def build_hmi_source(self) -> None:
        try:
            _url, _branch, dest = self._source_paths()
            env = self._source_idf()
        except DeviceError as exc:
            messagebox.showerror("Autopilot", str(exc), parent=self)
            return
        if not (dest / source_build.HMI_PROJECT / "CMakeLists.txt").is_file():
            messagebox.showwarning(
                "Autopilot",
                t("Сначала скачайте исходники (кнопка «Скачать исходники»)"),
                parent=self)
            return

        def work():
            self._blog_async(t("Сборка HMI-панели из {dest} через {profile} ...",
                               dest=dest, profile=env.profile))
            build_dir = source_build.build_hmi_source(dest, env.profile,
                                                      self._blog_async)
            return build_dir

        def done(build_dir):
            self.blog(t("HMI-панель собрана: {dir}", dir=build_dir))
            panel = build_dir / source_build.HMI_BIN
            if panel.is_file():
                self.blog(t("Файл: {path} ({size} КБ)", path=panel,
                            size=panel.stat().st_size // 1024))

        self._async(work, done)

    def open_hmi_folder(self) -> None:
        try:
            _url, _branch, dest = self._source_paths()
        except DeviceError as exc:
            messagebox.showerror("Autopilot", str(exc), parent=self)
            return
        build_dir = source_build.hmi_build_dir(dest)
        if not build_dir.is_dir():
            messagebox.showwarning(
                "Autopilot", t("HMI ещё не собрана: {path}", path=build_dir),
                parent=self)
            return
        try:
            if os.name == "nt":
                os.startfile(str(build_dir))  # type: ignore[attr-defined]
            else:
                self.blog(str(build_dir))
        except OSError as exc:
            messagebox.showerror("Autopilot", str(exc), parent=self)

    def flash_built_firmware(self) -> None:
        try:
            _url, _branch, dest = self._source_paths()
            port = self._selected_flash_port()
            if not port:
                return
            info = self._device_state_for_flash()
            build_dir = dest / "build"
            files = usb.locate_artifacts(build_dir)
            usb.check_sizes(files)
            preview = "\n".join(source_build.flash_args_preview(port, build_dir))
        except DeviceError as exc:
            messagebox.showerror("Autopilot", str(exc), parent=self)
            return

        if not messagebox.askyesno(
                "Autopilot",
                t("Прошить собранную прошивку?\n\n{preview}\n\nЗагрузчик, "
                  "таблица разделов, приложение и веб-интерфейс будут "
                  "перезаписаны. Процесс должен быть остановлен.",
                  preview=preview),
                parent=self):
            return

        def work():
            self._blog_async(t("Прошивка через {port} ...", port=port))
            usb.flash_usb(port, build_dir, info=info, log=self._blog_async)
            return build_dir

        def done(_build_dir):
            self.blog(t("Прошивка завершена, плата перезагружается."))
            self.refresh_device()

        self._async(work, done)

    def full_source_pipeline(self) -> None:
        try:
            url, branch, dest = self._source_paths()
            env = self._source_idf()
            port = self._selected_flash_port()
            if not port:
                return
            info = self._device_state_for_flash()
            preview = source_build.pipeline_preview(
                url, branch, dest, env.profile, port)
        except DeviceError as exc:
            messagebox.showerror("Autopilot", str(exc), parent=self)
            return

        if not messagebox.askyesno(
                "Autopilot",
                t("Скачать репозиторий, собрать прошивку и прошить плату?\n\n{preview}\n\nПроцесс на плате должен быть остановлен.",
                  preview=preview),
                parent=self):
            return

        def work():
            self._blog_async(t("Шаг 1/3: скачивание исходников ..."))
            source_build.prepare_source(url, branch, dest, self._blog_async)
            self._blog_async(t("Шаг 2/3: сборка прошивки ..."))
            build_dir = source_build.build_source(dest, env.profile, self._blog_async)
            self._blog_async(t("Шаг 3/3: прошивка через {port} ...", port=port))
            usb.flash_usb(port, build_dir, info=info, log=self._blog_async)
            return build_dir

        def done(build_dir):
            self.blog(t("Готово: исходники {dest}, прошивка {dir}.",
                        dest=dest, dir=build_dir))
            self.refresh_device()

        self._async(work, done)

    # ------------------------------------------------------------------
    # Firmware OTA
    # ------------------------------------------------------------------
    def pick_firmware(self) -> None:
        path = filedialog.askopenfilename(
            title=t("Выбрать прошивку"),
            filetypes=[("Firmware", "*.bin"), (t("Все файлы"), "*.*")])
        if not path:
            return
        self.fw_path.set(path)
        size = os.path.getsize(path)
        digest = file_sha256(Path(path))
        self.fw_info.set(t("{size} байт, SHA-256 {sha}", size=size, sha=digest))

    def upload(self) -> None:
        path = self.fw_path.get()
        if not path:
            messagebox.showwarning("Autopilot", t("Выберите .bin файл"))
            return
        self.cancel_event.clear()
        self.progress.set(0.0)
        def work():
            client = self._client()
            old_version = str(client.health().get("version", ""))
            self.after(0, lambda: self.log(
                t("Текущая версия: {version}", version=old_version)))
            def progress(sent, total):
                percent = 100.0 * sent / total if total else 0
                self.after(0, lambda: self.progress.set(percent))
            result = client.upload_firmware(path, progress, self.cancel_event, require_idle=self.require_idle.get())
            self.after(0, lambda: self.log(t("Отправлено {size} байт, SHA-256 {sha}",
                                             size=result.size, sha=result.sha256)))
            if self.wait_reboot.get():
                self.after(0, lambda: self.log(t("Ожидание перезагрузки...")))
                health = client.wait_for_reboot(old_version)
                self.after(0, lambda: self.log(
                    t("Устройство вернулось: {version}",
                      version=health.get('version'))))
            return result
        def done(_result):
            self.progress.set(100.0)
            self.refresh_device()
        self._async(work, done)

    def cancel_upload(self) -> None:
        self.cancel_event.set()
        self.log(t("Запрошена отмена"))

    # ------------------------------------------------------------------
    # Settings filling
    # ------------------------------------------------------------------
    def _fill_vars(self, mapping: dict, vars_dict: dict[str, tk.StringVar]) -> None:
        for key, value in mapping.items():
            if value is not None and key in vars_dict:
                vars_dict[key].set(str(value))

    # ------------------------------------------------------------------
    # Setup tab
    # ------------------------------------------------------------------
    def load_setup(self) -> None:
        def work():
            c = self._client()
            # prefer /api/config, fallback to /api/control
            try:
                cfg = c.config()
            except DeviceError:
                cfg = c.control()
            return cfg
        def done(cfg):
            # Устройство не отдаёт Wi-Fi, MQTT и Telegram, но отдаёт все
            # control- и regulator-поля: заполняем обе страницы.
            self._fill_vars(cfg, self.setup_vars)
            self._fill_vars(cfg, self.param_vars)
            self.status_var.set(t("Конфигурация загружена"))
        self._async(work, done)

    def save_setup_control(self) -> None:
        try:
            body = parse_field_values(self.setup_vars)
        except ValueError as exc:
            messagebox.showerror("Autopilot", t("Некорректное значение: {key}", key=exc))
            return
        def work():
            return self._client().save_control(body)
        def done(result):
            self.status_var.set(t("Параметры сохранены: {result}", result=result))
        self._async(work, done)

    def save_wifi(self) -> None:
        ssid = self.wifi_ssid.get().strip()
        if not ssid:
            messagebox.showwarning("Autopilot", t("SSID обязателен"))
            return
        pwd = self.wifi_pass.get()
        def work():
            return self._client().wifi(ssid, pwd)
        def done(_result):
            self.status_var.set(t("Wi-Fi сохранён (может потребоваться перезагрузка)"))
        self._async(work, done)

    def save_mqtt(self) -> None:
        uri = self.mqtt_uri.get().strip()
        user = self.mqtt_user.get().strip()
        password = self.mqtt_pass.get()
        if not (uri or user or password):
            messagebox.showwarning("Autopilot", t("Пусто: сохранять нечего"))
            return
        if not password and not messagebox.askyesno(
                "Autopilot", t("Пароль пустой. Стереть сохранённый пароль MQTT?")):
            return
        def work():
            return self._client().mqtt(uri, user, password)
        def done(_result):
            self.status_var.set(t("MQTT сохранён"))
        self._async(work, done)

    def save_telegram(self) -> None:
        token = self.tg_token.get().strip()
        chat = self.tg_chat.get().strip()
        secret = self.tg_secret.get().strip()
        if not (token or chat or secret):
            messagebox.showwarning("Autopilot", t("Пусто: сохранять нечего"))
            return
        if not token and not messagebox.askyesno(
                "Autopilot", t("Токен пустой. Стереть сохранённый токен бота?")):
            return
        def work():
            return self._client().telegram(token, chat, secret)
        def done(_result):
            self.status_var.set(t("Telegram сохранён"))
        self._async(work, done)

    def test_telegram(self) -> None:
        def work():
            return self._client().telegram_test()
        def done(result):
            self.status_var.set(t("Telegram test: {result}", result=result))
        self._async(work, done)

    # ------------------------------------------------------------------
    # Settings file / TF card
    # ------------------------------------------------------------------
    def _settings_payload(self, include_secrets: bool) -> dict:
        control = {}
        for source in (self.param_vars, self.setup_vars):
            for key, var in source.items():
                raw = str(var.get()).strip().replace(",", ".")
                if raw == "":
                    continue
                if key in BOOL_FIELDS:
                    control[key] = raw not in ("0", "false", "False", "нет", "no")
                    continue
                try:
                    control[key] = float(raw) if "." in raw else int(raw)
                except ValueError:
                    control[key] = raw
        wifi = {"ssid": self.wifi_ssid.get().strip(),
                "pass": self.wifi_pass.get()}
        mqtt = {"uri": self.mqtt_uri.get().strip(),
                "user": self.mqtt_user.get().strip(),
                "pass": self.mqtt_pass.get()}
        telegram = {"token": self.tg_token.get().strip(),
                    "chat_id": self.tg_chat.get().strip(),
                    "webhook_secret": self.tg_secret.get().strip()}
        return settings_file.build_settings(
            self.host_var.get().strip(), control, wifi, mqtt, telegram,
            include_secrets)

    def _apply_settings(self, data: dict) -> None:
        """Заполнить форму из файла настроек. Пустые секреты не стираются."""
        control = data.get("control", {})
        self._fill_vars(control, self.param_vars)
        self._fill_vars(control, self.setup_vars)
        wifi = data.get("wifi", {})
        if wifi.get("ssid"):
            self.wifi_ssid.set(str(wifi["ssid"]))
        if wifi.get("pass"):
            self.wifi_pass.set(str(wifi["pass"]))
        for key, var in (("uri", self.mqtt_uri), ("user", self.mqtt_user),
                         ("pass", self.mqtt_pass)):
            value = data.get("mqtt", {}).get(key)
            if value:
                var.set(str(value))
        for key, var in (("token", self.tg_token), ("chat_id", self.tg_chat),
                         ("webhook_secret", self.tg_secret)):
            value = data.get("telegram", {}).get(key)
            if value:
                var.set(str(value))
        if data.get("host"):
            self.host_var.set(str(data["host"]))

    def export_settings(self) -> None:
        path = filedialog.asksaveasfilename(
            title=t("Экспорт в файл"), defaultextension=".json",
            initialfile="autopilot-settings.json",
            filetypes=[("JSON", "*.json"), (t("Все файлы"), "*.*")])
        if not path:
            return
        include_secrets = self.include_secrets.get()
        try:
            saved = settings_file.write_settings_file(
                path, self._settings_payload(include_secrets))
        except (OSError, settings_file.SettingsError) as exc:
            messagebox.showerror("Autopilot", str(exc))
            return
        self.status_var.set(t("Настройки сохранены: {path}", path=saved))
        if include_secrets:
            messagebox.showinfo(
                "Autopilot",
                t("Настройки с секретами: файл содержит пароли. Храните его в тайне."))

    def import_settings(self) -> None:
        path = filedialog.askopenfilename(
            title=t("Импорт из файла"),
            filetypes=[("JSON", "*.json"), (t("Все файлы"), "*.*")])
        if not path:
            return
        try:
            data = settings_file.read_settings_file(path)
        except settings_file.SettingsError as exc:
            messagebox.showerror("Autopilot", str(exc))
            return
        self._apply_settings(data)
        self.status_var.set(t("Настройки загружены из файла"))

    def pick_card(self) -> None:
        folder = filedialog.askdirectory(title=t("Выберите папку карты"))
        if not folder:
            return
        try:
            settings_file.card_root(folder)
        except settings_file.SettingsError as exc:
            messagebox.showerror("Autopilot", str(exc))
            return
        self.card_dir_var.set(folder)
        store.remember_ui(card_dir=folder)
        self._refresh_card_images_label()

    def _card_dir(self) -> str:
        folder = self.card_dir_var.get().strip()
        if not folder:
            messagebox.showwarning("Autopilot", t("Выберите папку карты"))
        return folder

    def write_settings_to_card(self) -> None:
        folder = self._card_dir()
        if not folder:
            return
        if not messagebox.askyesno(
                "Autopilot", t("Записать файл настроек на карту панели?")):
            return
        try:
            target = settings_file.write_card(
                folder, self._settings_payload(False))
        except (OSError, settings_file.SettingsError) as exc:
            messagebox.showerror("Autopilot", str(exc))
            return
        self.status_var.set(
            t("Настройки записаны на карту: {path}", path=target))

    def read_settings_from_card(self) -> None:
        folder = self._card_dir()
        if not folder:
            return
        try:
            data = settings_file.read_card(folder)
        except (OSError, settings_file.SettingsError) as exc:
            messagebox.showerror("Autopilot", str(exc))
            return
        self._apply_settings(data)
        self._refresh_card_images_label()
        self.status_var.set(t("Настройки прочитаны с карты"))

    def add_images_to_card(self) -> None:
        folder = self._card_dir()
        if not folder:
            return
        files = filedialog.askopenfilenames(
            title=t("Добавить картинки на карту"),
            filetypes=[("PNG/BMP/GIF", "*.png *.bmp *.gif"),
                       (t("Все файлы"), "*.*")])
        if not files:
            return
        try:
            copied = settings_file.copy_images(folder, files)
        except (OSError, settings_file.SettingsError) as exc:
            messagebox.showerror("Autopilot", str(exc))
            return
        self._refresh_card_images_label()
        self.status_var.set(t("Скопировано картинок: {count}", count=len(copied)))

    def show_card_images(self) -> None:
        folder = self._card_dir()
        if not folder:
            return
        try:
            images = settings_file.list_card_images(folder)
        except OSError:
            images = []
        if not images:
            messagebox.showinfo("Autopilot", t("На карте нет картинок"))
            return
        self.show_preview(images[0])

    def _refresh_card_images_label(self) -> None:
        folder = self.card_dir_var.get().strip()
        if not folder:
            self.card_images_var.set(t("Карта не выбрана"))
            return
        try:
            images = settings_file.list_card_images(folder)
        except OSError:
            images = []
        self.card_images_var.set(
            t("Картинки: {count}", count=len(images)) + f" · {folder}")

    def show_preview(self, path) -> None:
        """Предпросмотр картинки в размере экрана панели 800x480."""
        try:
            image = tk.PhotoImage(file=str(path))
        except tk.TclError:
            messagebox.showerror(
                "Autopilot",
                t("Не удалось открыть картинку. Нужны PNG, BMP или GIF: {name}",
                  name=Path(path).name))
            return
        factor = max(1, -(-image.width() // 800), -(-image.height() // 480))
        if factor > 1:
            image = image.subsample(factor, factor)
        win = tk.Toplevel(self)
        win.title(t("Предпросмотр экрана 800x480"))
        canvas = tk.Canvas(win, width=800, height=480, bg="#000000",
                           highlightthickness=1, highlightbackground=BORDER)
        canvas.pack()
        canvas.create_image(400, 240, image=image)
        canvas.image = image
        tk.Label(win, text=Path(path).name, bg=BG, fg=MUTED,
                 font=_font(9)).pack(pady=6)

    # ------------------------------------------------------------------
    # Application update
    # ------------------------------------------------------------------
    def _check_update(self) -> None:
        self.update_status_var.set(t("Проверяю обновление..."))
        def runner():
            try:
                data = appupdate.latest_app_release()
                tag, _name, url = appupdate.pick_app_asset(data)
                error = None
            except Exception as exc:  # noqa: BLE001
                tag, url, error = "", "", exc
            self.after(0, lambda: self._update_checked(tag, url, error))
        threading.Thread(target=runner, daemon=True).start()

    def _update_checked(self, tag: str, url: str, error) -> None:
        if error is not None:
            self.update_status_var.set(
                t("Не удалось проверить обновление: {error}", error=error))
            return
        if appupdate.is_newer(tag, APP_VERSION):
            self.latest_version, self.latest_url = tag, url
            self.update_status_var.set(
                t("Доступна версия {version}", version=tag))
            if hasattr(self, "update_btn"):
                self.update_btn.configure(state="normal")
            return
        self.latest_version, self.latest_url = "", ""
        self.update_status_var.set(
            t("Обновлений нет: версия {version}", version=APP_VERSION))
        if hasattr(self, "update_btn"):
            self.update_btn.configure(state="disabled")

    def install_update(self) -> None:
        if not self.latest_url:
            return
        self.update_status_var.set(t("Скачиваю обновление..."))
        version, url = self.latest_version, self.latest_url
        def work():
            target = appupdate.updates_dir(store.CONFIG_DIR) / f"Autopilot-{version}.exe"
            return appupdate.download_update(url, target)
        def done(result):
            path = Path(result)
            if sys.platform == "win32" and getattr(sys, "frozen", False):
                if messagebox.askyesno(
                        "Autopilot",
                        t("Обновление скачано. Приложение закроется и установит новую версию.")):
                    appupdate.apply_update(path)
                    self.destroy()
                return
            self.update_status_var.set(t("Обновление скачано: {path}", path=path))
            messagebox.showinfo("Autopilot",
                                t("Обновление скачано: {path}", path=path))
        self._async(work, done)

    # ------------------------------------------------------------------
    # Monitor
    # ------------------------------------------------------------------
    def _build_monitor_page(self, parent) -> None:
        page = self._scroll_page(parent)
        _, body = self._card(page, "Мониторинг", "Телеметрия и управление устройством по HTTP API (аналогично web/PWA).")
        top = tk.Frame(body, bg=CARD)
        top.pack(fill="x")
        tk.Checkbutton(top, text=t("Автообновление (2 с)"), variable=self.monitor_enabled,
                       command=self._toggle_monitor, bg=CARD, fg=TEXT, selectcolor=INPUT_BG,
                       activebackground=CARD, activeforeground=TEXT, highlightthickness=0,
                       font=_font(9)).pack(side="left")
        self._btn(top, "Обновить", self.refresh_monitor).pack(side="left", padx=8)
        self.monitor_status = tk.Label(top, text=t("Нет данных"), bg=CARD, fg=MUTED, font=_font(9))
        self.monitor_status.pack(side="left", padx=8)

        grid = tk.Frame(body, bg=CARD)
        grid.pack(fill="x", pady=(12, 0))
        self.monitor_vars = {}
        fields = [
            ("running", "Состояние"), ("stage", "Этап"), ("ts", "Пар, °C"), ("tc", "Колонна, °C"),
            ("tw", "Вода, °C"), ("p", "Мощность, %"), ("flow", "Поток, мл/мин"), ("abv", "Крепость, %"),
        ]
        for i, (key, label) in enumerate(fields):
            cell = tk.Frame(grid, bg=INPUT_BG, highlightbackground=BORDER, highlightthickness=1)
            cell.grid(row=i // 4, column=i % 4, padx=4, pady=4, sticky="nsew")
            tk.Label(cell, text=t(label), bg=INPUT_BG, fg=MUTED, font=_font(9)).pack(anchor="w", padx=10, pady=(8, 0))
            var = tk.StringVar(value="—")
            self.monitor_vars[key] = var
            tk.Label(cell, textvariable=var, bg=INPUT_BG, fg=TEXT, font=_font(14, "bold")).pack(anchor="w", padx=10, pady=(2, 8))
        for c in range(4):
            grid.grid_columnconfigure(c, weight=1)

        _, ctrl = self._card(page, "Управление", "Команды отправляются через REST API.")
        controls = tk.Frame(ctrl, bg=CARD)
        controls.pack(fill="x")
        self._btn(controls, "Старт", lambda: self._monitor_action("start"), accent=True, icon="play").pack(side="left")
        self._btn(controls, "Стоп", lambda: self._monitor_action("stop"), kind="danger", icon="square").pack(side="left", padx=8)
        self._btn(controls, "Сброс safety", lambda: self._monitor_action("safety")).pack(side="left")
        power_row = tk.Frame(ctrl, bg=CARD)
        power_row.pack(fill="x", pady=(12, 0))
        tk.Label(power_row, text=t("Мощность, %"), bg=CARD, fg=MUTED, font=_font(9)).pack(side="left")
        tk.Entry(power_row, textvariable=self.monitor_power, width=8, bg=INPUT_BG, fg=TEXT,
                 insertbackground=TEXT, relief="flat", highlightthickness=1,
                 highlightbackground=BORDER, font=_font(10)).pack(side="left", padx=8, ipady=4)
        self._btn(power_row, "Установить", self._monitor_set_power).pack(side="left")

        _, raw = self._card(page, "Сырые данные /api/state", "Для диагностики и проверки полей.")
        self.monitor_raw = self._log_text(
            raw, height=14, wrap="word", bg=INPUT_BG, fg=TEXT,
            insertbackground=TEXT, relief="flat", highlightthickness=1,
            highlightbackground=BORDER, font=_mono(10))
        self.monitor_raw.pack(fill="both", expand=True)

    def _toggle_monitor(self) -> None:
        if self.monitor_enabled.get():
            self.refresh_monitor()
        elif self.monitor_after:
            self.after_cancel(self.monitor_after)
            self.monitor_after = None

    def refresh_monitor(self) -> None:
        if getattr(self, "_monitor_polling", False):
            return
        self._monitor_polling = True
        def runner():
            try:
                result = self._client().state()
                err = None
            except Exception as exc:
                result, err = None, exc
            def done():
                self._monitor_polling = False
                if err:
                    if hasattr(self, "monitor_status"):
                        self.monitor_status.configure(text=f"Ошибка: {err}", fg=DANGER)
                elif result is not None:
                    self._apply_monitor(result)
                if self.monitor_enabled.get():
                    self.monitor_after = self.after(2000, self.refresh_monitor)
            self.after(0, done)
        threading.Thread(target=runner, daemon=True).start()

    def _apply_monitor(self, data: dict) -> None:
        if not hasattr(self, "monitor_vars"):
            return
        mapping = {
            "running": "RUN" if data.get("running") else "STOP",
            "stage": str(data.get("stage", "—")),
            "ts": self._fmt_num(data.get("ts")),
            "tc": self._fmt_num(data.get("tc")),
            "tw": self._fmt_num(data.get("tw")),
            "p": self._fmt_num(data.get("p") if data.get("p") is not None else data.get("power")),
            "flow": self._fmt_num(data.get("flow") if data.get("flow") is not None else data.get("flow_mlmin")),
            "abv": self._fmt_num(data.get("abv")),
        }
        for k, v in mapping.items():
            if k in self.monitor_vars:
                self.monitor_vars[k].set(v)
        self.monitor_status.configure(text=t("Обновлено"), fg=SUCCESS)
        if hasattr(self, "monitor_raw"):
            import json
            self.monitor_raw.delete("1.0", "end")
            self.monitor_raw.insert("1.0", json.dumps(data, ensure_ascii=False, indent=2))

    @staticmethod
    def _fmt_num(value) -> str:
        if value is None:
            return "—"
        try:
            f = float(value)
            if abs(f - round(f)) < 0.01 and abs(f) < 10000:
                return str(int(round(f)))
            return f"{f:.2f}"
        except Exception:
            return str(value)

    def _monitor_action(self, name: str) -> None:
        def work():
            client = self._client()
            if name == "start":
                return client.start()
            if name == "stop":
                return client.stop()
            if name == "safety":
                return client.reset_safety()
            raise DeviceError(f"unknown action: {name}")
        def done(result):
            self.monitor_status.configure(text=f"OK: {name}", fg=SUCCESS)
            self.refresh_monitor()
        self._async(work, done)

    def _monitor_set_power(self) -> None:
        raw = self.monitor_power.get().strip()
        def work():
            return self._client().power(raw)
        def done(result):
            self.monitor_status.configure(text=f"Мощность: {raw}", fg=SUCCESS)
            self.refresh_monitor()
        self._async(work, done)

def run(argv: list[str] | None = None) -> int:
    import argparse
    parser = argparse.ArgumentParser(description="Autopilot — Configurator")
    parser.add_argument("--host", default="", help="адрес устройства")
    parser.add_argument("--lang", default="", choices=("", "ru", "en"),
                        help="язык интерфейса")
    args = parser.parse_args(argv)
    if args.lang:
        store.remember_ui(lang=args.lang)
    app = App()
    if args.host:
        app.host_var.set(args.host)
        app.refresh_device()
    app.mainloop()
    return 0

