#!/usr/bin/env python3
"""Extract the Cyclopedia map area catalogue from a Tibia client.

The modern client ships two protobuf assets next to `catalog-content.json`:

  map-*.dat             map areas (cities, regions, sub-areas)
  staticmapdata-*.dat   static map/house layouts with positions and tiles

This tool reads them without a .proto and writes JSON summaries. The client
assets are CipSoft property: keep the output local, do not commit it.
"""

import argparse
import json
import sys
from pathlib import Path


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


def parse_map_asset(path):
    data = path.read_bytes()
    areas = [parse_area(blob) for n, k, blob in fields(data) if n == 1 and k == 2]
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
    }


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

    named = sum(1 for area in areas["areas"] if area["kind"] == 1)
    sub = sum(1 for area in areas["areas"] if area["kind"] == 2)
    print(f"areas: {areas['count']} (regions {named}, sub-areas {sub}, roots {len(areas['roots'])})")
    print(f"static entries: {static['count']}")
    print(f"wrote {out / 'cyclopedia-areas.json'}")
    print(f"wrote {out / 'static-map.json'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
