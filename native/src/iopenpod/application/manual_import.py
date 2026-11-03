"""Only an explicit drag of additive audio media may bypass sync review."""
from dataclasses import fields

from iopenpod.sync.contracts import SyncAction, SyncPlan


def can_transfer_drop_immediately(plan: SyncPlan) -> bool:
    if not plan.to_add or any(item.action != SyncAction.ADD_TO_IPOD or item.pc_track is None
                              or getattr(item.pc_track, "is_video", False) for item in plan.to_add):
        return False
    # Whitelist inert fields rather than accidentally approving future actions.
    inert = {"to_add", "storage", "mapping", "matched_pc_paths", "total_pc_tracks", "total_ipod_tracks",
             "matched_tracks", "review_device_path", "review_device_key", "review_database_generation"}
    return all(not getattr(plan, field.name) for field in fields(SyncPlan) if field.name not in inert)
