"""Launch the native iOpenPod fork. No HTTP server or browser is involved."""
import os
import sys
from pathlib import Path

ROOT = Path(sys.executable).resolve().parent if getattr(sys, "frozen", False) else Path(__file__).resolve().parent


def configure():
    sys.path.insert(0, str(ROOT / "native/src"))
    # Keep the established environment key and data directory for existing installs.
    os.environ.setdefault("PODSYNC_NATIVE_DATA_DIR", str(ROOT / "runtime/native-state"))


def main():
    configure()
    if "--self-test" in sys.argv:
        from iopenpod.application.bundle_check import check_bundle
        raise SystemExit(check_bundle(Path(sys.argv[sys.argv.index("--self-test") + 1])))
    from PyQt6.QtCore import QLockFile
    state = Path(os.environ["PODSYNC_NATIVE_DATA_DIR"])
    state.mkdir(parents=True, exist_ok=True)
    instance_lock = QLockFile(str(state / "application.lock"))
    if not instance_lock.tryLock(0):
        raise SystemExit("DeinTunes Desktop läuft bereits mit diesem Datenordner.")
    try:
        from iopenpod.application.library_backup import apply_pending_restore
        apply_pending_restore()
        from iopenpod.application.legacy_library import apply_pending_migration
        apply_pending_migration()
        from iopenpod.__main__ import main
        main()
    finally:
        instance_lock.unlock()


if __name__ == "__main__":
    main()
