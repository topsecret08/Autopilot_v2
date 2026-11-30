"""Шаг числового ввода: последний разряд текущего значения.

Чистые функции без tkinter — используются GUI и unit-тестами.
"""

from __future__ import annotations

from decimal import Decimal, InvalidOperation


def decimals_for_text(text: str) -> int:
    """Число знаков после точки в текущем значении (0..6)."""
    value = str(text or "").strip()
    if "." not in value:
        return 0
    return min(6, len(value.split(".", 1)[1]))


def step_for_text(text: str) -> float:
    """Шаг +/- равен 10^-decimals."""
    return 10.0 ** (-decimals_for_text(text))


def adjust_text(text: str, direction: int) -> str:
    """Прибавить/отнять один последний разряд, сохранив формат строки."""
    decimals = decimals_for_text(text)
    try:
        value = Decimal(str(text or "").strip())
    except (InvalidOperation, ValueError):
        return str(text or "")
    step = Decimal(1).scaleb(-decimals)
    result = value + step * direction
    return f"{result:.{decimals}f}"
