"""Generate the native device model and cover-art format tables.

The Python reference keeps 210 model rows and 24 per-generation capability
entries. Copying them by hand invites drift, so this script emits one C++
header from the retained modules. Regenerate after changing either table.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "native/src"))

TARGET = ROOT / "cpp/src/generated_device_models.hpp"


def literal(text):
    return '"' + str(text).replace("\\", "\\\\").replace('"', '\\"') + '"'


def main():
    from iopenpod.device.capabilities import _FAMILY_GEN_CAPABILITIES
    from iopenpod.device.models import IPOD_MODELS

    # File order matters: the prefix fallback takes the first matching row, so
    # the table must keep the reference ordering instead of a sorted copy.
    models = list(IPOD_MODELS.items())
    rows, ids = [], []
    for (family, generation), caps in _FAMILY_GEN_CAPABILITIES.items():
        covered = [int(fmt.format_id) for fmt in caps.cover_art_formats]
        rows.append((family, generation, bool(caps.supports_artwork), len(ids), len(covered)))
        ids.extend(covered)
    assert ids, "No cover-art formats were generated"

    out = [
        "// SPDX-License-Identifier: MIT",
        "// Generated from native/src/iopenpod/device/models.py and capabilities.py.",
        "// Regenerate with: .venv\\Scripts\\python.exe scripts/generate_cpp_device_table.py",
        "#pragma once",
        "#include <cstdint>",
        "#include <string_view>",
        "",
        "namespace deintunes::ipod::detail {",
        "// Model number (normalised, e.g. \"MB029\") -> family, generation, capacity, color.",
        "struct DeviceModelRow {",
        "    std::string_view model, family, generation, capacity, color;",
        "};",
        "inline constexpr DeviceModelRow device_models[] = {",
    ]
    for model, (family, generation, capacity, color) in models:
        out.append(
            f"    {{{literal(model)}, {literal(family)}, {literal(generation)}, "
            f"{literal(capacity)}, {literal(color)}}},"
        )
    out += [
        "};",
        "",
        "// Per-generation cover-art support; `first`/`count` slice device_cover_format_ids.",
        "struct DeviceArtworkRow {",
        "    std::string_view family, generation;",
        "    bool supports_artwork;",
        "    std::uint32_t first, count;",
        "};",
        "inline constexpr std::uint32_t device_cover_format_ids[] = {",
    ]
    for start in range(0, len(ids), 16):
        out.append("    " + ", ".join(str(value) for value in ids[start:start + 16]) + ",")
    out += ["};", "inline constexpr DeviceArtworkRow device_artwork_rows[] = {"]
    for family, generation, supported, first, count in rows:
        out.append(
            f"    {{{literal(family)}, {literal(generation)}, "
            f"{'true' if supported else 'false'}, {first}, {count}}},"
        )
    out += ["};", "", "} // namespace deintunes::ipod::detail", ""]

    TARGET.parent.mkdir(parents=True, exist_ok=True)
    TARGET.write_text("\n".join(out), encoding="utf-8", newline="\n")
    print(f"models={len(models)} capabilities={len(rows)} cover_format_ids={len(ids)}")


if __name__ == "__main__":
    main()
