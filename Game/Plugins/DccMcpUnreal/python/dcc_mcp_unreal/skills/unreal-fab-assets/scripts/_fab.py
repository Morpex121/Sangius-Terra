"""Small, token-safe bridge to Unreal's official Fab plugin."""

from __future__ import annotations

import json
import uuid

FAB_BASE_URL = "https://fab.com/plugins/ue5"


def fab_library():
    import unreal

    library = getattr(unreal, "DccMcpAutomationLibrary", None)
    required = ("get_fab_session_status_json", "request_fab_login", "open_fab_listing")
    if library is None or any(not hasattr(library, name) for name in required):
        raise RuntimeError("The DCC MCP native Fab bridge is not available in this Unreal Editor")
    return library


def inspect_session(library) -> dict:
    """Return Fab state without exposing access or refresh tokens."""
    try:
        status = json.loads(library.get_fab_session_status_json())
    except (ValueError, TypeError):
        raise RuntimeError("Native Fab session response is invalid") from None
    if not isinstance(status, dict) or any(type(status.get(key)) is not bool for key in ("plugin_available", "authenticated")):
        raise RuntimeError("Native Fab session response has invalid status fields")
    return {
        "plugin_available": bool(status.get("plugin_available")),
        "authenticated": bool(status.get("authenticated")),
        "engine_version": str(status.get("engine_version", "")),
        "plugin_version": str(status.get("plugin_version", "")),
    }


def listing_url(listing_id: str, source_url: str = None) -> str:
    if not isinstance(listing_id, str):
        raise ValueError("listing_id must be a UUID string")
    try:
        normalized = str(uuid.UUID(listing_id))
    except ValueError:
        raise ValueError("listing_id must be a valid Fab listing UUID") from None
    if listing_id.lower() != normalized:
        raise ValueError("listing_id must be a hyphenated Fab listing UUID")
    native_url = f"{FAB_BASE_URL}/listings/{normalized}"
    if source_url is not None and source_url not in (
        f"https://fab.com/listings/{normalized}",
        f"https://www.fab.com/listings/{normalized}",
        native_url,
    ):
        raise ValueError("source_url must be the exact official Fab URL for this listing")
    return native_url


def open_listing(library, listing_id: str) -> str:
    url = listing_url(listing_id)
    if not library.open_fab_listing(url):
        raise RuntimeError("The native Fab bridge could not open the listing")
    return url


def request_login(library) -> None:
    if not library.request_fab_login():
        raise RuntimeError("The native Fab bridge could not open Epic's login flow")
