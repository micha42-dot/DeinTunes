"""Byte-level comparison of local M3U editing against the retained reference.

Python's ``edit_m3u`` and the native ``edit_m3u`` run on identical fixtures; the
resulting file bytes and the returned entry lists must match exactly.
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def run_probe(executable: Path, *arguments) -> list[str]:
    result = subprocess.run([str(executable), "--probe", *map(str, arguments)],
                            capture_output=True, text=True, encoding="utf-8", timeout=120)
    assert result.returncode == 0, result.stderr
    return result.stdout.splitlines()


def normalized(entries: list[str]) -> list[str]:
    return [str(Path(entry)) for entry in entries]


def main():
    from iopenpod.application.m3u_edit import edit_m3u
    from iopenpod.sync.playlist_parser import parse_playlist, resolve_existing_playlist_path

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)

    with tempfile.TemporaryDirectory(prefix="deintunes-m3u-") as folder:
        base = Path(folder)
        media = base / "media"
        media.mkdir()
        first = media / "Erste.mp3"
        second = media / "Zweite.mp3"
        third = media / "Dritte Ü.mp3"
        for file in (first, second, third):
            file.write_bytes(b"audio")

        uri = first.as_uri()
        fixtures = {
            # CRLF, an EXTINF group, a stream and a removable entry.
            "crlf.m3u": (
                b"#EXTM3U\r\n#EXTINF:123,Erste\r\n" + str(first).encode() + b"\r\n"
                b"http://example.invalid/stream.mp3\r\n" + str(second).encode() + b"\r\n"),
            # Relative entry inside the playlist folder, LF, no trailing newline.
            "relative.m3u8": b"#EXTM3U\nmedia/Erste.mp3",
            # UTF-8 BOM plus a relative entry with an umlaut.
            "bom.m3u8": b"\xef\xbb\xbf#EXTM3U\nmedia/Dritte \xc3\x9c.mp3\n",
            # file:// URI and a quoted path.
            "uris.m3u": (
                b"#EXTM3U\n" + uri.encode() + b'\n"'
                + str(second).replace("\\", "/").encode() + b'"\n'),
            # latin-1 comment; the added ASCII name still fits the encoding.
            "latin1.m3u": b"#EXTM3U\n#Kommentar \xe4\n" + str(second).encode() + b"\n",
        }
        edits = {
            "crlf.m3u": ([third], [second]),
            "relative.m3u8": ([second], []),
            "bom.m3u8": ([second], []),
            "uris.m3u": ([third], [second]),
            "latin1.m3u": ([third], []),
        }

        cases = 0
        for name, content in fixtures.items():
            add, remove = edits[name]
            python_file = base / ("python-" + name)
            native_file = base / ("native-" + name)
            python_file.write_bytes(content)
            native_file.write_bytes(content)

            python_entries = normalized(edit_m3u(python_file, add=add, remove=remove))
            native_entries = normalized(
                run_probe(executable, "--edit", native_file,
                          *sum((["--add", path] for path in add), []),
                          *sum((["--remove", path] for path in remove), [])))

            assert native_file.read_bytes() == python_file.read_bytes(), (
                name, "file bytes differ", native_file.read_bytes()[:200], python_file.read_bytes()[:200])
            assert native_entries == python_entries, (name, native_entries, python_entries)

            # Parsing alone must agree too, including streams and missing files.
            assert normalized(run_probe(executable, "--print", native_file)) == \
                normalized(parse_playlist(native_file)[0]), (name, "parse differs")
            cases += 1

        # ── PLS/XSPF parsing and entry resolution must agree as well ──
        xspf = base / "liste.xspf"
        xspf.write_text(
            '<?xml version="1.0" encoding="UTF-8"?>\n'
            '<playlist version="1" xmlns="http://xspf.org/ns/0/">\n'
            "  <trackList>\n"
            f"    <track><location><![CDATA[{first}]]></location></track>\n"
            f"    <track><location>{second.as_uri()}</location></track>\n"
            "    <track><location>http://example.invalid/y.mp3</location></track>\n"
            "  </trackList>\n"
            "</playlist>\n",
            encoding="utf-8")
        pls = base / "liste.pls"
        pls.write_text("[playlist]\nfile2=" + str(second) + "\nFile1=" + str(first) + "\n"
                       "file3=http://example.invalid/x.mp3\n", encoding="utf-8")
        parse_cases = 0
        for playlist in (xspf, pls):
            assert normalized(run_probe(executable, "--print-any", playlist)) == \
                normalized(parse_playlist(playlist)[0]), (playlist.name, "parse differs")
            parse_cases += 1

        for entry in (str(first), f'"{first}"', first.as_uri(), "http://example.invalid/x.mp3",
                      str(base / "missing.mp3")):
            expected = resolve_existing_playlist_path(entry)
            native = (run_probe(executable, "--resolve", entry) or [""])[0].strip()
            assert (None if native == "none" else native) == \
                (str(Path(expected)) if expected else None), (entry, native, expected)
            parse_cases += 1

    print('{"ok": true, "cases": %d, "formats": %d, "reference": "m3u_edit.edit_m3u", '
          '"device_writes": false}' % (cases, parse_cases))


if __name__ == "__main__":
    main()
