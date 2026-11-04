"""Compare native artwork shard planning with the retained Python writer."""

import argparse
import json
import os
import random
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

FORMATS = (1055, 1060, 1061)


def build_case(rng):
    """Return (tokens, python_inputs) for one comparison case."""
    max_bytes = rng.choice([600, 1000, 4096, 32000000])
    existing = []          # (img_id, {format_id: (filename, size)})
    for index in range(rng.randint(0, 4)):
        formats = {}
        for format_id in rng.sample(FORMATS, rng.randint(1, 2)):
            formats[format_id] = (f"F{format_id}_{rng.randint(1, 3)}.ithmb", rng.randint(1, 500))
        existing.append((101 + index, formats))
    preserved = []         # (key, img_id)
    for img_id, _formats in existing:
        if rng.random() < 0.7:
            preserved.append((f"k{img_id}", img_id))
    if preserved and rng.random() < 0.2:
        preserved.append(preserved[0])  # repeated asset key must count once
    additions = []         # (format_id, size)
    for index in range(rng.randint(1, 4)):
        additions.append((rng.choice(FORMATS), rng.randint(1, 700)))

    # The probe takes a flat thumbnail list, not one bucket per entry.
    tokens = [str(max_bytes), str(sum(len(formats) for _img_id, formats in existing))]
    for _img_id, formats in existing:
        for format_id, (filename, size) in formats.items():
            tokens += [str(format_id), filename, str(size)]
    tokens.append(str(len(preserved)))
    for key, img_id in preserved:
        formats = dict(existing)[img_id]
        tokens += [key, str(len(formats))]
        for format_id, (filename, size) in formats.items():
            tokens += [str(format_id), filename, str(size)]
    tokens.append(str(len(additions)))
    for format_id, size in additions:
        tokens += [str(format_id), str(size)]
    return " ".join(tokens), (existing, preserved, additions, max_bytes)


def expected(modules, case):
    ExistingFormatRef, EncodedFormatPayload, ArtworkPayload = modules[0:3]
    ArtworkAssetRef, ArtworkDecisionKind, TrackArtworkDecision = modules[3:6]
    select_plan = modules[6]
    existing, preserved, additions, max_bytes = case

    existing_art, entries = {}, {}
    for img_id, formats in existing:
        refs = {}
        for format_id, (filename, size) in formats.items():
            refs[format_id] = ExistingFormatRef(
                path=f":iPod_Control:Artwork:{filename}", ithmb_offset=0, size=size,
                width=8, height=8, ithmb_filename=filename)
        entries[img_id] = {"formats": refs, "src_img_size": 0}
        existing_art[img_id] = entries[img_id]

    decisions = {}
    for key, img_id in preserved:
        track_id = img_id
        decisions[track_id] = TrackArtworkDecision(
            db_track_id=track_id, kind=ArtworkDecisionKind.PRESERVE_EXISTING,
            asset_ref=ArtworkAssetRef("pc", key), existing_entry=entries[img_id])

    new_artwork = {}
    for index, (format_id, size) in enumerate(additions):
        new_artwork[ArtworkAssetRef("pc", f"new{index}")] = ArtworkPayload(
            formats={format_id: EncodedFormatPayload(
                data=b"\0" * size, width=8, height=8, size=size, stride_pixels=8)},
            src_img_size=0)

    # The reference has no explicit budget argument; replicate its constant.
    import iopenpod.artworkdb_writer.artwork_writer as writer_module
    original = writer_module.ITHMB_MAX_SIZE_BYTES
    writer_module.ITHMB_MAX_SIZE_BYTES = max_bytes
    try:
        rewrite_filenames, writable_start_indices = select_plan(existing_art, decisions, new_artwork)
    except RuntimeError:
        return {"ok": False, "error": "too_large"}
    finally:
        writer_module.ITHMB_MAX_SIZE_BYTES = original
    return {
        "ok": True,
        "rewrite": {str(key): sorted(value)[0] for key, value in rewrite_filenames.items()},
        "start": {str(key): value for key, value in writable_start_indices.items()},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()

    from iopenpod.artworkdb_writer.artwork_types import (
        ArtworkPayload, EncodedFormatPayload, ExistingFormatRef)
    from iopenpod.artworkdb_writer.artwork_writer import (
        ArtworkAssetRef, ArtworkDecisionKind, TrackArtworkDecision, _select_ithmb_rewrite_plan)

    modules = (ExistingFormatRef, EncodedFormatPayload, ArtworkPayload, ArtworkAssetRef,
               ArtworkDecisionKind, TrackArtworkDecision, _select_ithmb_rewrite_plan)
    rng = random.Random(20261104)
    cases, wanted = [], []
    for _ in range(60):
        tokens, case = build_case(rng)
        cases.append(tokens)
        wanted.append(expected(modules, case))

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True)), "--probe"],
                         input="\n".join(cases) + "\n", capture_output=True, text=True,
                         encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.removesuffix("\n").split("\n")
    assert len(lines) == len(wanted), (len(lines), len(wanted))
    for index, (line, want) in enumerate(zip(lines, wanted, strict=True)):
        actual = json.loads(line)
        for key, value in want.items():
            assert actual.get(key) == value, (index, key, actual.get(key), value, cases[index])
    print(json.dumps({"ok": True, "shard_cases": len(cases)}, indent=2))


if __name__ == "__main__":
    main()
