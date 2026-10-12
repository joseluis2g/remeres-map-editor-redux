"""Checks that a map and its companion XML files load in Crystal Server.

Runs tests/crystal_map_check.cpp (a port of the server's OTBM loader) on the map, then validates
the monster, npc, house and zone XML files named in the OTBM header the way the server reads them
(src/creatures/*/spawns, src/map/house/house.cpp, src/game/zones/zone.cpp).

Usage: python tools/crystal_map_check.py <map.otbm> --checker path/to/crystal_map_check.exe
Exit code 0 when the server would load everything, 1 otherwise.
"""

import argparse
import json
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

errors: list[str] = []
warnings: list[str] = []

# Counts that depend on how the editor lays out the file, not on map content
LAYOUT_KEYS = ("version", "size", "items_version", "descriptions", "tile_areas", "empty_tiles")


def load_root(path: Path, expected: str):
    try:
        root = ET.parse(path).getroot()
    except (OSError, ET.ParseError) as exc:
        errors.append(f"{path.name}: cannot be parsed ({exc})")
        return None
    if root.tag != expected:
        errors.append(f"{path.name}: root is <{root.tag}>, server expects <{expected}>")
        return None
    return root


def check_spawns(path: Path, root_tag: str, creature_tag: str) -> int:
    root = load_root(path, root_tag)
    if root is None:
        return 0
    loaded = 0
    for spawn in root:
        if not all(spawn.get(a) is not None for a in ("centerx", "centery", "centerz")):
            warnings.append(f"{path.name}: spawn without center position")
        creatures = [c for c in spawn if c.tag.lower() == creature_tag]
        if not creatures:
            warnings.append(f"{path.name}: spawn at {spawn.get('centerx')},{spawn.get('centery')} has no {creature_tag}")
        for creature in creatures:
            if not creature.get("name"):
                warnings.append(f"{path.name}: {creature_tag} without name is skipped")
                continue
            spawntime = creature.get("spawntime")
            if creature_tag == "npc" and not (spawntime and spawntime.isdigit() and 1 <= int(spawntime) <= 86400):
                errors.append(f"{path.name}: npc '{creature.get('name')}' spawntime={spawntime!r} is skipped (server needs 1..86400)")
                continue
            if spawntime is None:
                warnings.append(f"{path.name}: {creature_tag} '{creature.get('name')}' without spawntime uses the default")
            loaded += 1
    return loaded


def check_houses(path: Path, otbm_house_ids: set[int]) -> int:
    root = load_root(path, "houses")
    if root is None:
        return 0
    loaded = 0
    for house in root:
        house_id = house.get("houseid")
        if not house_id or not house_id.isdigit() or int(house_id) not in otbm_house_ids:
            errors.append(f"{path.name}: house {house_id!r} has no house tiles; the server stops reading houses here")
            break
        if house.get("clientid") is None:
            warnings.append(f"{path.name}: house {house_id} has no clientid")
        loaded += 1
    return loaded


def check_zones(path: Path, otbm_zone_ids: set[int]) -> int:
    root = load_root(path, "zones")
    if root is None:
        return 0
    defined = set()
    for zone in root:
        if zone.get("name") == "default":
            errors.append(f"{path.name}: zone name 'default' is reserved")
        zone_id = zone.get("zoneid", "")
        if zone_id.isdigit():
            defined.add(int(zone_id))
    for missing in sorted(otbm_zone_ids - defined):
        warnings.append(f"{path.name}: zone id {missing} is used by tiles but has no name")
    return len(defined)


def analyze(map_path: Path, checker: Path, quiet: bool = False) -> dict[str, str] | None:
    """Returns every key=value count from the OTBM summary and the XML checks, or None if the OTBM fails."""
    result = subprocess.run([str(checker), str(map_path)], capture_output=True, text=True)
    lines = result.stdout.strip().splitlines()
    if result.returncode != 0:
        print(result.stdout.strip() or result.stderr.strip())
        return None
    info = json.loads(lines[-1])

    world = map_path.parent
    files = {
        "monster_file": lambda p: f"monsters={check_spawns(p, 'monsters', 'monster')}",
        "npc_file": lambda p: f"npcs={check_spawns(p, 'npcs', 'npc')}",
        "house_file": lambda p: f"houses_xml={check_houses(p, set(info['house_ids']))}",
        "zone_file": lambda p: f"zones_xml={check_zones(p, set(info['zone_ids']))}",
    }
    summary = []
    for key, check in files.items():
        name = info[key]
        if not name:
            errors.append(f"OTBM header has no {key.replace('_', ' ')} attribute")
            continue
        path = world / name
        if not path.is_file():
            errors.append(f"{key.replace('_', ' ')} '{name}' does not exist next to the map")
            continue
        summary.append(check(path))
    summary_lines = lines[:-1] + ["XML " + " ".join(summary)]
    if not quiet:
        print("\n".join(summary_lines))
    return dict(token.split("=", 1) for line in summary_lines for token in line.split() if "=" in token)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("map", type=Path)
    parser.add_argument("--checker", type=Path, required=True, help="crystal_map_check.exe built from tests/crystal_map_check.cpp")
    parser.add_argument("--compare", type=Path, help="reference map (e.g. the original); every count must match")
    args = parser.parse_args()

    stats = analyze(args.map, args.checker)
    if stats is None:
        print("RESULT: FAIL")
        return 1

    if args.compare:
        own_errors, own_warnings = len(errors), len(warnings)
        reference = analyze(args.compare, args.checker, quiet=True)
        del errors[own_errors:], warnings[own_warnings:]
        if reference is None:
            errors.append(f"reference map {args.compare} does not load")
        else:
            for key in sorted(reference.keys() | stats.keys()):
                if key not in LAYOUT_KEYS and reference.get(key) != stats.get(key):
                    errors.append(f"round-trip mismatch: {key}={stats.get(key)} (reference {reference.get(key)})")

    for message in warnings[:20]:
        print(f"warning: {message}")
    if len(warnings) > 20:
        print(f"warning: ... {len(warnings) - 20} more")
    for message in errors:
        print(f"ERROR: {message}")
    print("RESULT: " + ("FAIL" if errors else "OK"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
