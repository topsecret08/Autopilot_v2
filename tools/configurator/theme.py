"""Единая тема конфигуратора, выровненная с design/tokens.json."""

from __future__ import annotations

import os
import sys
import tkinter as tk
from tkinter import ttk

# --- Design tokens (dark) ---
BG = "#121820"
BG_ELEVATED = "#18222D"
SIDEBAR = "#18222D"
CARD = "#1A242B"
CARD_ALT = "#212D36"
SURFACE_HOVER = "#283642"
BORDER = "#35424A"
BORDER_STRONG = "#4A5A66"
TEXT = "#F2F5F7"
MUTED = "#AAB5BC"
SUBTLE = "#7E8C96"
ACCENT = "#2F8CFF"
ACCENT_HOVER = "#1E7AE6"
ACCENT_PRESSED = "#1668C7"
ACCENT_SOFT = "#1D3550"
DANGER = "#E05252"
SUCCESS = "#2ECC71"
WARNING = "#F5A524"
FOCUS = "#7AB8FF"
INPUT_BG = "#151E27"

FONT_FAMILY = "Inter"
FONT_FALLBACK = "Segoe UI"
MONO_FAMILY = "JetBrains Mono"
MONO_FALLBACK = "Consolas"

RADIUS_SM = 8
RADIUS_MD = 12
RADIUS_LG = 16
SPACE_4, SPACE_8, SPACE_12, SPACE_16, SPACE_20, SPACE_24 = 4, 8, 12, 16, 20, 24


def _font(size=10, weight="normal"):
    return (FONT_FAMILY, size, weight)


def _mono(size=10):
    return (MONO_FAMILY, size, "normal")


def load_inter_font() -> None:
    """Best-effort load bundled Inter fonts on Windows."""
    if sys.platform != "win32":
        return
    try:
        import ctypes

        FR_PRIVATE = 0x10
        gdi32 = ctypes.windll.gdi32
        base = os.path.join(os.path.dirname(__file__), "assets", "fonts")
        for name in ("Inter-Regular.ttf", "Inter-Medium.ttf", "Inter-SemiBold.ttf", "Inter-Bold.ttf"):
            path = os.path.join(base, name)
            if os.path.exists(path):
                gdi32.AddFontResourceExW(path, FR_PRIVATE, 0)
    except Exception:
        pass


def apply_theme(root: tk.Misc) -> None:
    load_inter_font()
    style = ttk.Style(root)
    try:
        style.theme_use("clam")
    except tk.TclError:
        pass

    root.configure(background=BG)
    base = _font(10)
    small = _font(9)
    heading = _font(11, "bold")
    title = _font(13, "bold")

    style.configure(".",
                    background=BG,
                    foreground=TEXT,
                    fieldbackground=INPUT_BG,
                    troughcolor=CARD,
                    bordercolor=BORDER,
                    lightcolor=BORDER,
                    darkcolor=BORDER,
                    focuscolor=FOCUS,
                    selectbackground=ACCENT,
                    selectforeground=TEXT,
                    insertcolor=TEXT,
                    font=base)

    for name, bg in ("TFrame", BG), ("Sidebar.TFrame", SIDEBAR), ("Card.TFrame", CARD):
        style.configure(name, background=bg)

    style.configure("TLabel", background=BG, foreground=TEXT, font=base)
    style.configure("Sidebar.TLabel", background=SIDEBAR, foreground=TEXT, font=base)
    style.configure("Muted.TLabel", background=BG, foreground=MUTED, font=small)
    style.configure("Subtle.TLabel", background=BG, foreground=SUBTLE, font=small)
    style.configure("Card.TLabel", background=CARD, foreground=TEXT, font=base)
    style.configure("CardMuted.TLabel", background=CARD, foreground=MUTED, font=small)
    style.configure("Heading.TLabel", background=BG, foreground=TEXT, font=heading)
    style.configure("Title.TLabel", background=BG, foreground=TEXT, font=title)
    style.configure("CardHeading.TLabel", background=CARD, foreground=TEXT, font=heading)

    style.configure("TButton", background=CARD_ALT, foreground=TEXT, bordercolor=BORDER,
                    padding=(12, 8), relief="flat", font=base)
    style.map("TButton",
              background=[("active", SURFACE_HOVER), ("pressed", "#314250"), ("disabled", "#1B252E")],
              foreground=[("disabled", SUBTLE)],
              bordercolor=[("focus", FOCUS), ("active", BORDER_STRONG)])

    style.configure("Accent.TButton", background=ACCENT, foreground="#FFFFFF", bordercolor=ACCENT,
                    padding=(12, 8), relief="flat", font=_font(10, "bold"))
    style.map("Accent.TButton",
              background=[("active", ACCENT_HOVER), ("pressed", ACCENT_PRESSED), ("disabled", "#2A3A48")],
              foreground=[("disabled", MUTED)],
              bordercolor=[("focus", FOCUS), ("active", ACCENT_HOVER)])

    style.configure("Danger.TButton", background="#3A2023", foreground="#FFD6D6", bordercolor="#6B3035",
                    padding=(12, 8), relief="flat", font=base)
    style.map("Danger.TButton",
              background=[("active", "#4A2529"), ("pressed", "#5A2B30")],
              bordercolor=[("focus", DANGER)])

    style.configure("Sidebar.TButton", background=SIDEBAR, foreground=MUTED, bordercolor=SIDEBAR,
                    padding=(12, 9), relief="flat", anchor="w", font=base)
    style.map("Sidebar.TButton",
              background=[("active", CARD_ALT), ("selected", CARD_ALT)],
              foreground=[("active", TEXT), ("selected", TEXT)])

    style.configure("SidebarActive.TButton", background=CARD_ALT, foreground=TEXT, bordercolor=CARD_ALT,
                    padding=(12, 9), relief="flat", anchor="w", font=_font(10, "bold"))

    style.configure("TEntry", fieldbackground=INPUT_BG, foreground=TEXT, insertcolor=TEXT,
                    bordercolor=BORDER, padding=8)
    style.map("TEntry", bordercolor=[("focus", FOCUS)], lightcolor=[("focus", FOCUS)])

    style.configure("TCombobox", fieldbackground=INPUT_BG, background=INPUT_BG, foreground=TEXT,
                    arrowcolor=MUTED, bordercolor=BORDER, padding=8)
    style.map("TCombobox",
              fieldbackground=[("readonly", INPUT_BG)],
              foreground=[("readonly", TEXT)],
              bordercolor=[("focus", FOCUS)])

    style.configure("TNotebook", background=BG, borderwidth=0)
    style.configure("TNotebook.Tab", background=BG, foreground=MUTED, padding=(14, 8), font=base)
    style.map("TNotebook.Tab",
              background=[("selected", CARD), ("active", CARD_ALT)],
              foreground=[("selected", TEXT), ("active", TEXT)])

    for cb in ("TCheckbutton", "Card.TCheckbutton"):
        bg = CARD if cb.startswith("Card") else BG
        style.configure(cb, background=bg, foreground=TEXT, font=base)
        style.map(cb, background=[("active", bg)])

    style.configure("TProgressbar", background=ACCENT, troughcolor=CARD, bordercolor=BORDER,
                    lightcolor=ACCENT, darkcolor=ACCENT)
    style.configure("TLabelframe", background=BG, foreground=MUTED, bordercolor=BORDER)
    style.configure("TLabelframe.Label", background=BG, foreground=MUTED, font=small)
    style.configure("Card.TLabelframe", background=CARD, foreground=MUTED, bordercolor=BORDER)
    style.configure("Card.TLabelframe.Label", background=CARD, foreground=MUTED, font=small)

    style.configure("Vertical.TScrollbar", background=CARD_ALT, troughcolor=BG, bordercolor=BG,
                    arrowcolor=MUTED, width=10)
    style.map("Vertical.TScrollbar", background=[("active", BORDER_STRONG)])


def card(parent, **kwargs):
    return tk.Frame(parent, bg=CARD, highlightbackground=BORDER, highlightthickness=1, bd=0, **kwargs)


def sidebar_frame(parent, **kwargs):
    return tk.Frame(parent, bg=SIDEBAR, highlightbackground=BORDER, highlightthickness=0, bd=0, **kwargs)
