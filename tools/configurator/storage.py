"""Разбор capability-контракта `/api/storage/status` для конфигуратора."""

from __future__ import annotations

from typing import Any

from .i18n import t


def _obj(value: Any) -> dict[str, Any]:
    return value if isinstance(value, dict) else {}


def _bool(value: Any) -> bool:
    return value is True or value == 1 or value == "true"


def parse_storage_status(payload: Any) -> dict[str, Any]:
    """Нормализует ответ контроллера в безопасный для UI набор полей."""
    data = _obj(payload)
    caps = _obj(data.get("capabilities"))
    service = _obj(data.get("data_service"))
    auth = _obj(service.get("auth"))
    bulk = caps.get("bulk_transfer")

    if isinstance(bulk, str):
        bulk_available = bulk.lower() == "available"
    elif isinstance(bulk, dict):
        bulk_available = _bool(bulk.get("available")) or bulk.get("status") == "available"
    else:
        bulk_available = _bool(bulk)

    return {
        "owner": str(data.get("storage_owner") or service.get("owner") or "unknown"),
        "migrated": _bool(data.get("storage_migrated_to_hmi")),
        "controller_local_sd": _bool(caps.get("controller_local_sd")),
        "controller_db": _bool(caps.get("controller_db")),
        "hmi_tf_owner": _bool(caps.get("hmi_tf_owner")),
        "hmi_can_control": _bool(caps.get("hmi_can_control")),
        "data_service": str(caps.get("hmi_data_service") or service.get("status") or "unknown"),
        "transport": str(service.get("transport") or caps.get("hmi_data_service_transport") or ""),
        "bulk_available": bulk_available,
        "status": str(service.get("status") or "unknown"),
        "reason": str(service.get("reason") or data.get("reason") or ""),
        "base_url": str(service.get("base_url") or ""),
        "auth": (
            {"type": str(service.get("auth")), "required": _bool(service.get("auth"))}
            if isinstance(service.get("auth"), str)
            else {"type": str(auth.get("type") or ""), "required": _bool(auth.get("required"))}
        ),
        "source_of_truth": str(data.get("source_of_truth") or ""),
    }


def storage_summary(info: dict[str, Any] | None) -> str:
    if not info:
        return t("Хранилище: нет данных")
    if not info["migrated"] and info["owner"] != "hmi_tf":
        return t("Хранилище: {owner} · ожидается HMI TF", owner=info["owner"])
    if info["bulk_available"]:
        return t("HMI TF · {transport} · данные доступны",
                 transport=info["transport"] or "wifi")
    reason = f": {info['reason']}" if info["reason"] else ""
    return t("HMI TF · сервис недоступен{reason}", reason=reason)
