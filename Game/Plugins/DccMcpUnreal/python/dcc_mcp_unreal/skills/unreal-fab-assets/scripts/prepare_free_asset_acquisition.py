"""Prepare the constrained official-Fab acquisition workflow (no mutation)."""
from __future__ import annotations
import re
from dcc_mcp_core.skill import skill_entry, skill_error, skill_success
from free_asset_policy import validate_listing


def _traits(value, name):
    if value is None:
        return []
    if not isinstance(value, list) or any(not isinstance(item, str) for item in value):
        raise ValueError(f"{name} must be a list of strings")
    return [item.strip() for item in value if item.strip()]


@skill_entry
def prepare_free_asset_acquisition(query: str = "", engine_version: str = "5.8",
                                   destination_path: str = "/Game/Fab",
                                   required_traits=None, rejected_traits=None,
                                   listing=None, approval=None, intended_use="",
                                   acquisition_mode="public_free", actions=None, **kwargs) -> dict:
    try:
        if not all(isinstance(value, str) for value in (query, engine_version, destination_path)):
            raise ValueError("query, engine_version and destination_path must be strings")
        query, engine_version, destination_path = query.strip(), engine_version.strip(), destination_path.strip()
        if not query:
            raise ValueError("query must not be empty")
        if not re.fullmatch(r"/Game(?:/[A-Za-z0-9_]+)*", destination_path):
            raise ValueError("destination_path must be /Game or a child package folder with nonempty alphanumeric/underscore segments")
        if not re.fullmatch(r"[0-9]+\.[0-9]+(?:\.[0-9]+)?", engine_version):
            raise ValueError("engine_version must be a numeric major.minor[.patch] version")
        required = _traits(required_traits, "required_traits")
        rejected = _traits(rejected_traits, "rejected_traits")
        gate = validate_listing(listing, approval, intended_use, engine_version,
                                acquisition_mode=acquisition_mode, actions=actions)
    except ValueError as exc:
        return skill_error("Invalid acquisition parameters", str(exc))
    owned = acquisition_mode == 'owned_no_new_payment'
    filters = {"format": "unreal-engine", "compatible_engine": True}
    if not owned:
        filters["price"] = "free"
    gate_context = {"owned_no_new_payment_gate" if owned else "free_only_gate": gate}
    return skill_success(
        "Prepared the official Fab acquisition and verification workflow.",
        prompt="Open the scoped Unreal Fab window; stop at authentication or EULA boundaries. Require task-scoped user approval before acquisition or adding content.",
        query=query, engine_version=engine_version, destination_path=destination_path,
        **gate_context, acquisition_performed=False, filters=filters,
        required_listing_fields=["title", "publisher", "source_url", "license", "supported_engine_versions"],
        next_tool="ui_control__snapshot",
        verification_tools=["unreal_assets__list_assets", "unreal_assets__get_asset_info"],
        visual_gate={"required_traits": required, "rejected_traits": rejected},
    )
