"""Installer regression checks; no downloads or system installation."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[2]


class InstallerTests(unittest.TestCase):
    def test_private_environment_health_check(self):
        result = subprocess.run([sys.executable, str(ROOT / 'scripts/install_native.py'), '--check'], capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('private packages and engine verified', result.stdout)

    def test_global_and_outside_target_installation_rejected(self):
        import sysconfig
        base = Path(sys.base_prefix) / ('python.exe' if sys.platform == 'win32' else 'bin/python3')
        result = subprocess.run([str(base), str(ROOT / 'scripts/install_native.py'), '--check'], capture_output=True, text=True, timeout=30)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('global installation is not allowed', result.stderr)
        result = subprocess.run([sys.executable, str(ROOT / 'scripts/install_native.py'), '--target', sysconfig.get_path('purelib')], capture_output=True, text=True, timeout=30)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('--target must be', result.stderr)

    @unittest.skipUnless(sys.platform == 'win32', 'Windows installer')
    def test_archive_traversal_rejected_before_extraction(self):
        with tempfile.TemporaryDirectory(prefix='podsync-installer-test-') as folder:
            root = Path(folder)
            archive = root / 'unsafe.zip'
            with zipfile.ZipFile(archive, 'w') as bundle:
                bundle.writestr('../escaped.txt', 'must not be extracted')
            quote = lambda p: "'" + str(p).replace("'", "''") + "'"
            command = f". {quote(ROOT / 'scripts/windows_common.ps1')}; Expand-VerifiedZip {quote(archive)} {quote(root / 'output')}"
            result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', command], capture_output=True, text=True, timeout=30)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse((root / 'escaped.txt').exists())
            self.assertIn('Unsicherer Pfad', result.stderr)

    @unittest.skipUnless(sys.platform == 'win32', 'Windows installer')
    def test_relative_paths_roundtrip_and_powershell_syntax(self):
        script = r'''
param($Root)
. (Join-Path $Root 'scripts/windows_common.ps1')
foreach ($file in Get-ChildItem (Join-Path $Root 'scripts') -Filter '*.ps1') {
    $tokens = $null; $errors = $null
    $null = [Management.Automation.Language.Parser]::ParseFile($file.FullName, [ref]$tokens, [ref]$errors)
    if ($errors.Count) { throw ($errors | Out-String) }
}
$path = Join-Path $Root 'runtime/python/python.exe'
$saved = ConvertTo-SavedPath $path
if ([IO.Path]::IsPathRooted($saved)) { throw 'Portable path became absolute.' }
if ((Get-ConfiguredPath $saved) -ne [IO.Path]::GetFullPath($path)) { throw 'Path roundtrip failed.' }
Write-Output 'paths and syntax verified'
'''
        with tempfile.TemporaryDirectory(prefix='podsync-installer-test-') as folder:
            file = Path(folder) / 'check.ps1'
            file.write_text(script, encoding='utf-8')
            result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(file), str(ROOT)], capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('paths and syntax verified', result.stdout)


if __name__ == '__main__':
    unittest.main()
