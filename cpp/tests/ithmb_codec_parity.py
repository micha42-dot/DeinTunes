"""Compare strict native ITHMB rasters with the real Python/Pillow/NumPy codecs."""

import argparse
import json
import os
import random
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    import numpy as np
    from iopenpod.artworkdb_writer.ithmb_codecs import (
        _rgb555_to_rgb,
        _rgb565_to_rgb,
        decode_pixels_for_format,
        encode_image_for_format,
    )
    from iopenpod.device.artwork_presets import ARTWORK_FORMATS_BY_ID, NANO_7G_COVER_ART_OVERRIDES, ArtworkFormat
    from PIL import Image

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    rng = random.Random(261102)
    commands, expected = [], []
    counts = {"registry": 0, "encode": 0, "decode": 0, "reject": 0}

    def add(command, wanted, kind):
        commands.append(command)
        expected.append(wanted)
        counts[kind] += 1

    def reference_decode(frame, pf, w, h, stride, bottom):
        rotated = pf == "RGB565_BE_90"
        rows = (w if rotated else h) + bottom
        if pf.startswith("RGB") or pf == "REC_RGB555_LE":
            be = pf in ("RGB565_BE", "RGB565_BE_90", "RGB555_BE")
            words = np.frombuffer(frame, dtype=">u2" if be else "<u2").reshape((rows, stride))
            visible = words[:w, :h] if rotated else words[:h, :w]
            rgb = _rgb555_to_rgb(visible) if "555" in pf else _rgb565_to_rgb(visible)
            if rotated:
                rgb = np.rot90(rgb, k=1)
            return np.ascontiguousarray(rgb).tobytes()
        # Isolate the actual YUV codec from TV-layout heuristics and photo crops.
        # An explicit test format uses the exact stored raster geometry.
        stored_w, stored_h = (w, h) if pf == "I420_LE" else (stride, rows)
        definition = ArtworkFormat(60000, stored_w, stored_h, stored_w * 2, pf, "cover", "Explicit test raster")
        image = decode_pixels_for_format(60000, frame, stored_w, stored_h, fmt_override=definition)
        assert image is not None
        return np.ascontiguousarray(np.asarray(image)[:h, :w]).tobytes()

    def compare(fmt, rgb, stride=None, bottom=0):
        pf, w, h = fmt.pixel_format, fmt.width, fmt.height
        image = Image.frombytes("RGB", (w, h), rgb)
        stride = stride if stride is not None else max(w, fmt.row_bytes // 2)
        if pf == "I420_LE":
            stride = w
        if pf == "RGB565_BE_90":
            stride = max(stride, h)
        # UYVY's legacy encoder emits tightly packed rows even when row_bytes
        # requests padding. Pad those stored bytes explicitly for the strict API.
        payload = encode_image_for_format(image, fmt.format_id, fmt_override=fmt)
        frame = payload.data
        row_width = h if pf == "RGB565_BE_90" else w
        base_stride = max(w, fmt.row_bytes // 2, row_width) if pf != "UYVY" else w
        if pf != "I420_LE":
            rows = w if pf == "RGB565_BE_90" else h
            packed = np.frombuffer(frame, dtype=np.uint8).reshape((rows, base_stride * 2))
            assert stride >= base_stride
            frame = np.pad(packed, ((0, bottom), (0, (stride - base_stride) * 2)), mode="constant").tobytes()
        layout = f"{pf} {w} {h} {stride} {bottom}"
        add(f"ithmb-encode {rgb.hex()} {layout}", {"ok": True, "encoded": frame.hex(), "frame_size": len(frame)}, "encode")
        decoded = reference_decode(frame, pf, w, h, stride, bottom)
        add(f"ithmb-decode {frame.hex()} {layout}", {"ok": True, "encoded": decoded.hex(), "frame_size": len(frame)}, "decode")
        return frame, decoded

    rotated_legacy_discrepancies = 0
    for profile, formats in (("global", sorted(ARTWORK_FORMATS_BY_ID.values(), key=lambda fmt: fmt.format_id)), ("nano7", NANO_7G_COVER_ART_OVERRIDES)):
        entries = []
        for fmt in formats:
            frame_size = None
            if fmt.pixel_format != "JPEG":
                rgb = rng.randbytes(fmt.width * fmt.height * 3)
                frame, decoded = compare(fmt, rgb)
                frame_size = len(frame)
                if fmt.pixel_format == "RGB565_BE_90":
                    legacy = decode_pixels_for_format(fmt.format_id, frame, fmt.width, fmt.height, fmt_override=fmt)
                    if legacy is None or legacy.size != (fmt.width, fmt.height) or legacy.tobytes() != decoded:
                        rotated_legacy_discrepancies += 1
            entries.append([fmt.format_id, fmt.width, fmt.height, fmt.row_bytes, fmt.pixel_format, fmt.role, fmt.description, fmt.pixel_format != "JPEG", frame_size])
        add(f"ithmb-formats {profile}", {"ok": True, "formats": entries}, "registry")
    assert rotated_legacy_discrepancies > 0, "The known rotated-padding regression vector no longer exercises the legacy decoder issue"

    formats = ("RGB565_LE", "RGB565_BE", "RGB565_BE_90", "RGB555_LE", "RGB555_BE", "REC_RGB555_LE", "UYVY", "I420_LE")
    for pf in formats:
        for w, h in ((1, 1), (2, 2), (3, 2), (2, 3), (17, 13), (56, 56), (128, 128)):
            if pf == "UYVY" and w % 2 or pf == "I420_LE" and (w % 2 or h % 2):
                continue
            fmt = ArtworkFormat(60000, w, h, w * 2, pf)
            rgb = rng.randbytes(w * h * 3)
            compare(fmt, rgb)
            if pf != "I420_LE":
                compare(fmt, rgb, max(w, h if pf == "RGB565_BE_90" else 0) + (2 if pf == "UYVY" else 3), bottom=2)
        # Every grayscale value, primary colors and chroma saturation edges.
        gray = bytes(channel for value in range(256) for channel in (value, value, value))
        compare(ArtworkFormat(60000, 16, 16, 32, pf), gray)

    # Dense float32 coefficient/truncation boundary tests: all R/B values at
    # seven G levels, for packed and planar YUV. No fuzzy pixel tolerance.
    for green in (0, 1, 16, 127, 128, 254, 255):
        rgb = bytes(channel for red in range(256) for blue in range(256) for channel in (red, green, blue))
        for pf in ("UYVY", "I420_LE"):
            compare(ArtworkFormat(60000, 256, 256, 512, pf), rgb)
    for _ in range(160):
        pf = rng.choice(formats)
        w, h = (2, 2) if pf == "I420_LE" else (2, 3)
        compare(ArtworkFormat(60000, w, h, w * 2, pf), rng.randbytes(w * h * 3))

    # Decode arbitrary device bytes too: all 65,536 U/V pairs at five luma
    # levels, including values outside the encoder's studio-range output.
    u = np.repeat(np.arange(256, dtype=np.uint8), 256)
    v = np.tile(np.arange(256, dtype=np.uint8), 256)
    for luma in (0, 16, 128, 235, 255):
        packed = np.empty((65536, 4), dtype=np.uint8)
        packed[:, 0] = u
        packed[:, 1] = luma
        packed[:, 2] = v
        packed[:, 3] = 255 - luma
        planar = bytes([luma]) * (512 * 512) + u.tobytes() + v.tobytes()
        for pf, frame, w, h in (("UYVY", packed.tobytes(), 512, 256), ("I420_LE", planar, 512, 512)):
            decoded = reference_decode(frame, pf, w, h, w, 0)
            add(f"ithmb-decode {frame.hex()} {pf} {w} {h} {w} 0", {"ok": True, "encoded": decoded.hex(), "frame_size": len(frame)}, "decode")

    for layout in ("RGB565_LE 0 2 0 0", "RGB565_LE 2 2 1 0", "RGB565_BE_90 2 4 2 0", "RGB565_LE 65535 65535 0 0",
                   "RGB565_LE 1 1 4294967295 4294967295", "UYVY 3 2 0 0", "UYVY 2 2 3 0", "I420_LE 2 3 0 0", "I420_LE 2 2 4 0",
                   "I420_LE 2 2 2 1", "JPEG 2 2 0 0", "UNKNOWN 2 2 0 0"):
        for operation in ("encode", "decode"):
            add(f"ithmb-{operation} - {layout}", {"ok": False}, "reject")
    for raw in (b"", b"\x00" * 7, b"\x00" * 9):
        add(f"ithmb-decode {raw.hex() or '-'} RGB565_LE 2 2 0 0", {"ok": False}, "reject")

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.removesuffix("\n").split("\n")
    assert len(lines) == len(expected), (len(lines), len(expected))
    for index, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            assert actual.get(key) == value, (index, commands[index].split(" ", 1)[0], key, str(actual.get(key))[:160], str(value)[:160], actual.get("error"))
    print(json.dumps({"ok": True, "ithmb_cases": len(commands), "counts": counts, "format_entries": 49, "rotated_legacy_discrepancies": rotated_legacy_discrepancies, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
