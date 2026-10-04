"""Self-check for tests/crystal_map_check.cpp: tiny synthetic maps must pass or fail like the server.

Usage: python tests/test_crystal_map_check.py <path/to/crystal_map_check.exe>
"""

import struct
import subprocess
import sys
import tempfile
from pathlib import Path

START, END, ESC = 0xFE, 0xFF, 0xFD


def esc(data: bytes) -> bytes:
    return b"".join(bytes([ESC, b]) if b in (START, END, ESC) else bytes([b]) for b in data)


def node(kind: int, props: bytes = b"", *children: bytes) -> bytes:
    return bytes([START, kind]) + esc(props) + b"".join(children) + bytes([END])


def string(text: str | bytes) -> bytes:
    raw = text.encode() if isinstance(text, str) else text
    return struct.pack("<H", len(raw)) + raw


def build_map(item_attrs: bytes = b"", tile_props: bytes = b"\x09\x64\x00", waypoints: bool = True) -> bytes:
    header = struct.pack("<IHHII", 4, 256, 256, 4, 4)
    map_attrs = b"\x01" + string("test") + b"\x0b" + string("m-monster.xml") + b"\x0d" + string("m-house.xml")
    item = node(6, struct.pack("<H", 1987) + item_attrs)
    tile = node(5, b"\x10\x10" + tile_props, item)
    area = node(4, struct.pack("<HHB", 0, 0, 7), tile)
    towns = node(12, b"", node(13, struct.pack("<I", 1) + string("Town") + struct.pack("<HHB", 16, 16, 7)))
    children = area + towns + (node(15) if waypoints else b"")
    return b"\x00\x00\x00\x00" + node(0, header, node(2, map_attrs, children))


CASES = {
    "valid": (build_map(), None),
    "classic item attributes": (build_map(b"\x04" + struct.pack("<H", 1000) + b"\x06" + string("hi") + b"\x0f\x05"), None),
    "missing waypoints node": (build_map(waypoints=False), "Could not read waypoints node."),
    "attribute map (128)": (build_map(b"\x80" + struct.pack("<H", 0)), "Could not end node."),
    "tier attribute (41)": (build_map(b"\x29\x01"), "Could not end node."),
    "compact item before tile flags": (build_map(tile_props=b"\x09\x64\x00\x03" + struct.pack("<I", 1)), "Could not end node."),
    # The server copies string bodies raw, so the escape byte desynchronizes the cursor.
    "escaped byte in string": (build_map(b"\x06" + string(b"\xfe")), "Could not read item node."),
}


def main() -> int:
    checker = sys.argv[1]
    failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        for name, (data, expected_error) in CASES.items():
            path = Path(tmp) / "m.otbm"
            path.write_bytes(data)
            out = subprocess.run([checker, str(path)], capture_output=True, text=True).stdout
            ok = out.startswith("OK") if expected_error is None else (out.startswith("FAIL") and expected_error in out)
            failed += not ok
            print(f"{'pass' if ok else 'FAIL'}  {name}: {out.splitlines()[0] if out else '<no output>'}")
    print(f"{len(CASES) - failed}/{len(CASES)} cases behave like the server")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
