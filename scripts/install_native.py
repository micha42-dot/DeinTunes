"""Install/check DeinTunes's private packages, never the system site-packages."""
import argparse
from importlib import metadata
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))


def check(target=None):
    from packaging.requirements import Requirement
    private = (target or Path(sys.prefix)).resolve()
    if target is None and sys.prefix == sys.base_prefix:
        raise ValueError('A private virtual environment or portable --target is required.')
    lines = (ROOT / 'native/requirements.txt').read_text().splitlines()
    for line in lines:
        if not line.strip() or line.lstrip().startswith('#'):
            continue
        requirement = Requirement(line)
        distribution = metadata.distribution(requirement.name)
        if distribution.version not in requirement.specifier:
            raise ValueError(f'{requirement.name}: incompatible version {distribution.version}')
        if not Path(distribution.locate_file('')).resolve().is_relative_to(private):
            raise ValueError(f'{requirement.name} is not installed in the private DeinTunes folder.')
    sys.path.insert(0, str(ROOT / 'native/src'))
    from deintunes_native import configure
    configure()
    from PyQt6.QtWidgets import QApplication  # noqa: F401
    from iopenpod.gui.app import MainWindow  # noqa: F401
    from iopenpod.resources import resource_path
    if not resource_path('themes', 'podsync-light.json').is_file():
        raise ValueError('Native DeinTunes source/resources missing.')
    from iopenpod.sync.sync_executor import SyncExecutor  # noqa: F401
    print('DeinTunes: private packages and engine verified.')



def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--target', type=Path)
    args = parser.parse_args()
    if args.target:
        args.target = args.target.resolve()
        if args.target != (ROOT / 'runtime/packages').resolve():
            parser.error('--target must be DeinTunes/runtime/packages')
        sys.path.insert(0, str(args.target))
    elif sys.prefix == sys.base_prefix:
        parser.error('Use the private .venv interpreter; global installation is not allowed.')
    if args.check:
        check(args.target)
        return
    try:
        check(args.target)
        return
    except (ImportError, ValueError, metadata.PackageNotFoundError):
        pass
    pip = [sys.executable, '-m', 'pip', '--isolated', '--disable-pip-version-check',
           'install', '--no-cache-dir', '--index-url', 'https://pypi.org/simple']
    constraints = ROOT / 'native/constraints-windows-py312.txt'
    if sys.platform == 'win32' and sys.version_info[:2] == (3, 12) and constraints.is_file():
        pip += ['--constraint', str(constraints)]
    if args.target:
        pip += ['--target', str(args.target), '--upgrade']
    subprocess.check_call(pip + ['-r', str(ROOT / 'native/requirements.txt')], cwd=ROOT)
    command = [sys.executable, str(Path(__file__).resolve()), '--check']
    if args.target:
        command += ['--target', str(args.target)]
    subprocess.check_call(command, cwd=ROOT)


if __name__ == '__main__':
    main()
