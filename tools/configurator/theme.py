"""Единая тема конфигуратора, выровненная с design/tokens.json."""

from __future__ import annotations

import os
import sys
import tkinter as tk
from tkinter import ttk

# --- Design tokens (generated from design/tokens.json) ---
from .generated_theme_tokens import (  # noqa: F401
    ACCENT,
    ACCENT_DISABLED,
    ACCENT_HOVER,
    ACCENT_PRESSED,
    ACCENT_SOFT,
    BG,
    BG_ELEVATED,
    BORDER,
    BORDER_STRONG,
    BUTTON_DISABLED,
    BUTTON_HOVER,
    CARD,
    CARD_ALT,
    CONTROL_BG,
    DANGER,
    DANGER_BORDER,
    DANGER_CONTAINER,
    DANGER_HOVER,
    DANGER_PRESSED,
    FOCUS,
    FONT_FALLBACK,
    FONT_FAMILY,
    INPUT_BG,
    MONO_FALLBACK,
    MONO_FAMILY,
    MUTED,
    ON_ACCENT,
    ON_DANGER_CONTAINER,
    RADIUS_LG,
    RADIUS_MD,
    RADIUS_SM,
    SIDEBAR,
    SIDEBAR_ACTIVE,
    SPACE_4,
    SPACE_8,
    SPACE_12,
    SPACE_16,
    SPACE_20,
    SPACE_24,
    SUBTLE,
    SUCCESS,
    SURFACE_HOVER,
    TEXT,
    WARNING,
)


def load_inter_font() -> None:
    """Best-effort load bundled Inter fonts on Windows."""
    if sys.platform != "win32":
        return
    try:
        import ctypes

        FR_PRIVATE = 0x10
        gdi32 = ctypes.windll.gdi32
        base = os.path.join(os.path.dirname(__file__), "assets", "fonts")
        for name in ("Inter-Regular.ttf", "Inter-Medium.ttf",
                     "Inter-SemiBold.ttf", "Inter-Bold.ttf"):
            path = os.path.join(base, name)
            if os.path.exists(path):
                gdi32.AddFontResourceExW(path, FR_PRIVATE, 0)
    except Exception:
        pass


def apply_theme(root: tk.Misc) -> None:
    """Настроить общие цвета ttk-виджетов: поля, список, прогресс, прокрутка.

    Кнопки, метки и рамки в приложении — обычные tk-виджеты со своими
    цветами, поэтому ttk-стили для них не нужны.
    """
    load_inter_font()
    style = ttk.Style(root)
    try:
        style.theme_use("clam")
    except tk.TclError:
        pass

    root.configure(background=BG)

    style.configure(".", background=BG, foreground=TEXT,
                    fieldbackground=INPUT_BG, troughcolor=CARD,
                    bordercolor=BORDER, lightcolor=BORDER, darkcolor=BORDER,
                    focuscolor=FOCUS, selectbackground=ACCENT,
                    selectforeground=TEXT, insertcolor=TEXT)

    style.configure("TEntry", fieldbackground=INPUT_BG, foreground=TEXT,
                    insertcolor=TEXT, bordercolor=BORDER, padding=8)
    style.map("TEntry", bordercolor=[("focus", FOCUS)],
              lightcolor=[("focus", FOCUS)])

    style.configure("TCombobox", fieldbackground=INPUT_BG,
                    background=INPUT_BG, foreground=TEXT, arrowcolor=MUTED,
                    bordercolor=BORDER, padding=8)
    style.map("TCombobox",
              fieldbackground=[("readonly", INPUT_BG)],
              foreground=[("readonly", TEXT)],
              bordercolor=[("focus", FOCUS)])

    style.configure("TProgressbar", background=ACCENT, troughcolor=CARD,
                    bordercolor=BORDER, lightcolor=ACCENT, darkcolor=ACCENT)

    style.configure("Treeview", background=INPUT_BG, fieldbackground=INPUT_BG,
                    foreground=TEXT, bordercolor=BORDER, borderwidth=0,
                    rowheight=26)
    style.map("Treeview",
              background=[("selected", ACCENT)],
              foreground=[("selected", ON_ACCENT)])
    style.configure("Treeview.Heading", background=CARD_ALT, foreground=MUTED,
                    relief="flat", bordercolor=BORDER, padding=6)
    style.map("Treeview.Heading",
              background=[("active", SURFACE_HOVER)],
              foreground=[("active", TEXT)])

    style.configure("Vertical.TScrollbar", background=CARD_ALT,
                    troughcolor=BG, bordercolor=BG, arrowcolor=MUTED, width=10)
    style.map("Vertical.TScrollbar", background=[("active", BORDER_STRONG)])


def card(parent, **kwargs):
    return tk.Frame(parent, bg=CARD, highlightbackground=BORDER,
                    highlightthickness=1, bd=0, **kwargs)
