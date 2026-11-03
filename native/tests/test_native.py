"""Native fork regression tests, independent of the legacy web application."""
from pathlib import Path
import ast
import json
import os
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


class NativeTests(unittest.TestCase):
    def test_optimized_upstream_hashab_matches_previous_engine(self):
        from iopenpod.itunesdb_writer.hashab import compute_hashab
        expected = json.loads((Path(__file__).parent / "hashab-vectors.json").read_text())
        actual = [compute_hashab(bytes(range(20)), bytes.fromhex(value)).hex()
                  for value in ("0011223344556677", "1122334455667788")]
        self.assertEqual(actual, expected)

    def test_upstream_files_retained_and_python_compiles(self):
        manifest = json.loads((ROOT / "native/upstream-manifest.json").read_text())
        for relative in manifest["files"]:
            file = ROOT / "native/src/iopenpod" / relative
            if relative in {"sync/lb_scrobbler.py", "sync/lastfm_scrobbler.py", "sync/scrobble_plan.py"} | set(manifest.get("intentional_removals", {})):
                self.assertFalse(file.exists(), relative)
                continue  # Explicitly removed service feature; original manifest stays intact.
            self.assertTrue(file.is_file(), relative)
            if file.suffix == ".py":
                ast.parse(file.read_text(encoding="utf-8"), filename=str(file))

    def test_smart_playlist_rules_and_preferences_roundtrip(self):
        from iopenpod.itunesdb_shared.mhod_defs import MHOD_HEADER_SIZE
        from iopenpod.itunesdb_writer.mhod_spl_writer import (
            SmartPlaylistPrefs, SmartPlaylistRule, SmartPlaylistRules,
            write_mhod50, write_mhod51, prefs_from_parsed, rules_from_parsed,
        )
        from iopenpod.itunesdb_parser.mhod_parser import _parse_mhod50, _parse_mhod51
        # Genuine iTunesDB records, written to disk and read by the upstream parser.
        prefs = SmartPlaylistPrefs(check_limits=True, limit_sort=0x80000014, limit_value=25)
        rules = SmartPlaylistRules(rules=[
            SmartPlaylistRule(field_id=0x3C, action_id=1, from_value=1, to_value=1),
            SmartPlaylistRule(field_id=0x02, string_value="Musik & Hörbücher"),
        ])
        with tempfile.TemporaryDirectory() as folder:
            for name, model, writer, parser, restore in (
                ("preferences", prefs, write_mhod50, _parse_mhod50, prefs_from_parsed),
                ("rules", rules, write_mhod51, _parse_mhod51, rules_from_parsed),
            ):
                path = Path(folder) / name
                path.write_bytes(writer(model))
                data = path.read_bytes()
                parsed = parser(data, MHOD_HEADER_SIZE, len(data) - MHOD_HEADER_SIZE)
                self.assertEqual(writer(restore(parsed)), data)

    def test_sync_destructive_summary_includes_automatic_cleanup(self):
        from iopenpod.sync.contracts import SyncPlan
        from iopenpod.sync.integrity import IntegrityReport
        from iopenpod.gui.syncConfirmation import destructive_actions
        plan = SyncPlan()
        self.assertEqual(destructive_actions(plan), {})
        plan.integrity_report = IntegrityReport()
        plan.integrity_report.orphan_files.append("test-fixture-only.mp3")
        plan.playlists_to_edit.append({"Title": "Test playlist"})
        summary = destructive_actions(plan)
        self.assertEqual(summary["Verwaiste Dateien löschen"], 1)
        self.assertEqual(summary["Playlists ersetzen/ändern"], 1)

    def test_portable_profile_does_not_rewrite_user_profile(self):
        from iopenpod.infrastructure.settings_paths import default_data_dir, default_settings_dir
        previous = os.environ.get("PODSYNC_NATIVE_DATA_DIR")
        user_profile = os.environ.get("USERPROFILE")
        try:
            with tempfile.TemporaryDirectory() as folder:
                os.environ["PODSYNC_NATIVE_DATA_DIR"] = folder
                self.assertEqual(Path(default_data_dir()), Path(folder) / "data")
                self.assertEqual(Path(default_settings_dir()), Path(folder) / "settings")
                self.assertEqual(os.environ.get("USERPROFILE"), user_profile)
        finally:
            if previous is None:
                os.environ.pop("PODSYNC_NATIVE_DATA_DIR", None)
            else:
                os.environ["PODSYNC_NATIVE_DATA_DIR"] = previous


if __name__ == "__main__":
    unittest.main()
