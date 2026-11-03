"""Application core abstractions and runtime services."""

from importlib import import_module as _import_module
from typing import TYPE_CHECKING

# Keep static imports visible to editors without loading unrelated runtime services.
if TYPE_CHECKING:
    from .context import AppContext, create_app_context
    from .controllers import (
        QuickWriteController,
        StartupDeviceRestoreController,
    )
    from .device_identity import (
        format_checksum_type_name,
        generic_ipod_image_filename,
        identify_ipod_at_root,
        refresh_device_disk_usage,
        resolve_device_image_filename,
        resolve_ipod_image_color,
        resolve_ipod_product_image_filename,
    )
    from .dropped_files import (
        DroppedImportFiles,
        collect_import_file_paths,
        collect_media_file_paths,
        is_media_drop_candidate,
    )
    from .errors import AppConfigurationError, AppError, AppStateError, BackgroundJobError
    from .jobs import (
        BackSyncRequest,
        BackSyncWorker,
        BackupCreateRequest,
        BackupCreateWorker,
        BackupDeviceContext,
        BackupDeviceInventory,
        BackupRestoreRequest,
        BackupRestoreWorker,
        BackupSnapshotCatalog,
        DeviceScanWorker,
        SyncToolAvailability,
        ToolDownloadWorker,
        backup_device_name_from_playlists,
        build_backup_device_context,
        build_backup_device_meta,
        build_imported_photo_edit_state,
        build_podcast_plan_for_sync,
        check_sync_tool_availability,
        delete_backup_snapshot,
        ensure_backup_folder,
        list_backup_devices_for_view,
        load_backup_snapshot_catalog,
        scan_for_ipod_devices,
    )
    from .services import (
        DeviceCapabilitySnapshot,
        DeviceIdentitySnapshot,
        DeviceManagerLike,
        DeviceSession,
        DeviceSessionService,
        DeviceStorageSnapshot,
        LibraryCacheLike,
        LibraryService,
        LibrarySnapshot,
        SettingsService,
        SettingsSnapshot,
    )
    from .sync_plan_builder import build_removal_sync_plan
    from .sync_session import (
        PodcastPlanningInput,
        SyncExecutionIntent,
        SyncPlanningIntent,
        SyncSessionBlocked,
        SyncSessionController,
        SyncSessionMissingTools,
    )

__all__ = [
    "AppConfigurationError",
    "AppContext",
    "AppError",
    "AppStateError",
    "BackgroundJobError",
    "BackupCreateRequest",
    "BackupCreateWorker",
    "BackupDeviceContext",
    "BackupDeviceInventory",
    "BackupRestoreRequest",
    "BackupRestoreWorker",
    "BackupSnapshotCatalog",
    "BackSyncRequest",
    "BackSyncWorker",
    "DeviceScanWorker",
    "DroppedImportFiles",
    "DeviceSession",
    "DeviceCapabilitySnapshot",
    "DeviceIdentitySnapshot",
    "DeviceManagerLike",
    "DeviceSessionService",
    "DeviceStorageSnapshot",
    "format_checksum_type_name",
    "generic_ipod_image_filename",
    "identify_ipod_at_root",
    "LibraryCacheLike",
    "LibraryService",
    "LibrarySnapshot",
    "PodcastPlanningInput",
    "QuickWriteController",
    "SettingsService",
    "SettingsSnapshot",
    "StartupDeviceRestoreController",
    "refresh_device_disk_usage",
    "resolve_device_image_filename",
    "resolve_ipod_image_color",
    "resolve_ipod_product_image_filename",
    "SyncExecutionIntent",
    "SyncPlanningIntent",
    "SyncSessionBlocked",
    "SyncSessionController",
    "SyncSessionMissingTools",
    "SyncToolAvailability",
    "ToolDownloadWorker",
    "backup_device_name_from_playlists",
    "build_backup_device_context",
    "build_backup_device_meta",
    "build_imported_photo_edit_state",
    "build_podcast_plan_for_sync",
    "build_removal_sync_plan",
    "check_sync_tool_availability",
    "collect_import_file_paths",
    "collect_media_file_paths",
    "create_app_context",
    "delete_backup_snapshot",
    "ensure_backup_folder",
    "is_media_drop_candidate",
    "list_backup_devices_for_view",
    "load_backup_snapshot_catalog",
    "scan_for_ipod_devices",
]

_EXPORT_MODULES = {
    "context": (
        "AppContext",
        "create_app_context",
    ),
    "controllers": (
        "QuickWriteController",
        "StartupDeviceRestoreController",
    ),
    "device_identity": (
        "format_checksum_type_name",
        "generic_ipod_image_filename",
        "identify_ipod_at_root",
        "refresh_device_disk_usage",
        "resolve_device_image_filename",
        "resolve_ipod_image_color",
        "resolve_ipod_product_image_filename",
    ),
    "dropped_files": (
        "DroppedImportFiles",
        "collect_import_file_paths",
        "collect_media_file_paths",
        "is_media_drop_candidate",
    ),
    "errors": (
        "AppConfigurationError",
        "AppError",
        "AppStateError",
        "BackgroundJobError",
    ),
    "jobs": (
        "BackSyncRequest",
        "BackSyncWorker",
        "BackupCreateRequest",
        "BackupCreateWorker",
        "BackupDeviceContext",
        "BackupDeviceInventory",
        "BackupRestoreRequest",
        "BackupRestoreWorker",
        "BackupSnapshotCatalog",
        "DeviceScanWorker",
        "SyncToolAvailability",
        "ToolDownloadWorker",
        "backup_device_name_from_playlists",
        "build_backup_device_context",
        "build_backup_device_meta",
        "build_imported_photo_edit_state",
        "build_podcast_plan_for_sync",
        "check_sync_tool_availability",
        "delete_backup_snapshot",
        "ensure_backup_folder",
        "list_backup_devices_for_view",
        "load_backup_snapshot_catalog",
        "scan_for_ipod_devices",
    ),
    "services": (
        "DeviceCapabilitySnapshot",
        "DeviceIdentitySnapshot",
        "DeviceManagerLike",
        "DeviceSession",
        "DeviceSessionService",
        "DeviceStorageSnapshot",
        "LibraryCacheLike",
        "LibraryService",
        "LibrarySnapshot",
        "SettingsService",
        "SettingsSnapshot",
    ),
    "sync_plan_builder": ("build_removal_sync_plan",),
    "sync_session": (
        "PodcastPlanningInput",
        "SyncExecutionIntent",
        "SyncPlanningIntent",
        "SyncSessionBlocked",
        "SyncSessionController",
        "SyncSessionMissingTools",
    ),
}
_MODULE_BY_EXPORT = {name: module for module, names in _EXPORT_MODULES.items() for name in names}


def __getattr__(name: str):
    try:
        module = _MODULE_BY_EXPORT[name]
    except KeyError:
        raise AttributeError(f"module {__name__!r} has no attribute {name!r}") from None
    value = getattr(_import_module(f".{module}", __name__), name)
    globals()[name] = value
    return value


def __dir__():
    return sorted(set(globals()) | set(__all__))
