"""Tkinter-интерфейс конфигуратора Automatika."""

from __future__ import annotations

import os
import sys
import threading
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

from . import (appupdate, i18n, release, settings_file, source_build, storage,
               store, usb)
from .i18n import t
from .version import APP_VERSION
from .param_step import adjust_text
from .core import DeviceClient, DeviceError, file_sha256
from .theme import (ACCENT, ACCENT_HOVER, BG, BORDER, BUTTON_HOVER, CARD, CARD_ALT, CONTROL_BG,
                    DANGER, DANGER_CONTAINER, DANGER_HOVER, FONT_FAMILY, INPUT_BG, MONO_FALLBACK,
                    MUTED, ON_ACCENT, ON_DANGER_CONTAINER, SIDEBAR, SIDEBAR_ACTIVE, SUCCESS, TEXT,
                    WARNING, apply_theme, card)

ICON_PATH = (Path(sys._MEIPASS) / "tools" if getattr(sys, "frozen", False)
             else Path(__file__).resolve().parent.parent) / "automatika.ico"

# Один список полей на всё приложение: страница «Параметры» правит их,
# страница «Первичная настройка» — только регулятор. Дублей нет.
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
        self.title(f"{t('Automatika — Конфигуратор')} {APP_VERSION}")
        self.geometry("1180x760")
        self.minsize(980, 640)
        self.configure(bg=BG)

        ui_cfg = store.load_ui()
        i18n.set_language(ui_cfg["lang"])
        self.lang_code = i18n.get_language()

        data = store.load()
        last = data.get("last", {})
        build_cfg = store.load_build()
        self.host_var = tk.StringVar(value=last.get("host", "automatika.local"))
        self.key_var = tk.StringVar(value=last.get("api_key", ""))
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

        self.client = DeviceClient(self.host_var.get(), self.key_var.get())
        self._pages: dict[str, tk.Frame] = {}
        self._nav_buttons: dict[str, tk.Button] = {}
        self._build()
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
            self.host_var.get().strip(), self.key_var.get().strip(),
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
        brand.pack(fill="x", padx=16, pady=(20, 16))
        tk.Label(brand, text="Automatika", bg=SIDEBAR, fg=TEXT,
                 font=_font(16, "bold")).pack(anchor="w")
        tk.Label(brand, text=t("Конфигуратор устройства"), bg=SIDEBAR, fg=MUTED,
                 font=_font(9)).pack(anchor="w", pady=(2, 0))

        tk.Frame(self.sidebar, bg=BORDER, height=1).pack(fill="x", padx=12, pady=(0, 12))

        nav = tk.Frame(self.sidebar, bg=SIDEBAR)
        nav.pack(fill="x", padx=10)
        items = [
            ("quick", "Быстрый старт", "zap"),
            ("monitor", "Мониторинг", "monitor"),
            ("device", "Устройство", "cpu"),
            ("setup", "Первичная настройка", "settings"),
            ("firmware", "Прошивка", "upload"),
            ("source", "Сборка из исходников", "zap"),
            ("params", "Параметры", "sliders-horizontal"),
            ("events", "События", "scroll-text"),
        ]
        for key, label, icon in items:
            btn = tk.Button(nav, text=f"  {t(label)}", anchor="w", relief="flat", bd=0,
                            bg=SIDEBAR, fg=MUTED, activebackground=SIDEBAR_ACTIVE,
                            activeforeground=TEXT, font=_font(10),
                            padx=12, pady=10, cursor="hand2", compound="left",
                            command=lambda k=key: self.show_page(k))
            self._set_icon(btn, icon, size=18)
            btn._icon_name = icon
            btn.pack(fill="x", pady=2)
            self._nav_buttons[key] = btn

        bottom = tk.Frame(self.sidebar, bg=SIDEBAR)
        bottom.pack(side="bottom", fill="x", padx=16, pady=16)
        tk.Label(bottom, text="USB / Wi-Fi / OTA", bg=SIDEBAR, fg=MUTED,
                 font=_font(9)).pack(anchor="w")

    def _build_topbar(self) -> None:
        top = tk.Frame(self.main, bg=BG)
        top.pack(fill="x", padx=24, pady=(20, 8))
        conn = card(top)
        conn.pack(fill="x")
        inner = tk.Frame(conn, bg=CARD)
        inner.pack(fill="x", padx=16, pady=14)

        tk.Label(inner, text=t("Устройство"), bg=CARD, fg=MUTED, font=_font(9)).grid(row=0, column=0, sticky="w")
        tk.Label(inner, text=t("API-ключ"), bg=CARD, fg=MUTED, font=_font(9)).grid(row=0, column=1, sticky="w", padx=(12, 0))

        host_entry = tk.Entry(inner, textvariable=self.host_var, bg=CONTROL_BG, fg=TEXT,
                              insertbackground=TEXT, relief="flat", highlightthickness=1,
                              highlightbackground=BORDER, highlightcolor=ACCENT, font=_font(10))
        host_entry.grid(row=1, column=0, sticky="we", pady=(4, 0), ipady=6)
        key_entry = tk.Entry(inner, textvariable=self.key_var, show="•", bg=CONTROL_BG, fg=TEXT,
                             insertbackground=TEXT, relief="flat", highlightthickness=1,
                             highlightbackground=BORDER, highlightcolor=ACCENT, font=_font(10))
        key_entry.grid(row=1, column=1, sticky="we", padx=(12, 0), pady=(4, 0), ipady=6)

        actions = tk.Frame(inner, bg=CARD)
        actions.grid(row=1, column=2, padx=(12, 0), pady=(4, 0), sticky="e")
        self._btn(actions, t("Найти"), self.discover, icon="wifi").pack(side="left", padx=(0, 6))
        self._btn(actions, t("Подключить"), self.refresh_device, accent=True, icon="play").pack(side="left")

        opts = tk.Frame(inner, bg=CARD)
        opts.grid(row=2, column=0, columnspan=3, sticky="w", pady=(10, 0))
        tk.Checkbutton(opts, text=t("Проверять TLS"), variable=self.verify_tls,
                       bg=CARD, fg=MUTED, selectcolor=CONTROL_BG, activebackground=CARD,
                       activeforeground=TEXT, highlightthickness=0, font=_font(9)).pack(side="left")
        tk.Label(opts, text=t("Язык"), bg=CARD, fg=MUTED,
                 font=_font(9)).pack(side="left", padx=(18, 6))
        for code, code_label in i18n.LANGUAGE_LABELS.items():
            self._lang_btn(opts, code, code_label).pack(side="left", padx=(0, 4))
        inner.columnconfigure(0, weight=3)
        inner.columnconfigure(1, weight=2)

        status_row = tk.Frame(self.main, bg=BG)
        status_row.pack(fill="x", padx=24, pady=(0, 8))
        self.status_dot = tk.Label(status_row, text="●", bg=BG, fg=MUTED, font=_font(10))
        self.status_dot.pack(side="left")
        tk.Label(status_row, textvariable=self.status_var, bg=BG, fg=MUTED,
                 font=_font(9)).pack(side="left", padx=(6, 0))

    def _build_pages(self) -> None:
        container = tk.Frame(self.main, bg=BG)
        container.pack(fill="both", expand=True, padx=24, pady=(0, 20))
        container.grid_rowconfigure(0, weight=1)
        container.grid_columnconfigure(0, weight=1)
        for name, builder in [
            ("quick", self._build_quick_page),
            ("monitor", self._build_monitor_page),
            ("device", self._build_device_page),
            ("setup", self._build_setup_page),
            ("firmware", self._build_firmware_page),
            ("source", self._build_source_page),
            ("params", self._build_params_page),
            ("events", self._build_events_page),
        ]:
            page = tk.Frame(container, bg=BG)
            page.grid(row=0, column=0, sticky="nsew")
            builder(page)
            self._pages[name] = page

    def show_page(self, name: str) -> None:
        page = self._pages.get(name)
        if not page:
            return
        page.tkraise()
        for key, btn in self._nav_buttons.items():
            active = key == name
            color = TEXT if active else MUTED
            btn.configure(bg=CARD_ALT if active else SIDEBAR,
                          fg=color,
                          font=_font(10, "bold" if active else "normal"))
            icon = getattr(btn, "_icon_name", None)
            if icon:
                self._set_icon(btn, icon, size=18, color=color)
        if name == "monitor" and self.monitor_enabled.get():
            self.refresh_monitor()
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
        self.title(f"{t('Automatika — Конфигуратор')} {APP_VERSION}")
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
        _, body = self._card(page, "Быстрый старт", "Подключение по USB, скачивание релиза и обновление прошивки.")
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
                                 "Проверка новой версии Automatika.exe на GitHub.")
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
        _, body = self._card(page, "Состояние устройства", "Данные /api/health, /api/state, /api/safety и capability-контракт /api/storage/status.")
        self.device_info = self._log_text(
            body, height=14, wrap="word", bg=CONTROL_BG, fg=TEXT,
            insertbackground=TEXT, relief="flat", highlightthickness=1,
            highlightbackground=BORDER, font=_mono(10))
        self.device_info.pack(fill="both", expand=True)
        actions = tk.Frame(body, bg=CARD)
        actions.pack(fill="x", pady=(12, 0))
        self._btn(actions, "Старт", lambda: self._action("start"), accent=True, icon="play").pack(side="left")
        self._btn(actions, "Стоп", lambda: self._action("stop"), kind="danger", icon="square").pack(side="left", padx=8)
        self._btn(actions, "Сброс safety", lambda: self._action("safety")).pack(side="left")
        self._btn(actions, "Обновить", self.refresh_device, accent=True).pack(side="left", padx=8)

    def _build_setup_page(self, parent) -> None:
        page = self._scroll_page(parent)
        _, api_body = self._card(page, "Устройство и API", "API-ключ нужен для защищённых операций. Генерация/очистка выполняется на устройстве.")
        api_row = tk.Frame(api_body, bg=CARD)
        api_row.pack(fill="x")
        self._btn(api_row, "Сгенерировать API-ключ", self.generate_api_key, accent=True).pack(side="left")
        self._btn(api_row, "Очистить API-ключ", self.clear_api_key).pack(side="left", padx=8)
        self._btn(api_row, "Загрузить конфиг", self.load_setup).pack(side="left")

        _, wifi_body = self._card(page, "Wi-Fi", "Сохраняет SSID/пароль в NVS устройства. Для применения обычно требуется перезагрузка.")
        self.wifi_ssid = self._var("wifi_ssid")
        self.wifi_pass = self._var("wifi_pass")
        self._form_row(wifi_body, "SSID", self.wifi_ssid)
        self._form_row(wifi_body, "Пароль (пусто = открыть)", self.wifi_pass, show="•")
        self._btn(wifi_body, "Сохранить Wi-Fi", self.save_wifi, accent=True).pack(anchor="w", pady=(8, 0))

        _, ctrl_body = self._card(page, "Управление", "Параметры процесса задаются на странице «Параметры». Здесь только регулятор и пороги безопасности.")
        self._btn(ctrl_body, "Открыть «Параметры»",
                  lambda: self.show_page("params")).pack(anchor="w")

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
        _, body = self._card(page, "Прошивка по Wi-Fi (OTA)", "Загрузка одного файла automatika_v2.bin в устройство.")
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
        self._btn(idf_row, "Выбрать папку", self.pick_source_dir).pack(side="left", padx=(6, 0))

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

    def _build_params_page(self, parent) -> None:
        page = self._scroll_page(parent)
        _, body = self._card(page, "Параметры управления", "Быстрый доступ к основным параметрам управления.")
        self.param_vars = self._field_vars("param_vars", CONTROL_FIELDS)
        for key, label, _default in CONTROL_FIELDS:
            self._form_row(body, label, self.param_vars[key], numeric=True)
        actions = tk.Frame(body, bg=CARD)
        actions.pack(fill="x", pady=(10, 0))
        self._btn(actions, "Загрузить", self.load_params).pack(side="left")
        self._btn(actions, "Сохранить", self.save_params, accent=True).pack(side="left", padx=8)

    def _build_events_page(self, parent) -> None:
        page = self._scroll_page(parent)
        _, body = self._card(page, "Журнал событий", "Последние события устройства.")
        self.events_text = self._log_text(
            body, height=22, wrap="none", bg=CONTROL_BG, fg=TEXT,
            insertbackground=TEXT, relief="flat", highlightthickness=1,
            highlightbackground=BORDER, font=_mono(10))
        self.events_text.pack(fill="both", expand=True)
        self._btn(body, "Обновить", self.load_events, accent=True).pack(anchor="w", pady=(10, 0))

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

    def _async(self, work, done=None) -> None:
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
            self.after(0, lambda: self._finish(result, error, done))
        threading.Thread(target=runner, daemon=True).start()

    def _finish(self, result, error, done) -> None:
        self.busy = False
        if error is not None:
            self.status_var.set(t("Ошибка: {error}", error=error))
            self.status_dot.configure(fg=DANGER)
            messagebox.showerror("Automatika", str(error))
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
            from tools.automatika_cli import discover_devices
            return discover_devices()
        def done(devices):
            if not devices:
                self.status_var.set(t("Устройства не найдены"))
                self.status_dot.configure(fg=MUTED)
                return
            self.host_var.set(devices[0]["host"])
            self.status_var.set(t("Найдено: {count}", count=len(devices)))
            store.remember(devices[0]["host"], self.key_var.get())
        self._async(work, done)

    def refresh_device(self) -> None:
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
            self.device_info.delete("1.0", "end")
            text = (
                t("Хост: {host}", host=self.host_var.get()) + "\n"
                + t("Версия: {version}", version=health.get('version', '?')) + "\n"
                + t("Uptime: {uptime} с", uptime=health.get('uptime_s', 0)) + "\n"
                + t("Heap: {heap} байт", heap=health.get('free_heap', 0)) + "\n"
                + t("Процесс: запущен" if state.get('running') else "Процесс: остановлен") + "\n"
                + t("Мощность: {power} %", power=state.get('power', 0)) + "\n"
                + t("Куб: {cube} °C, Колонна: {col} °C",
                    cube=state.get('cube', '—'), col=state.get('col', '—')) + "\n"
                + t("Safety: {safety}, E-STOP: {estop}",
                    safety=safety.get('safety', 0), estop=safety.get('estop', 0)) + "\n"
                + storage.storage_summary(info) + "\n"
            )
            if info and not info["bulk_available"]:
                text += t("Причина: {reason}",
                          reason=info['reason'] or t("не указана")) + "\n"
            self.device_info.insert("1.0", text)
            store.remember(self.host_var.get(), self.key_var.get())
        self._async(work, done)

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
                messagebox.showerror("Automatika", str(exc))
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
                    "Плата Automatika не ответила. Найдены порты: {ports}. "
                    "Для прошивки выберите порт вручную и нажмите «Обновить с последнего релиза». "
                    "Для авто-определения нужна прошивка V1.0.1+ с USB-командой AUTOMATIKA?.",
                    ports=ports_desc))
                return
            port, info = found
            self.port_var.set(usb.guess_flash_port(ports, port.device))
            key = str(info.get("api_key", ""))
            if key:
                self.key_var.set(key)
                store.remember(self.host_var.get().strip() or "automatika.local", key)
            state = t("запущен") if info.get("running") else t("остановлен")
            self.qlog(t("Найдено на {port}: версия {version}, процесс {state}, API-ключ {key}.",
                        port=port.device, version=info.get('version', '?'), state=state,
                        key=t("получен") if key else t("не получен")))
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
            messagebox.showerror("Automatika", str(exc))
            return
        self.release_dir = folder
        self.qlog(t("Выбрана папка прошивки: {path}", path=folder))

    def quick_update(self) -> None:
        if not messagebox.askyesno(
                "Automatika",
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
                key = str(info.get("api_key", ""))
                if key:
                    self.after(0, lambda: self.key_var.set(key))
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
            result = self._client().upload_firmware(folder / "automatika_v2.bin", require_idle=True)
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
            messagebox.showerror("Automatika", str(exc))
            return
        self.idf_status_var.set(t("IDF 5.3.2: {profile}", profile=env.profile))
        self.blog(t("IDF найден: ярлык {shortcut}, профиль {profile}",
                    shortcut=env.shortcut, profile=env.profile))

    def pick_source_dir(self) -> None:
        path = filedialog.askdirectory(title=t("Папка для исходников automatika_v2"))
        if not path:
            return
        self.source_dir_var.set(path)
        self._save_source_settings()
        self.blog(t("Папка исходников: {path}", path=path))

    def _selected_flash_port(self) -> str:
        port = self.port_var.get().strip()
        if not port:
            messagebox.showwarning(
                "Automatika", t("Выберите COM-порт (кнопка «Обновить порты»)"),
                parent=self)
            return ""
        return port

    def _device_state_for_flash(self) -> dict | None:
        ports = usb.list_ports()
        found = usb.find_device(ports)
        info = found[1] if found else None
        usb.check_idle(info)
        if info is not None:
            key = str(info.get("api_key", ""))
            if key:
                self.after(0, lambda: self.key_var.set(key))
        return info

    def clone_source(self) -> None:
        try:
            url, branch, dest = self._source_paths()
        except DeviceError as exc:
            messagebox.showerror("Automatika", str(exc), parent=self)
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
            messagebox.showerror("Automatika", str(exc), parent=self)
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
            messagebox.showerror("Automatika", str(exc), parent=self)
            return
        if not (dest / "CMakeLists.txt").is_file():
            messagebox.showwarning(
                "Automatika",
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
            messagebox.showerror("Automatika", str(exc), parent=self)
            return
        if not (dest / source_build.HMI_PROJECT / "CMakeLists.txt").is_file():
            messagebox.showwarning(
                "Automatika",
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
            messagebox.showerror("Automatika", str(exc), parent=self)
            return
        build_dir = source_build.hmi_build_dir(dest)
        if not build_dir.is_dir():
            messagebox.showwarning(
                "Automatika", t("HMI ещё не собрана: {path}", path=build_dir),
                parent=self)
            return
        try:
            if os.name == "nt":
                os.startfile(str(build_dir))  # type: ignore[attr-defined]
            else:
                self.blog(str(build_dir))
        except OSError as exc:
            messagebox.showerror("Automatika", str(exc), parent=self)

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
            messagebox.showerror("Automatika", str(exc), parent=self)
            return

        if not messagebox.askyesno(
                "Automatika",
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
            messagebox.showerror("Automatika", str(exc), parent=self)
            return

        if not messagebox.askyesno(
                "Automatika",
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
            messagebox.showwarning("Automatika", t("Выберите .bin файл"))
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
    # Params
    # ------------------------------------------------------------------
    def _fill_vars(self, mapping: dict, vars_dict: dict[str, tk.StringVar]) -> None:
        for key, value in mapping.items():
            if value is not None and key in vars_dict:
                vars_dict[key].set(str(value))

    def load_params(self) -> None:
        def work():
            return self._client().config()
        def done(cfg):
            self._fill_vars(cfg, self.param_vars)
            self.status_var.set(t("Конфигурация загружена"))
        self._async(work, done)

    def save_params(self) -> None:
        try:
            body = parse_field_values(self.param_vars)
        except ValueError as exc:
            messagebox.showerror("Automatika", t("Некорректное значение: {key}", key=exc))
            return
        def work():
            return self._client().save_control(body)
        def done(result):
            self.status_var.set(t("Сохранено: {result}", result=result))
        self._async(work, done)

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
            messagebox.showerror("Automatika", t("Некорректное значение: {key}", key=exc))
            return
        def work():
            return self._client().save_control(body)
        def done(result):
            self.status_var.set(t("Параметры сохранены: {result}", result=result))
        self._async(work, done)

    def generate_api_key(self) -> None:
        def work():
            return self._client().generate_api_key()
        def done(result):
            key = result.get("api_key", "")
            if key:
                self.key_var.set(key)
                store.remember(self.host_var.get().strip() or "automatika.local", key)
            self.status_var.set(t("API-ключ сгенерирован"))
        self._async(work, done)

    def clear_api_key(self) -> None:
        if not messagebox.askyesno("Automatika", t("Очистить API-ключ на устройстве?")):
            return
        def work():
            return self._client().clear_api_key()
        def done(_result):
            self.key_var.set("")
            self.status_var.set(t("API-ключ очищен"))
        self._async(work, done)

    def save_wifi(self) -> None:
        ssid = self.wifi_ssid.get().strip()
        if not ssid:
            messagebox.showwarning("Automatika", t("SSID обязателен"))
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
            messagebox.showwarning("Automatika", t("Пусто: сохранять нечего"))
            return
        if not password and not messagebox.askyesno(
                "Automatika", t("Пароль пустой. Стереть сохранённый пароль MQTT?")):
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
            messagebox.showwarning("Automatika", t("Пусто: сохранять нечего"))
            return
        if not token and not messagebox.askyesno(
                "Automatika", t("Токен пустой. Стереть сохранённый токен бота?")):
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
            initialfile="automatika-settings.json",
            filetypes=[("JSON", "*.json"), (t("Все файлы"), "*.*")])
        if not path:
            return
        include_secrets = self.include_secrets.get()
        try:
            saved = settings_file.write_settings_file(
                path, self._settings_payload(include_secrets))
        except (OSError, settings_file.SettingsError) as exc:
            messagebox.showerror("Automatika", str(exc))
            return
        self.status_var.set(t("Настройки сохранены: {path}", path=saved))
        if include_secrets:
            messagebox.showinfo(
                "Automatika",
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
            messagebox.showerror("Automatika", str(exc))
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
            messagebox.showerror("Automatika", str(exc))
            return
        self.card_dir_var.set(folder)
        store.remember_ui(card_dir=folder)
        self._refresh_card_images_label()

    def _card_dir(self) -> str:
        folder = self.card_dir_var.get().strip()
        if not folder:
            messagebox.showwarning("Automatika", t("Выберите папку карты"))
        return folder

    def write_settings_to_card(self) -> None:
        folder = self._card_dir()
        if not folder:
            return
        if not messagebox.askyesno(
                "Automatika", t("Записать файл настроек на карту панели?")):
            return
        try:
            target = settings_file.write_card(
                folder, self._settings_payload(False))
        except (OSError, settings_file.SettingsError) as exc:
            messagebox.showerror("Automatika", str(exc))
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
            messagebox.showerror("Automatika", str(exc))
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
            messagebox.showerror("Automatika", str(exc))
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
            messagebox.showinfo("Automatika", t("На карте нет картинок"))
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
                "Automatika",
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
            target = appupdate.updates_dir(store.CONFIG_DIR) / f"Automatika-{version}.exe"
            return appupdate.download_update(url, target)
        def done(result):
            path = Path(result)
            if sys.platform == "win32" and getattr(sys, "frozen", False):
                if messagebox.askyesno(
                        "Automatika",
                        t("Обновление скачано. Приложение закроется и установит новую версию.")):
                    appupdate.apply_update(path)
                    self.destroy()
                return
            self.update_status_var.set(t("Обновление скачано: {path}", path=path))
            messagebox.showinfo("Automatika",
                                t("Обновление скачано: {path}", path=path))
        self._async(work, done)

    # ------------------------------------------------------------------
    # Events
    # ------------------------------------------------------------------
    def load_events(self) -> None:
        def work():
            return self._client().events(100)
        def done(data):
            self.events_text.delete("1.0", "end")
            events = data.get("events", data if isinstance(data, list) else [])
            for item in events:
                if isinstance(item, dict):
                    self.events_text.insert("end", f"{item.get('timestamp_ms', '')} {item.get('type', '')} {item.get('msg', '')}\n")
                else:
                    self.events_text.insert("end", f"{item}\n")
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

        _, ctrl = self._card(page, "Управление", "Команды отправляются через REST API с X-API-Key.")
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
    parser = argparse.ArgumentParser(description="Automatika — Configurator")
    parser.add_argument("--host", default="", help="адрес устройства")
    parser.add_argument("--api-key", default="", help="значение X-API-Key")
    parser.add_argument("--lang", default="", choices=("", "ru", "en"),
                        help="язык интерфейса")
    args = parser.parse_args(argv)
    if args.lang:
        store.remember_ui(lang=args.lang)
    app = App()
    if args.api_key:
        app.key_var.set(args.api_key)
        store.remember(args.host or app.host_var.get(), args.api_key)
    if args.host:
        app.host_var.set(args.host)
        app.refresh_device()
    app.mainloop()
    return 0

