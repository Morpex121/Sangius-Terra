"""Open one Fab listing in Unreal's official authenticated browser."""

from __future__ import annotations

from _fab import fab_library, inspect_session, open_listing, listing_url
from dcc_mcp_core.skill import skill_entry, skill_error, skill_success


@skill_entry
def open_fab_listing(listing_id: str = "", source_url: str = None) -> dict:
    try:
        listing_url(listing_id, source_url)  # Validate before importing Unreal or native calls.
        library = fab_library()
        status = inspect_session(library)
        if not status["plugin_available"]:
            return skill_error("Fab is unavailable", "Enable Epic's official Fab plugin and restart Unreal Editor")
        url = open_listing(library, listing_id)
        return skill_success(
            "Opened the Fab listing in Unreal Editor.",
            prompt="Browse only. Stop and hand control to the owner at login, CAPTCHA or new terms boundaries.",
            browse_only=True,
            acquisition_performed=False,
            listing_id=listing_id,
            listing_url=url,
            authenticated=status["authenticated"],
            next_tool="ui_control__snapshot",
            required_ui_action="Browse the official Fab listing only.",
        )
    except ValueError as exc:
        return skill_error("Invalid Fab listing id or URL", str(exc))
    except Exception as exc:
        return skill_error("Failed to open the Fab listing", "Native Fab capability failed; inspect local runtime readiness. Exception text is withheld to protect credentials.")
