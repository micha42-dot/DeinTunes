"""Keep write-guard integration tests out of the real host coordination folder."""
import os
import tempfile

import pytest

os.environ["PODSYNC_NATIVE_DATA_DIR"] = tempfile.mkdtemp(prefix="podsync-tests-")
os.environ["QT_QPA_PLATFORM"] = "offscreen"


@pytest.fixture(autouse=True)
def private_host_lock_directory(tmp_path, monkeypatch):
    from iopenpod.device.write_guard import DeviceWriteGuard
    original = DeviceWriteGuard.__init__

    def isolated(self, *args, **kwargs):
        if kwargs.get("lock_dir") is None:
            kwargs["lock_dir"] = tmp_path / "host-locks"
        original(self, *args, **kwargs)

    monkeypatch.setattr(DeviceWriteGuard, "__init__", isolated)
