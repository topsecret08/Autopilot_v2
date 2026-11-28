"""Тема интерфейса: тёмная, минималистичная, в духе Fluent/Sonoma."""

from __future__ import annotations

import tkinter as tk
from tkinter import ttk

BG = "#18181B"
SIDEBAR = "#1F1F23"
CARD = "#27272A"
CARD_ALT = "#2F2F33"
LINE = "rgba(255,255,255,0.1)"  # for reference; tk uses hex
BORDER = "#3A3A3F"
TEXT = "#F4F4F5"
MUTED = "#A1A1AA"
ACCENT = "#3B82F6"
ACCENT_HOVER = "#2563EB"
DANGER = "#EF4444"
SUCCESS = "#22C55E"
INPUT_BG = "#1E1E22"

FONT_FAMILY = "Inter"
FONT_FALLBACK = "Segoe UI"
MONO_FALLBACK = "Consolas"


def _font(size=10, weight="normal"):
    # Try Inter, fallback handled by Tk; specify fallback in family list where possible
    return (FONT_FAMILY, size, weight)


def apply_theme(root: tk.Misc) -> None:
    style = ttk.Style(root)
    try:
        style.theme_use("clam")
    except tk.TclError:
        pass

    root.configure(background=BG)
    base_font = _font(10)
    heading_font = _font(11, "bold")
    small_font = _font(9)

    style.configure(".",
                    background=BG,
                    foreground=TEXT,
                    fieldbackground=INPUT_BG,
                    troughcolor=CARD,
                    bordercolor=BORDER,
                    lightcolor=BORDER,
                    darkcolor=BORDER,
                    focuscolor=ACCENT,
                    selectbackground=ACCENT,
                    selectforeground=TEXT,
                    insertcolor=TEXT,
                    font=base_font)

    style.configure("TFrame", background=BG)
    style.configure("Sidebar.TFrame", background=SIDEBAR)
    style.configure("Card.TFrame", background=CARD)
    style.configure("TLabel", background=BG, foreground=TEXT, font=base_font)
    style.configure("Sidebar.TLabel", background=SIDEBAR, foreground=TEXT, font=base_font)
    style.configure("Muted.TLabel", background=BG, foreground=MUTED, font=small_font)
    style.configure("Card.TLabel", background=CARD, foreground=TEXT, font=base_font)
    style.configure("CardMuted.TLabel", background=CARD, foreground=MUTED, font=small_font)
    style.configure("Heading.TLabel", background=BG, foreground=TEXT, font=heading_font)
    style.configure("CardHeading.TLabel", background=CARD, foreground=TEXT, font=heading_font)

    style.configure("TButton",
                    background=CARD,
                    foreground=TEXT,
                    bordercolor=BORDER,
                    lightcolor=BORDER,
                    darkcolor=BORDER,
                    padding=(12, 7),
                    relief="flat",
                    font=base_font)
    style.map("TButton",
              background=[("active", CARD_ALT), ("pressed", "#3F3F46"), ("disabled", "#232326")],
              foreground=[("disabled", MUTED)],
              bordercolor=[("focus", ACCENT), ("active", "#52525B")])

    style.configure("Accent.TButton",
                    background=ACCENT,
                    foreground="#FFFFFF",
                    bordercolor=ACCENT,
                    padding=(12, 7),
                    relief="flat",
                    font=base_font)
    style.map("Accent.TButton",
              background=[("active", ACCENT_HOVER), ("pressed", "#1D4ED8"), ("disabled", "#3F3F46")],
              foreground=[("disabled", MUTED)],
              bordercolor=[("active", ACCENT_HOVER), ("focus", "#60A5FA")])

    style.configure("Sidebar.TButton",
                    background=SIDEBAR,
                    foreground=MUTED,
                    bordercolor=SIDEBAR,
                    padding=(12, 8),
                    relief="flat",
                    anchor="w",
                    font=base_font)
    style.map("Sidebar.TButton",
              background=[("active", "#2A2A30"), ("selected", "#2A2A30")],
              foreground=[("active", TEXT), ("selected", TEXT)])

    style.configure("SidebarActive.TButton",
                    background="#2A2A30",
                    foreground=TEXT,
                    bordercolor="#2A2A30",
                    padding=(12, 8),
                    relief="flat",
                    anchor="w",
                    font=_font(10, "bold"))

    style.configure("TEntry",
                    fieldbackground=INPUT_BG,
                    foreground=TEXT,
                    insertcolor=TEXT,
                    bordercolor=BORDER,
                    lightcolor=BORDER,
                    darkcolor=BORDER,
                    padding=6)
    style.map("TEntry",
              bordercolor=[("focus", ACCENT)],
              lightcolor=[("focus", ACCENT)])

    style.configure("TCombobox",
                    fieldbackground=INPUT_BG,
                    background=INPUT_BG,
                    foreground=TEXT,
                    arrowcolor=MUTED,
                    bordercolor=BORDER,
                    padding=6)
    style.map("TCombobox",
              fieldbackground=[("readonly", INPUT_BG)],
              foreground=[("readonly", TEXT)],
              bordercolor=[("focus", ACCENT)])

    style.configure("TNotebook", background=BG, borderwidth=0, tabmargins=(0, 0, 0, 0))
    style.configure("TNotebook.Tab",
                    background=BG,
                    foreground=MUTED,
                    padding=(14, 8),
                    borderwidth=0,
                    font=base_font)
    style.map("TNotebook.Tab",
              background=[("selected", CARD), ("active", "#232329")],
              foreground=[("selected", TEXT), ("active", TEXT)])

    style.configure("TCheckbutton", background=BG, foreground=TEXT, font=base_font)
    style.map("TCheckbutton", background=[("active", BG)])
    style.configure("Card.TCheckbutton", background=CARD, foreground=TEXT, font=base_font)
    style.map("Card.TCheckbutton", background=[("active", CARD)])

    style.configure("TProgressbar",
                    background=ACCENT,
                    troughcolor=CARD,
                    bordercolor=BORDER,
                    lightcolor=ACCENT,
                    darkcolor=ACCENT)

    style.configure("TLabelframe", background=BG, foreground=MUTED, bordercolor=BORDER)
    style.configure("TLabelframe.Label", background=BG, foreground=MUTED, font=small_font)
    style.configure("Card.TLabelframe", background=CARD, foreground=MUTED, bordercolor=BORDER)
    style.configure("Card.TLabelframe.Label", background=CARD, foreground=MUTED, font=small_font)

    style.configure("Vertical.TScrollbar",
                    background=CARD_ALT,
                    troughcolor=BG,
                    bordercolor=BG,
                    arrowcolor=MUTED,
                    width=10)
    style.map("Vertical.TScrollbar",
              background=[("active", "#52525B")])


def card(parent, **kwargs):
    """Create a card-like frame with border."""
    c = tk.Frame(parent, bg=CARD, highlightbackground=BORDER,
                 highlightthickness=1, bd=0, **kwargs)
    return c


def sidebar_frame(parent, **kwargs):
    s = tk.Frame(parent, bg=SIDEBAR, highlightbackground=BORDER,
                 highlightthickness=1, bd=0, **kwargs)
    return s
