"""Compare native device model lookups with the retained Python tables."""

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.device.capabilities import (
        _FAMILY_GEN_CAPABILITIES,
        cover_art_formats_for_family_gen,
    )
    from iopenpod.device.lookup import get_model_info
    from iopenpod.device.models import IPOD_MODELS

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()

    def encoded(value):
        return value.encode().hex() or "-"

    commands, expected = [], []

    for model in IPOD_MODELS:
        commands.append(f"model {encoded(model)}")
        info = get_model_info(model)
        expected.append({"ok": True, "model": model, "family": info[0], "generation": info[1],
                         "capacity": info[2], "color": info[3]})

    # Shapes that SysInfo really stores plus values the table must reject.
    for value in ("xA623", "P9804", "MB029X", "ZZZZZ", "", "mb029"):
        commands.append(f"model {encoded(value)}")
        info = get_model_info(value) if value else None
        if info:
            expected.append({"ok": True, "family": info[0], "generation": info[1],
                             "capacity": info[2], "color": info[3]})
        else:
            expected.append({"ok": False})

    families = []
    for family, generation in _FAMILY_GEN_CAPABILITIES:
        commands.append(f"artwork {encoded(family)} {encoded(generation)}")
        expected.append({"ok": True,
                         "formats": [int(fmt.format_id)
                                     for fmt in cover_art_formats_for_family_gen(family, generation)]})
        if family not in families:
            families.append(family)

    for family in families:
        commands.append(f"artwork {encoded(family)} -")
        expected.append({"ok": True,
                         "formats": [int(fmt.format_id)
                                     for fmt in cover_art_formats_for_family_gen(family, "")]})

    commands.append(f"artwork {encoded('Not an iPod')} {encoded('1st Gen')}")
    expected.append({"ok": True, "formats": []})

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True)), "--probe"],
                         input="\n".join(commands) + "\n", capture_output=True, text=True,
                         encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.removesuffix("\n").split("\n")
    assert len(lines) == len(expected), (len(lines), len(expected), run.stderr)
    for index, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            assert actual.get(key) == value, (index, key, actual.get(key), value, commands[index])
    print(json.dumps({"ok": True, "devices": len(IPOD_MODELS),
                      "generations": len(_FAMILY_GEN_CAPABILITIES),
                      "probe_lines": len(commands)}, indent=2))


if __name__ == "__main__":
    main()
