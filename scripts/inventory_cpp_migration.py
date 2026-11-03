"""Record the Python reference surface for the C++ port, without importing it."""
import ast
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "native/src/iopenpod"
AREAS = ("device", "itunesdb_shared", "itunesdb_parser", "itunesdb_writer",
         "artworkdb_shared", "artworkdb_parser", "artworkdb_writer", "sqlitedb_writer",
         "sync", "application", "podcasts", "infrastructure")


def main():
    modules = []
    for area in AREAS:
        for path in sorted((SOURCE / area).rglob("*.py")):
            raw = path.read_bytes()
            text = raw.decode("utf-8-sig")
            qt_imports = []
            for node in ast.walk(ast.parse(text)):
                names = ([node.module or ""] if isinstance(node, ast.ImportFrom) else
                         [alias.name for alias in node.names] if isinstance(node, ast.Import) else [])
                qt_imports.extend(name for name in names if name.startswith("PyQt6"))
            modules.append({"path": path.relative_to(ROOT).as_posix(), "area": area,
                            "lines": len(text.splitlines()), "sha256": hashlib.sha256(raw).hexdigest(),
                            "direct_qt_imports": sorted(set(qt_imports))})
    report = {"reference": "Python source snapshot; inventory is not a port-completion claim",
              "module_count": len(modules), "lines": sum(item["lines"] for item in modules),
              "modules_with_direct_qt_imports": sum(bool(item["direct_qt_imports"]) for item in modules),
              "areas": {area: sum(item["area"] == area for item in modules) for area in AREAS},
              "modules": modules}
    target = ROOT / "cpp/migration-inventory.json"
    target.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{report['module_count']} reference modules, {report['lines']} lines, "
          f"{report['modules_with_direct_qt_imports']} modules with direct Qt imports")


if __name__ == "__main__":
    main()
