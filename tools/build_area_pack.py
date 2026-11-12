#!/usr/bin/env python3
"""Build the server-side area pack from the Cyclopedia mask extraction.

Input:  cyclopedia-areas.json + cyclopedia-area-masks.json produced by
        extract_cyclopedia.py from a Tibia client.
Output: world-areas.json, page-aligned (256x256) horizontal runs of area ids.

The pack is the runtime source for:
  - discovery: which sub-area a tile belongs to
  - floor reset policy: city vs open world
  - Cyclopedia UI: area catalogue with ids that match the client

Layout of world-areas.json:

  {
    "version": 1,
    "cell": 256,
    "areas": [ {id, main, name, city, z, tiles} ],
    "pages": [ {x, y, z, runs: [x_local, y_local, length, area_id, ...]} ]
  }

Pages are sparse: only pages with at least one run are emitted, and each page
holds a flat run array. A client-side index expands a page to a 256x256 id grid
on demand, which turns a lookup into a single array read.

Client assets are CipSoft property. The output is derived data: keep it local.
"""

import argparse
import json
from pathlib import Path

CELL = 256

# Names that mark a footprint as an urban area for the floor reset policy.
CITY_TOKENS = ("city", "castle", "centre", "center", "town", "village")


def load(path):
    return json.loads(Path(path).read_text(encoding="utf-8"))


def classify(name):
    lowered = name.lower()
    return any(token in lowered for token in CITY_TOKENS)


def build(masks_doc, areas_doc):
    areas = {area["id"]: area for area in areas_doc["areas"]}
    parents = areas_doc["parents"]
    main_of = {}
    for child, owners in parents.items():
        main_of[int(child)] = owners[0] if owners else None

    pages = {}
    catalogue = []
    occupied = {}

    for mask in masks_doc["masks"]:
        area_id = mask["area"]
        info = areas.get(area_id, {})
        name = info.get("name", f"area {area_id}")
        main_id = main_of.get(area_id)
        entry = {
            "id": area_id,
            "main": main_id,
            "name": name,
            "city": classify(name),
            "z": mask["z"],
            "tiles": mask["tiles"],
        }
        catalogue.append(entry)

        for row, x0, length in mask["spans"]:
            world_y = mask["y"] + row
            start = mask["x"] + x0
            cursor = start
            end = start + length
            while cursor < end:
                page_x = cursor - cursor % CELL
                page_end = page_x + CELL
                chunk_end = min(end, page_end)
                key = (page_x, world_y - world_y % CELL)
                bucket = pages.setdefault(key, [])
                bucket.append([cursor - page_x, world_y - key[1], chunk_end - cursor, area_id])
                for x in range(cursor, chunk_end):
                    occupied[(x, world_y)] = occupied.get((x, world_y), 0) + 1
                cursor = chunk_end

    overlaps = sum(1 for count in occupied.values() if count > 1)
    page_list = [
        {"x": x, "y": y, "z": 7, "runs": [value for run in sorted(runs) for value in run]}
        for (x, y), runs in sorted(pages.items())
    ]
    catalogue.sort(key=lambda item: item["id"])
    return {
        "version": 1,
        "cell": CELL,
        "areas": catalogue,
        "pages": page_list,
    }, overlaps


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--areas", required=True, help="cyclopedia-areas.json")
    parser.add_argument("--masks", required=True, help="cyclopedia-area-masks.json")
    parser.add_argument("--out", required=True, help="output directory")
    args = parser.parse_args()

    pack, overlaps = build(load(args.masks), load(args.areas))
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    path = out / "world-areas.json"
    path.write_text(json.dumps(pack, separators=(",", ":")), encoding="utf-8")

    tiles = sum(area["tiles"] for area in pack["areas"])
    cities = sum(1 for area in pack["areas"] if area["city"])
    runs = sum(len(page["runs"]) // 4 for page in pack["pages"])
    print(f"areas: {len(pack['areas'])} (city-tagged {cities})")
    print(f"pages: {len(pack['pages'])}  runs: {runs}  tiles: {tiles}")
    print(f"overlapping tiles: {overlaps}")
    print(f"wrote {path} ({path.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
