#!/usr/bin/env python3
"""Extract the Cyclopedia map area catalogue from a Tibia client.

The modern client ships protobuf assets plus LZMA rasters next to
`catalog-content.json`:

  map-*.dat             map areas (cities, regions, sub-areas) and map file index
  staticmapdata-*.dat   static map/house layouts with positions and tiles
  subarea-*.bmp.lzma    per-sub-area footprint mask, geo-referenced
  minimap-64-*.bmp.lzma 1024x1024 minimap tile, 64 tiles per side

This tool reads them without a .proto and writes JSON summaries, including the
sub-area masks as run-length spans. The client assets are CipSoft property:
keep the output local, do not commit it.
"""

import argparse
import json
import lzma
import struct
import sys
from pathlib import Path

# Every .bmp.lzma carries a 32-byte header, then a 13-byte LZMA1 properties
# block (props byte, u32 dictionary size, u64 raw size), then the raw stream.
ASSET_HEADER = 32
LZMA_HEADER = 13


def read_varint(data, offset):
    value = 0
    shift = 0
    while True:
        byte = data[offset]
        offset += 1
        value |= (byte & 0x7F) << shift
        if not byte & 0x80:
            return value, offset
        shift += 7


def fields(data):
    offset = 0
    result = []
    while offset < len(data):
        key, offset = read_varint(data, offset)
        number, kind = key >> 3, key & 7
        if kind == 0:
            value, offset = read_varint(data, offset)
        elif kind == 2:
            length, offset = read_varint(data, offset)
            value = data[offset:offset + length]
            offset += length
        elif kind == 5:
            value = data[offset:offset + 4]
            offset += 4
        elif kind == 1:
            value = data[offset:offset + 8]
            offset += 8
        else:
            raise ValueError(f"unsupported protobuf wire type {kind} at {offset}")
        result.append((number, kind, value))
    return result


def one(data, number, kind):
    for n, k, v in fields(data):
        if n == number and k == kind:
            return v
    return None


def all_values(data, number, kind):
    return [v for n, k, v in fields(data) if n == number and k == kind]


def parse_area(blob):
    area = {
        "id": one(blob, 1, 0),
        "name": one(blob, 2, 2).decode("utf-8", "replace"),
        "kind": one(blob, 3, 0),
        "flag": one(blob, 6, 0),
        "children": all_values(blob, 4, 0),
        "center": None,
    }
    center = one(blob, 5, 2)
    if center is not None:
        area["center"] = {
            "x": one(center, 1, 0),
            "y": one(center, 2, 0),
            "z": one(center, 3, 0),
        }
    return area


def parse_position(blob):
    if blob is None:
        return None
    return {"x": one(blob, 1, 0), "y": one(blob, 2, 0), "z": one(blob, 3, 0)}


def parse_map_file(blob):
    """Top-level field 3. type 0 = sub-area mask, 1 = satellite, 2 = minimap tile."""
    return {
        "type": one(blob, 1, 0),
        "position": parse_position(one(blob, 2, 2)),
        "file": one(blob, 3, 2).decode("utf-8", "replace"),
        "width": one(blob, 4, 0),
        "height": one(blob, 5, 0),
        "subarea": one(blob, 6, 0),
    }


def parse_map_asset(path):
    data = path.read_bytes()
    areas = [parse_area(blob) for n, k, blob in fields(data) if n == 1 and k == 2]
    files = [parse_map_file(blob) for n, k, blob in fields(data) if n == 3 and k == 2]
    by_id = {area["id"]: area for area in areas}
    parents = {}
    for area in areas:
        for child in area["children"]:
            parents.setdefault(child, []).append(area["id"])
    roots = [area["id"] for area in areas if area["id"] not in parents]
    return {
        "source": path.name,
        "count": len(areas),
        "roots": roots,
        "areas": areas,
        "parents": {str(k): v for k, v in parents.items()},
        "files": files,
    }


def decode_bmp_lzma(path):
    """Decode a client .bmp.lzma into (width, height, rgba bytes, stride)."""
    raw = path.read_bytes()
    stream = raw[ASSET_HEADER:]
    props = stream[0]
    dict_size = struct.unpack("<I", stream[1:5])[0]
    lc, lp, pb = props % 9, (props // 9) % 5, props // 45
    filters = [{"id": lzma.FILTER_LZMA1, "dict_size": dict_size, "lc": lc, "lp": lp, "pb": pb}]
    bmp = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=filters).decompress(stream[LZMA_HEADER:])
    if bmp[:2] != b"BM":
        raise ValueError(f"{path.name}: not a BMP after decompression")
    offset = struct.unpack("<I", bmp[10:14])[0]
    width, height = struct.unpack("<ii", bmp[18:26])
    bpp = struct.unpack("<H", bmp[28:30])[0]
    if bpp != 32:
        raise ValueError(f"{path.name}: unsupported bpp {bpp}")
    stride = width * 4
    return width, abs(height), bmp, offset, stride, height < 0


def mask_spans(path):
    """Horizontal runs of set pixels, in world orientation (y grows down)."""
    width, height, bmp, offset, stride, top_down = decode_bmp_lzma(path)
    spans = []
    covered = 0
    for row in range(height):
        source = row if top_down else height - 1 - row
        base = offset + source * stride
        x = 0
        while x < width:
            if not any(bmp[base + x * 4:base + x * 4 + 4]):
                x += 1
                continue
            start = x
            while x < width and any(bmp[base + x * 4:base + x * 4 + 4]):
                x += 1
            spans.append([row, start, x - start])
            covered += x - start
    return width, height, spans, covered


def extract_masks(map_files, assets, out):
    masks = []
    for entry in map_files:
        if entry["type"] != 0 or entry["position"] is None:
            continue
        path = assets / entry["file"]
        width, height, spans, covered = mask_spans(path)
        masks.append({
            "area": entry["subarea"],
            "x": entry["position"]["x"],
            "y": entry["position"]["y"],
            "z": entry["position"]["z"],
            "width": width,
            "height": height,
            "tiles": covered,
            "spans": spans,
        })
    (out / "cyclopedia-area-masks.json").write_text(json.dumps({
        "count": len(masks),
        "spans": sum(len(m["spans"]) for m in masks),
        "masks": masks,
    }, separators=(",", ":")), encoding="utf-8")
    return masks


def parse_static_entry(blob):
    entry = {"id": one(blob, 1, 0), "position": None, "size": None}
    layout = one(blob, 2, 2)
    if layout is None:
        return entry
    position = one(layout, 1, 2)
    if position is not None:
        entry["position"] = {
            "x": one(position, 1, 0),
            "y": one(position, 2, 0),
            "z": one(position, 3, 0),
        }
    size = one(layout, 2, 2)
    if size is not None:
        entry["size"] = {
            "x": one(size, 1, 0),
            "y": one(size, 2, 0),
            "z": one(size, 3, 0),
        }
    objects = one(layout, 3, 2)
    if objects is not None:
        entry["object_bytes"] = len(objects)
    return entry


def parse_static_asset(path):
    data = path.read_bytes()
    entries = [parse_static_entry(blob) for n, k, blob in fields(data) if n == 1 and k == 2]
    return {"source": path.name, "count": len(entries), "entries": entries}


def find_asset(assets, prefix):
    matches = sorted(assets.glob(prefix))
    if not matches:
        raise SystemExit(f"missing {prefix} in {assets}")
    return matches[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", required=True, help="Tibia client directory")
    parser.add_argument("--out", required=True, help="output directory")
    args = parser.parse_args()

    client = Path(args.client)
    assets = client / "assets"
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)

    map_asset = find_asset(assets, "map-*.dat")
    static_asset = find_asset(assets, "staticmapdata-*.dat")

    areas = parse_map_asset(map_asset)
    (out / "cyclopedia-areas.json").write_text(json.dumps(areas, indent=2), encoding="utf-8")

    static = parse_static_asset(static_asset)
    (out / "static-map.json").write_text(json.dumps(static, indent=2), encoding="utf-8")

    masks = extract_masks(areas["files"], assets, out)

    named = sum(1 for area in areas["areas"] if area["kind"] == 1)
    sub = sum(1 for area in areas["areas"] if area["kind"] == 2)
    print(f"areas: {areas['count']} (regions {named}, sub-areas {sub}, roots {len(areas['roots'])})")
    print(f"static entries: {static['count']}")
    print(f"masks: {len(masks)} covering {sum(m['tiles'] for m in masks)} tiles")
    print(f"wrote {out / 'cyclopedia-areas.json'}")
    print(f"wrote {out / 'static-map.json'}")
    print(f"wrote {out / 'cyclopedia-area-masks.json'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
