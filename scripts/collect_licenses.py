"""Bundle actual installed runtime license texts for the offline About dialog."""
from importlib.metadata import distribution
import json
from pathlib import Path
import re
import sys

from packaging.requirements import Requirement
from packaging.utils import canonicalize_name

ROOT = Path(__file__).resolve().parent.parent
DESTINATION = ROOT / "native/src/iopenpod/assets/licenses"


def read_text(path):
    data = Path(path).read_bytes()
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError:
        return data.decode("cp1252")


def main():
    sys.path.insert(0, str(ROOT / "native/src"))
    from iopenpod.infrastructure.version import get_version
    DESTINATION.mkdir(parents=True, exist_ok=True)
    manifest = json.loads((ROOT / "native/upstream-manifest.json").read_text(encoding="utf-8"))
    entries = [{"name": "DeinTunes", "version": get_version(), "license": "MIT", "file": "deintunes.txt"},
               {"name": "iOpenPod", "version": manifest["version"], "license": "MIT", "file": "iopenpod.txt"}]
    (DESTINATION / "deintunes.txt").write_text(read_text(ROOT / "LICENSE"), encoding="utf-8")
    (DESTINATION / "iopenpod.txt").write_text(read_text(ROOT / "native/LICENSE-iOpenPod"), encoding="utf-8")
    pending = [Requirement(line).name for line in (ROOT / "native/requirements.txt").read_text().splitlines() if line and not line.startswith("#")]
    seen = set()
    while pending:
        name = pending.pop(0)
        key = canonicalize_name(name)
        if key in seen:
            continue
        seen.add(key)
        dist = distribution(name)
        for raw in dist.requires or ():
            req = Requirement(raw)
            if req.marker is None or req.marker.evaluate({"extra": ""}):
                pending.append(req.name)
        texts = []
        for file in sorted(dist.files or (), key=str):
            if (re.match(r"^(license|copying|notice|authors)(\b|[._-])", file.name, re.I)
                    and file.suffix not in (".py", ".pyc")):
                path = dist.locate_file(file)
                if path.is_file():
                    texts.append(f"{file}\n\n{read_text(path)}")
        license_name = dist.metadata.get("License-Expression") or dist.metadata.get("License") or ""
        if not license_name:
            classifiers = [item.split(" :: ")[-1] for item in dist.metadata.get_all("Classifier", []) if item.startswith("License ::")]
            license_name = ", ".join(classifiers) or "Siehe Lizenztext / Paketmetadaten"
        license_name = license_name.splitlines()[0][:120]
        filename = key + ".txt"
        if not texts:
            # Preserve the actual distribution metadata rather than inventing terms.
            texts = [dist.read_text("METADATA") or "Keine Lizenzdatei in dieser Distribution enthalten."]
        (DESTINATION / filename).write_text("\n\n".join(texts), encoding="utf-8")
        entries.append({"name": dist.metadata["Name"], "version": dist.version, "license": license_name, "file": filename})
    python_license = Path(sys.base_prefix) / "LICENSE.txt"
    if not python_license.is_file():
        python_license = Path(sys.base_prefix) / "LICENSE"
    (DESTINATION / "python.txt").write_text(read_text(python_license), encoding="utf-8")
    entries.append({"name": "Python", "version": sys.version.split()[0], "license": "PSF License", "file": "python.txt"})
    catalog = {"upstream": {key: manifest[key] for key in ("version", "origin", "commit")}, "components": entries}
    (DESTINATION / "catalog.json").write_text(json.dumps(catalog, indent=2, ensure_ascii=False), encoding="utf-8")
    print(f"Bundled license notices for {len(entries)} components.")


if __name__ == "__main__":
    main()
