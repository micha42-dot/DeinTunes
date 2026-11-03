"""Host lock failures must never be reported as damaged iPod filesystems."""
from unittest.mock import patch

from iopenpod.application.device_access import check_ipod_write_access
from iopenpod.device.write_guard import DeviceWriteGuard, HostLockError


def test_host_permission_failure_keeps_device_untouched(tmp_path):
    import pytest
    device = tmp_path / "device"
    device.mkdir()
    with patch("iopenpod.device.write_guard._open_lock_file_safely", side_effect=PermissionError("denied")):
        with pytest.raises(HostLockError, match="PC-Sperrdatei"):
            with DeviceWriteGuard(device, lock_dir=tmp_path / "locks"):
                raise AssertionError("write session must not start")
    assert list(device.iterdir()) == []
    # A failed acquisition must release the in-process reservation as well.
    with DeviceWriteGuard(device, lock_dir=tmp_path / "locks"):
        pass


def test_host_failure_has_separate_diagnosis(tmp_path):
    from iopenpod.gui.app import _device_write_access_failure_message
    (tmp_path / "iPod_Control/iTunes").mkdir(parents=True)
    with patch("iopenpod.application.device_access.inspect_device_write_readiness"), \
            patch("iopenpod.application.device_access.volume_lock_key", return_value="test"), \
            patch.object(DeviceWriteGuard, "__enter__", side_effect=HostLockError("PC-Sperrdatei: C:/host/lock")):
        access = check_ipod_write_access(tmp_path)
    assert access.host_lock_failed
    assert not access.writable
    message = _device_write_access_failure_message(access)
    assert "C:/host/lock" in message
    assert "Windows drive Error Checking" not in message
    assert "iTunes Restore" not in message
