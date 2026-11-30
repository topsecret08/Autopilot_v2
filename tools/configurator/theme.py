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
              background=[("active", SURFACE_HOVER), ("pressed", BUTTON_HOVER), ("disabled", BUTTON_DISABLED)],
              foreground=[("disabled", SUBTLE)],
              bordercolor=[("focus", FOCUS), ("active", BORDER_STRONG)])

    style.configure("Accent.TButton", background=ACCENT, foreground=ON_ACCENT, bordercolor=ACCENT,
                    padding=(12, 8), relief="flat", font=_font(10, "bold"))
    style.map("Accent.TButton",
              background=[("active", ACCENT_HOVER), ("pressed", ACCENT_PRESSED), ("disabled", ACCENT_DISABLED)],
              foreground=[("disabled", MUTED)],
              bordercolor=[("focus", FOCUS), ("active", ACCENT_HOVER)])

    style.configure("Danger.TButton", background=DANGER_CONTAINER, foreground=ON_DANGER_CONTAINER,
                    bordercolor=DANGER_BORDER,
                    padding=(12, 8), relief="flat", font=base)
    style.map("Danger.TButton",
              background=[("active", DANGER_HOVER), ("pressed", DANGER_PRESSED)],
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
