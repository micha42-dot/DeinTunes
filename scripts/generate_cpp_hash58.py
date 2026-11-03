"""Freeze HASH58 tables and offsets from the retained iOpenPod reference."""

import argparse
import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.itunesdb_writer import hash58

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    lines = ["// SPDX-License-Identifier: MIT", "// Generated from retained iOpenPod source; see native/LICENSE-iOpenPod.", "#pragma once", "#include <array>", "#include <cstddef>", "#include <cstdint>", "namespace deintunes::ipod::detail {"]
    for path in ("itunesdb_writer/hash58.py", "itunesdb_shared/mhbd_defs.py"):
        source = ROOT / "native/src/iopenpod" / path
        lines.append(f"// Reference SHA256: {hashlib.sha256(source.read_bytes()).hexdigest()}")
    for name in ("TABLE1", "TABLE2", "FIXED"):
        values = getattr(hash58, name)
        lines.append(f"inline constexpr std::array<std::uint8_t, {len(values)}> hash58_{name.lower()} = {{")
        for start in range(0, len(values), 16):
            lines.append("    " + ", ".join(f"0x{value:02x}" for value in values[start : start + 16]) + ",")
        lines.append("};")
    for name in ("OFFSET_DB_ID", "OFFSET_HASH58", "OFFSET_HASHING_SCHEME", "OFFSET_UNK_0x32"):
        lines.append(f"inline constexpr std::size_t hash58_{name.lower()} = {getattr(hash58, name)};")
    lines.extend(["}", ""])
    rendered = "\n".join(lines)
    target = ROOT / "cpp/src/generated_hash58.hpp"
    if args.check:
        if target.read_text(encoding="utf-8") != rendered:
            raise SystemExit("HASH58 constants differ from the reference; regenerate and review")
    else:
        target.write_text(rendered, encoding="utf-8")
    print("HASH58 reference tables and offsets verified")


if __name__ == "__main__":
    main()
