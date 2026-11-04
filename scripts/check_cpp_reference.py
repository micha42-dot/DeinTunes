"""Run the real C++ reference comparisons with bounded parallelism and stable binaries."""

import argparse
import hashlib
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PROGRAMS = (
    "reference_parity",
    "metadata_parity",
    "time_smart_parity",
    "hash58_parity",
    "mhod_codec_parity",
    "record_codec_parity",
    "database_rewrite_parity",
    "database_rebuild_parity",
    "database_references_parity",
    "music_addition_parity",
    "media_addition_parity",
    "media_tags_parity",
    "library_index_parity",
    "smart_evaluation_parity",
    "smart_materialization_parity",
    "smart_refresh_parity",
    "hash72_parity",
    "database_compression_parity",
    "podcast_grouping_parity",
    "artwork_database_parity",
    "ithmb_codec_parity",
    "desktop_library_parity",
    "artwork_shard_parity",
    "device_models_parity",
    "playcounts_parity",
)
# Programs that exercise a probe mode of a test binary instead of core-probe.
# Keeping them here means `--build-dir` must contain those test executables.
EXECUTABLES = {
    "artwork_shard_parity": "artwork-addition-tests",
    "device_models_parity": "device-models-tests",
    "playcounts_parity": "playcounts-tests",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--jobs", type=int, choices=range(1, 5), default=2)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    build = args.build_dir.resolve(strict=True)
    directory = build / "Release" if (build / "Release").is_dir() else build
    suffix = ".exe" if os.name == "nt" else ""
    needed = {"core-probe", "deintunes-db-inspect"} | set(EXECUTABLES.values())
    binaries = {name: (directory / (name + suffix)).resolve(strict=True) for name in sorted(needed)}
    fingerprints = {name: hashlib.sha256(path.read_bytes()).hexdigest() for name, path in binaries.items()}
    temporary = build / "reference-temp"
    temporary.mkdir(exist_ok=True)
    env = dict(os.environ, TEMP=str(temporary), TMP=str(temporary), TMPDIR=str(temporary), PYTHONUTF8="1")

    def run(name):
        executable = binaries[EXECUTABLES.get(name, "deintunes-db-inspect" if name in PROGRAMS[:2] else "core-probe")]
        try:
            process = subprocess.run([sys.executable, str(ROOT / "cpp/tests" / (name + ".py")), "--executable", str(executable)], capture_output=True, text=True, encoding="utf-8", env=env, timeout=240, cwd=ROOT, check=False)
            if process.returncode:
                return name, {"ok": False, "exit_code": process.returncode, "stderr": process.stderr, "stdout": process.stdout}
            result = json.loads(process.stdout)
            if result.get("ok") is not True:
                return name, {"ok": False, "error": "Reference program did not confirm C++ execution", "result": result}
            return name, result
        except (OSError, subprocess.TimeoutExpired, json.JSONDecodeError) as error:
            return name, {"ok": False, "error": str(error)}

    results = {}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for future in as_completed([pool.submit(run, name) for name in PROGRAMS]):
            name, result = future.result()
            results[name] = result
            print(f"{'OK' if result.get('ok') else 'FAILED'} {name}", flush=True)
    stable = all(hashlib.sha256(path.read_bytes()).hexdigest() == fingerprints[name] for name, path in binaries.items())
    report = {"ok": stable and all(item.get("ok") is True for item in results.values()), "programs": len(results), "binary_stable": stable, "executables_sha256": fingerprints, "results": {name: results[name] for name in PROGRAMS}}
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({key: report[key] for key in ("ok", "programs", "binary_stable")}))
    if not report["ok"]:
        for name, result in results.items():
            if not result.get("ok"):
                print(name + ": " + json.dumps(result, ensure_ascii=False), file=sys.stderr)
        raise SystemExit(1)


if __name__ == "__main__":
    main()
