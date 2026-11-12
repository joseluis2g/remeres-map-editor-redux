# Cyclopedia Map (opcode 0xDD) — server implementation map

Scope: Crystal fork at `server/` (protocol 15.30). Read-only investigation.
Legend: `absent` = searched and not found (search string given).

---

## 1. Opcode 0xDD — senders and exact byte layout

All 0xDD senders are in `server/src/server/network/protocol/protocolgame.cpp`.
`enumToValue` is just the enum integer; `CyclopediaMapData_t` is defined at
`server/src/enums/player_cyclopedia.hpp:58-71`:

```
MinimapMarker = 0, DiscoveryData = 1, ActiveRaid = 2, ImminentRaidMainArea = 3,
ImminentRaidSubArea = 4, SetDiscoveryArea = 5, Passage = 6, SubAreaMonsters = 7,
MonsterBestiary = 8, Donations = 9, SetCurrentArea = 10, SetExploringArea = 11
```

Only **six** 0xDD senders exist (`rg -n "0xDD" protocolgame.cpp` → 4261, 4278,
4290, 4315, 4327, 4345).

### 1.1 `sendAddMarker` — sub 0 (MinimapMarker), also legacy pre-15 path
`protocolgame.cpp:4259-4271`

```
u8  0xDD
[u8 sub = 0]        // only when !oldProtocol (line 4263-4265)
pos  addPosition     // 5 bytes: u16 x, u16 y, u8 z
u8  markType
str addString(desc)  // u16 len + bytes
```
C++ wrappers: `Player::sendAddMarker` `player.cpp:8357-8360`; Lua
`player_functions.cpp:4010`. Not Cyclopedia discovery — map pins.

### 1.2 `sendCyclopediaMapSetCurrentArea` — sub 10
`protocolgame.cpp:4273-4282`

```
u8 0xDD, u8 10, u16 areaId
```
Guarded by `!player || oldProtocol`. "areaId" = the **sub-area** id in practice
(Lua passes sub ids, `discovery_system.lua:571,590,598,632,691`).

### 1.3 `sendCyclopediaMapDiscoveryData` — sub 1
`protocolgame.cpp:4284-4307`; layout comment at 4288:

```
u8  0xDD, u8 1
u16 nMain;      nMain   × { u16 areaId, u8 status(0-3), u8 progress(0-100, 0xFF=undiscoverable) }
u16 nDiscovered; nDiscovered × u16 subAreaId
u16 nDiscoverable; nDiscoverable × u16 subAreaId
```
**Guessed/unknown by upstream:** meaning of `status` (only 1 and 3 are ever
emitted, `discovery_system.lua:521`) and whether `progress` is percent or a
0-100 scaled ratio; `0xFF` "undiscoverable" is a client-reader assumption, never
emitted server-side.

### 1.4 `sendCyclopediaMapSetExploringArea` — sub 11
`protocolgame.cpp:4309-4319`

```
u8 0xDD, u8 11, u16 subAreaId     // 0 = none
```

### 1.5 `sendCyclopediaMapDonations` — sub 9
`protocolgame.cpp:4321-4337`

```
u8  0xDD, u8 9
u64 donationGoal
u8  count
count × { u16 areaId, u8 improvedRespawnActive(0/1), u64 donatedAmount }
```
Area ids here are **main** area ids.

### 1.6 `sendCyclopediaMapSetDiscoveryArea` — sub 5
`protocolgame.cpp:4339-4356`; comment at 4343:

```
u8 0xDD, u8 5
u16 areaId
u8  active      // 0/1
u8  poiTarget   // always 7 from Lua
u8  poiCount
poiCount × { addPosition (u16 x,u16 y,u8 z), u8 state }
```
**Guessed:** `poiTarget` semantics (reader offset 0x88 per comment), and
`state` values (server only writes 0/1 = not found/found,
`discovery_system.lua:400`).

### 1.7 Sub-types with no sender at all
`rg -n "ImminentRaid|SubAreaMonsters|ActiveRaid|Passage|MonsterBestiary" src data`
→ only the enum plus unrelated NPC/bestiary matches. Therefore **ActiveRaid (2),
ImminentRaidMainArea (3), ImminentRaidSubArea (4), Passage (6), SubAreaMonsters
(7), MonsterBestiary (8) are absent** (enum-only stubs).

Header declarations: `protocolgame.hpp:366-375` (comment 369 says
"RE'd from summer client"). Character (0xDA) and house-list (0xC7) paths are
separate opcodes (`protocolgame.cpp:4532-4542`, `11772-11774`).

---

## 2. Discovery state: which are real, which are stubs

| sub | sender | triggered by |
|---|---|---|
| 1 DiscoveryData | real, `protocolgame.cpp:4284` | login CreatureEvent `discovery_system.lua:758-769` (`766`); client C2S 0x92 fallback `protocolgame.cpp:4469` |
| 5 SetDiscoveryArea | real, `:4339` | Lua only: `enterSubarea`/`checkViewpoints` `discovery_system.lua:592,661`; GM `/disco` path |
| 10 SetCurrentArea | real, `:4273` | Lua `:571,590,598,632,691` |
| 11 SetExploringArea | real, `:4309` | Lua `:572,591,599,609` |
| 9 Donations | real, `:4321` | login `discovery_system.lua:767`; after donation `protocolgame.cpp:4524` |

Client → server requests: `parseCyclopediaMapAction` is bound to **0x92**
(`protocolgame.cpp:1401-1403`) and **0xDB** (`:1578-1580`), implementation
`:4358-4470`.

- 0xDB action 1 = donation: `u16 areaId, u32 amount, u8 trailing(ignored)`
  (`:4363-4372`), then `handleDiscoveryDonation` `:4472-4530` (money removal
  `:4481`, KV pool write `:4488-4492`, broadcast `:4520-4528`).
- 0x92 payload is parsed as an ad-hoc protobuf-ish tag/varint stream
  (`:4389-4447`); legacy donation is recognised from fields f5+f6 or nested
  {f1,f2} (`:4449-4467`); **any other 0x92 packet is only logged and answered
  with a re-send of the cached DiscoveryData** (`:4469`).
- There is **no "Start Discovering" request handling and no POI-state request**:
  the fork replaced the retail button with automatic entry detection
  (`discovery_system.lua:1-4`).

Discovery state is therefore C++-wired but **Lua-driven**; the only C++ callers
of the discovery senders are:
`Player::sendCyclopediaDiscoveryTest` (`player.cpp:13157-13171`, Lua
`player:sendCyclopediaDiscoveryTest`, `player_functions.cpp:6136-6149`) and the
Lua bindings `sendDiscoveryData` / `sendDiscoveryCurrentArea` /
`sendDiscoveryExploring` / `sendDiscoveryDonations` / `sendDiscoveryArea`
(`player_functions.cpp:1501-1626`). Cached last-sent vectors live in
`player.hpp:1838-1840` (`discoveryMains/Discovered/Discoverable`), used by
`Player::resendCyclopediaMapDiscoveryData` (`player.cpp:13182-13186`).

---

## 3. Storage

KV subsystem: `src/kv/*`. Root singleton `g_kv` = `KVStore::getInstance`
(`kv.hpp:182`); scoped key = `"{prefix}.{key}"` (`kv.hpp:173-175`); backend
`KVSQL` reads/writes table **`kv_store`** (`kv_sql.cpp:36-56,79-113`,
schema `schema.sql:1025-1031`: `key_name varchar(191) PK, timestamp bigint,
value longblob` protobuf, `kv/value_wrapper_proto.hpp`).

Flush: `SaveManager::saveKV` (`save_manager.cpp:204-210`) inside `saveAll`
(`:52,:70`) → `kv.saveAll()` does an upsert of every dirty key in one
transaction (`kv_sql.cpp:80-95`). So all discovery state survives restart but
only at server save granularity (game loop auto-save interval).

### Player progress (`player:kv()`, `player_functions.cpp:467,5442-5450`)
Root: `g_kv().scoped("player").scoped("<guid>")` (`player.cpp:1373-1375`).
Discovery scope `discovery` (`discovery_system.lua:356-358`):

| key | value | write site |
|---|---|---|
| `done-<subId>` | bool | `discovery_system.lua:606,628,686` |
| `pois-<subId>` | string `"x,y,z,f|x,y,z,f|..."` (7 PoIs) | `:585,607,629,657` |
| `geom-version` | int (currently 4) | `:22,760-765` |
| `map-percent` | int 0-100 (main areas fully done) | `:538,689` |

### Global donation state (scope `discovery-donations`, `discovery_system.lua:193-195`)
`goal` (10,000,000), `area-<mainId>` (u64 pool), `boost-until-<mainId>`
(unix seconds). Written by Lua `:257,275-276` and by C++
`handleDiscoveryDonation` `protocolgame.cpp:4477-4492`, `4507-4510`.
Respawn boost applied to `Game::setImprovedRespawnZones`
(`game.cpp:9677-9690`), driven from Lua `discovery_system.lua:226-247,271-288`.

### Catalogue / persistence answers
- **No server-side area catalogue.** `absent`: `rg -n "areaId|area_id|subarea" src`
  shows only these protocol/Lua bindings; no SQL table, no XML, no C++ map.
  The only catalogue is the generated Lua table
  `data/scripts/discovery_geometry.lua` (1,050,728 B; `mains` at line 9, exact
  `subs` at 35, approximate `approx` at 1281) used by
  `discovery_system.lua:10-12,30,148-182`.
- **Discovery progress persistence exists** (KV as above). No SQL table for
  discoveries, no per-area rows, no FK to anything.
- No `houses`/`zones`/`towns` link to area ids anywhere (`absent`: search for
  `areaId` in `src/io`, `src/map`).

---

## 4. Area source: towns, zones, PZ tiles, houses

- **Towns**: parsed from the OTBM `OTBM_TOWNS` node only
  (`iomap.cpp:359-383`); `Town` holds `id`, `name`, `templePosition` and nothing
  else (`src/map/town.hpp:23-49`). No polygon, no radius.
- **Zones**: `Zone` = named set of `Area` boxes + explicit positions
  (`src/game/zones/zone.hpp:152-252`; `Area` = axis-aligned from/to,
  `:32-93`). Loaded from `world-zones.xml` (`ioMap` — `iomap.hpp:34-46`,
  `Zone::loadFromXML` `zone.hpp:232`). Actual file is nearly empty: one zone,
  no area (`data-global/world/world-zones.xml:1-4`: `boss.brain-head` id 1).
  So zones **cannot** serve as an area source today.
- **PZ tiles**: a tile flag `TILESTATE_PROTECTIONZONE` (`items/tile.hpp:198`,
  usages `tile.cpp:419,546,632,729-760`). Boolean per tile, from the map; no
  polygon and no town association beyond adjacency.
- **Houses**: 995 in `data-global/world/world-house.xml`; `House` exposes
  `getEntryPosition` (`house.hpp:133`), `getTownId` (`:194-197`), tile→house
  binding via `Tile::houseId` (`iomap.cpp:248`), registry `Houses`
  (`house.hpp:406-431`) and `HouseMap` (`:404`). No bounding box/area id.

**Projection to client area ids** is done *only* in Lua, and only through
geometry derived from client masks: 207 exact sub-area footprints + 69
approximate underground boxes = **276 sub-area defs** (`discovery_geometry.lua`
counts) versus the client catalogue's 424 sub-areas / 28 roots. `mains` in the
generated file has **26 entries** (`discovery_geometry.lua:9-34`) vs 28 client
roots. Matching is first-hit linear scan `DiscoverySystem.findSubarea`
(`discovery_system.lua:427-434`) over rect lists (`positionInDef` `:405-425`).
Towns/PZ/houses are *not* projected — no client area id is attached to any of
them server-side.

---

## 5. Hook points for automatic discovery

Existing implementation is **polling**, not event-driven:

- `GlobalEvent("DiscoverySystemTick").onThink` every **1000 ms** for every online
  player (`discovery_system.lua:743-753`) → `DiscoverySystem.tick`
  (`:666-682`) → position → `findSubarea` → `enterSubarea` (`:569-594`) /
  `leaveSubarea` (`:596-603`) → `checkViewpoints` (`:639-664`) using 15×11 view
  half-extents (`:16-17`).
- Real player-move hooks available in C++:
  - `Player::onCreatureMove` — `player.cpp:11718-11772`, fires after the move
    for self *and* for observed creatures; has `newPos/oldPos/teleport`.
  - `Player::onWalk` — `player.cpp:2976-3002`, fires **before** the step, plus
    callback `EventCallback_t::playerOnWalk` at `:3001`.
  - Lua move events: `MoveEvents::onCreatureMove` `src/lua/creature/movement.cpp:375`,
    `Player:onMove` `src/lua/creature/events.cpp:611`.
  - Zone membership callbacks: `Zone::creatureAdded/Removed`
    (`zone.hpp:188-189`), `Player::onChangeZone` (`player.cpp:2879`,
    invoked `:4348`, `:6487`) — but zones are empty here and PZ-only, so not
    usable as an area source.
- **Cheapest reliable hook**: call the Lua tick only when the player's tile
  changes — add one call in `Player::onCreatureMove` after the
  `creature != getPlayer()` early return (`player.cpp:11727-11729`) into an
  exported C++→Lua discovery entry point, replacing the 1 s global scan.
  Second-cheapest (zero C++ change): keep the GlobalEvent but gate on
  `player:getPosition()` change and keep `findSubarea` only for the new tile.

Cost note: `findSubarea` is O(defs × rects) with 276 defs and up to hundreds of
rects each (Thais City alone has 367 rects, `discovery_geometry.lua:38`), run per
player per second — the dominant reason to move to tile-change triggering.

---

## 6. Gaps to a working Discovery + area catalogue (dependency order)

1. **Server-side area catalogue** (ids, names, parent, kind, geometry) in C++
   or a data file, replacing the Lua-only generated table. Today: absent.
   **L** (~800-1200 LOC + data pipeline).
2. **Full sub-area coverage**: 276 defs vs 424 client sub-areas; underground
   areas only have 69 hand-rolled/landmark boxes. Requires mask extraction for
   the missing ~148 and a declared underground policy. **L**.
3. **Root coverage fix**: 26 mains vs 28 client roots (`discovery_geometry.lua:9-34`);
   identify the two missing roots and their children. **S**.
4. **Fast point→area lookup** (bbox index / grid bucket) to replace the linear
   `findSubarea` scan. **M** (~150-250 LOC).
5. **Event-driven trigger**: hook `Player::onCreatureMove` (or `onWalk`
   callback) and drop the 1 s global scan. **S** (~40-80 LOC + Lua entry point).
6. **Discovery persistence model**: keep KV or normalise into a table
   (`player_id, subarea_id, state, pois, completed_at`); needed if any web/editor
   tooling must read progress. KV works today, so this is optional. **S-M**.
7. **Verify wire semantics** against the client: `status` 0-3 values,
   `progress` scale, `poiTarget=7`, `state` byte, and the 0x92 request body
   (`protocolgame.cpp:4358-4470` is heuristic). Currently guessed. **S**
   (client RE, no server code) + possibly **S** server fix.
8. **Explicit "Start Discovering"/POI request handling** if retail parity is
   wanted; today auto-entry replaces it. **M**.
9. **Area projection for towns / PZ / houses**: map `Town::getTemplePosition`,
   PZ tiles and `House::getEntryPosition` onto catalogue ids (city mask /
   house-area). No such mapping exists. **M**.
10. **Remaining 0xDD sub-types** (2, 3, 4, 6, 7, 8: raids, passages, sub-area
    monsters, bestiary links) — enum-only stubs, no senders. **M** each, optional.
11. **Donations hardening**: C++ handler trusts `areaId < 1000` and writes the
    pool without checking the catalogue (`protocolgame.cpp:4370-4372,4488-4492`);
    `boost-until` is not enforced by any C++ respawn path. **S-M**.
12. **Editor sidecar export**: emit the server catalogue as JSON/sidecar for
    `mapeditor` (mirror of `extract_cyclopedia.py`). **S**.

---

### Cross-reference (client-side, for ids only)
`mapeditor/docs/design/sector-maps/CYCLOPEDIA.md:33-42` — 452 areas / 28 roots /
424 sub-areas; tool `mapeditor/tools/extract_cyclopedia.py`. Server never reads
that JSON.
