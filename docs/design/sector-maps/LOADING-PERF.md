# LOADING-PERF — map I/O, residency and streaming

Status: analysis only. No source changed. Reference world = `server/data-global/world/world.otbm`
(53,471,153 B gzip, 190,130,926 B uncompressed, 19,492,788 tiles, 6,130,251 items, 1,208 pages).
Numbers marked *measured* come from this directory's docs; numbers marked *derived* are computed here
from struct sizes and the measured dataset. Nothing in this file was benchmarked on hardware in this
session; every derived number has its formula inline so it can be falsified by one instrumented run.

---

## 1. Measured baseline

### 1.1 World and pipeline

| metric | value | source |
|---|---|---|
| compressed / uncompressed | 53.5 MB / 190.1 MB (3.56x) | ANALYSIS §5 |
| tile / item nodes | 19,492,788 / 6,130,251 | ANALYSIS §5 |
| pages (quadrant,floor) | 1,208 | ANALYSIS §5 |
| page bytes median/mean/max | 75,368 / 157,392 / 875,215 B | ANALYSIS §5 |
| tiles per page median/mean/max | 7,024 / 16,136 / 65,536 | ANALYSIS §5 |
| split / merge | 4.2 s / 4.5 s | task-provided measurement |
| editor open / save / spawn-save stage | 6.6–7.1 s / 14.2–14.4 s / 2.9–3.2 s | ANALYSIS §0, §3 |
| spawn areas scanned | 53,788 | ANALYSIS §3 |

Throughput implied:

| stage | MB/s (uncompressed) | tiles/ms | µs/tile | pages/s |
|---|---|---|---|---|
| split 4.2 s | 45.3 | 4,641 | 0.215 | 288 |
| merge 4.5 s | 42.3 | 4,332 | 0.231 | 268 |
| editor open 6.85 s (mean) | 27.8 | 2,845 | 0.352 | 176 |
| editor save 14.3 s | 13.3 | 1,363 | 0.734 | 84 |
| spawn save 3.05 s | — | — | 56.7 µs/spawn area | — |

Code facts: open inflates the whole file in one `gzread` loop into one vector and parses in place
(`iomap_otbm.cpp:188`, `:223-258`); `FastOTBMStream` is a pointer pair over that buffer, so tile bytes
are **not** copied again (`fast_otbm_reader.h:19-27`). The pre-scan builds area jobs then
`preallocateCells` (`iomap_otbm.cpp:391-475`). Decode is parallel over 256x256 blocks,
`hardware_concurrency` threads (`:488-549`); blocks are 4x4 64x64 cells and page-aligned, which is why
page-parallel boot is possible without a global lock. Save walks all sorted cells, 16 nodes, 16 floors,
16 slots (`tile_serialization_otbm.cpp:299-320`) and opens a new `OTBM_TILE_AREA` whenever x/y leave the
256 window or z changes (`:332-342`) — hence 171,381 areas, not floor-ordered (ANALYSIS §7.1).

### 1.2 Per-tile allocation pattern (editor)

Struct sizes derived from the declarations:

| object | bytes | evidence |
|---|---|---|
| `Tile` | 88 (2 ptr + `unique_ptr<Item>` + `vector` 24 + 3 `unique_ptr` + 4+4+2+1 + pad) | `tile.h:63-76` |
| malloc header (Windows/glibc) | ~16 | — |
| `Item` (base) | 32 (vtable 8 + attr ptr 8 + id 2 + subtype 2 + invalid-data ptr 8) | `item.h:466-471`, `item_attributes.h:117-118` |
| `TileLocation` | 40 (`unique_ptr` 8 + `Position` 12 + 3x u16 + pad + `unique_ptr` 8) | `map_region.h:34-48` |
| `Floor` | 640 = 16 x `TileLocation` (`MAP_LAYERS`) | `map_region.h:128-132` |
| `MapNode` | ~152 (16 `unique_ptr<Floor>` + map ref + mask ptr + flags) | `map_region.h:172-177` |
| `GridCell` | ~2,080 (256 `unique_ptr<MapNode>` + 16x u16 mask) | `spatial_hash_grid.h:26-34` |

Allocation counts on open: one heap `Tile` per populated tile, 19.49M x (88+16) = **2.03 GB**
(`basemap.cpp:74`, `map_allocator.h:38-40`); one `Item` per node/container child, 6.13M x (32+16) =
**0.29 GB** minimum; one `Floor` per (4x4 node, floor) with a tile, allocated lazily
(`map_region.cpp:94-102`). Derived at page occupancy p = 16,136/65,536 = 0.246: populated nodes/page =
4,096 x (1-(1-p)^16) = 4,051; x 1,208 pages = **4.89M Floors** x 640 B = **3.13 GB**, and the ctor
writes all 16 positions (`map_region.cpp:69-78`), i.e. 3.1 GB of stores during load. `MapNode` is
bounded by 123 quadrants x 16 cells x 256 = 503,808 x 152 B = 77 MB; `GridCell` 1,968 x 2.1 KB = 4 MB
(`map_region.cpp:259-265`, `:374-393`). Duplicated coordinates: every used `TileLocation` stores a
`Position`, 19.49M x 12 B = 234 MB duplicating `Tile::location->position`.

**Derived editor RSS ≈ 5.3–5.7 GB** (tiles 2.03 + floors 3.13 + items 0.29 + nodes 0.08 + 10–20%
fragmentation). The PLAN's 512 MB budget is therefore a **10.5x reduction**, not a paging tuning
exercise: a median page costs ~3 MB, so it requires the denser page layout of §3.4.

Per-tile work after decode: `TileOperations::update` runs for every tile
(`tile_serialization_otbm.cpp:278`), recomputing selection, blocking/table/carpet/hook/light flags and
minimap colour by scanning ground and all items (`tile_operations.cpp:453-489`, `:38-68`): a second
full pass over 6.13M items with one `ItemDefinition` dereference each.

### 1.3 Copy counts on load

| step | copies/moves | evidence |
|---|---|---|
| gzip inflate | 1 write of 190 MB (vector reserved from ISIZE) | `gzip_stream.cpp:79-133` |
| tile decode | 0 byte copies (pointer views) | `fast_otbm_reader.h:19-27` |
| tile create | 1 `Tile` + 1 `Floor` per (4x4,z); 640 B zero/init per Floor | `basemap.cpp:61-79` |
| item create | 1 `Item` per node; attribute map allocated on first attribute | `tile_serialization_otbm.cpp:197-224` |
| zones | position -> thread vector -> `aggregated_zones` map -> `ZoneIndex` (3 copies) | `iomap_otbm.cpp:606-616` |
| houses | `pair<id,Tile*>` through vector growth then `House::addTile` | `iomap_otbm.cpp:592-604` |
| save / backup | tile streamed once, no copy; existing map renamed to `~` (metadata only) | `tile_serialization_otbm.cpp:344`, `editor_persistence.cpp:104-160` |

So open is allocation-bound and page-initialisation-bound, not memcpy-bound. The 3.1 GB of Floor
stores plus 19.5M `new` calls is the dominant cost; the parallel block loop hides it only because each
thread owns 16 cells.

Server load has the opposite shape: it inflates into a vector reserved for only 64 MB
(`server/src/io/iomap.cpp:71`) and then grows geometrically, so it re-copies ~190 MB at least once
(reserve 64 -> 128 -> 256 MB); it parses into `BasicTile`/`BasicItem` and dedups them by content hash
(`mapcache.cpp:94-100`, `:243-255`) instead of materialising all `Tile`s. Materialisation is deferred
to first `getTile` (`mapcache.cpp:169-241`), which allocates one `Tile` plus one `Item` per item and
runs `Zone::getZones` per tile. Boot is therefore cheaper than the editor, but the first visit of a
region pays the full allocation cost synchronously.

Fixed-cost server storage that is *not* deferred: `Floor` is `pair<shared_ptr<Tile>, shared_ptr<BasicTile>>`
of 16x16 (`server/src/map/utils/mapsector.hpp:60`), 4,096 B + 64 B mutex per (sector,floor). Every
sector with any tile at a floor pays that array even if one slot is used.

### 1.4 Minimap full-map pass

Minimap textures are 512x512 (`minimap_cache.h:25`) while the storage page is 256
(`sector_geometry.h:21`), so one texture spans 4 pages and allocates 256 KB R8
(`minimap_cache.cpp:102-113`). Open invalidates everything and forces a redraw
(`editor_manager.cpp:385-398`); the drawer flushes the visible rect per rendered floor
(`minimap_drawer.cpp:174-196`) and `show_all_floors` defaults true (`minimap_viewport.h:68-75`),
so up to 16 floors are built. At default zoom step 8 = 1 tile/px (`minimap_viewport.h:12-29,48`) a
260x200 canvas covers one texture per floor: cheap. At max zoom-out (0.0625) it covers 4,160x3,200 =
9x7 = 63 textures/floor, x16 = 1,008 textures = **252 MiB VRAM**, and `collectVisiblePages` allocates a
texture for every page including empty ones (`minimap_cache.cpp:205-233`). CPU: `visitLeaves` per floor
(`:131-161`) plus a 512x512 fill per page (`:123-125`), up to 1,008 x 262,144 = 264M slot checks, i.e.
**1.3–2.6 s** at 5–10 ns/slot and a multi-hundred-ms hitch on zoom-out.

Correcting ANALYSIS §4/§7.6: the minimap never shows the whole map (max 4,160 of 34,812 tiles), so it
does not force every page — it forces every floor in a 63-page window. The fix (mips) is the same, the
"loads the entire map" claim is overstated. Incremental invalidation already exists: 16x16 dirty
chunks (`spatial_change_tracker.h:41-63`) unioned per floor (`minimap_manager.cpp:129-148`); only the
cheap per-page zoom-out representation is missing.

### 1.5 tile_store round trips (server)

Load is one `SELECT data FROM tile_store WHERE world_id = ?` with a row-by-row decode, and each row
calls `map->getTile`, forcing materialisation of that house tile (`iomapserialize.cpp:25-72`). Save is
`DELETE` for the world plus one `INSERT` batch for **all** 109,744 house tiles
(`iomapserialize.cpp:87-121`) on every server save, even when none changed. `toggleMapOwnsHouseItems`
(`server/src/map/map.cpp:171-189`) moves this into the live overlay, but both paths coexist and both
are full-table.

---

## 2. Budget model

Targets are for the reference world on the operator's desktop (Windows, NVMe), 8 threads available.
"First paint" = visible pages ready; "full map" = all pages resident.

| operation | target | implied MB/s | implied per tile | delta vs baseline |
|---|---|---|---|---|
| open bundle, first paint | ≤1.5 s | n/a (16 pages + sidecars) | ≤4 ms/page, p99 ≤8 ms | new capability |
| open bundle, full residency | ≤2.5 s | 76.1 | 7,797 tiles/ms, 0.128 µs | 2.7x open |
| save 1–3 dirty pages | ≤300 ms | 0.25–0.75 (fsync-bound) | ≤100 ms/page | 47.7x routine save |
| save full / export | ≤10 s | 19.0 | 1,949 tiles/ms, 0.513 µs | 1.43x save |
| server boot, map stage | ≤3.0 s | 63.4 | 6,499 tiles/ms, 0.154 µs | baseline unknown (see below) |
| server sector (32x32x1) load | ≤0.5 ms warm | 20.5 (1,024 tiles) | 0.49 µs | new capability |
| server page (256x256x1) load | ≤4 ms median / 8 ms p99 | 39.3 / 19.6 | 1.76 / 3.52 µs | matches PLAN P3 |
| minimap mip regen, all pages | ≤1.0 s 1 thread; ≤250 ms 8 threads | 19,492,788 tiles/s → 19.5M/s | 4,096 px per page | replaces 512² atlas |
| minimap zoom-out draw | ≤16 ms | — | 1,008 page quads with mips | from 1.3–2.6 s |

Consequences for the implementation plan:

- **4 ms median = 39 MB/s per stream**; 8 threads = 314 MB/s aggregate, so all 1,208 pages cost
  0.61 s of CPU (mean 157 KB/page). Parallel server boot ≤3 s is therefore merge/I/O bound, not
  inflate bound.
- **p99 8 ms only closes if page decode does not allocate Floors per tile.** A median page needs
  4,051 `Floor` + 7,024 `Tile` + ~2,200 `Item` allocations ≈ 13.3k calls; at 100 ns each that is
  1.3 ms of the 4 ms budget before parsing or item definitions.
- **512 MB allows ~169 pages at the current layout** (median page ~3.0 MB: floors 2.19 + tiles 0.73
  + items 0.09). The renderer's 512-tile margin needs 9 pages (3x3) plus neighbour floors: 16–25.
  Paging is feasible; full-map residency is not. After §3.4 (~0.7 MB/page) 512 MB covers ~730 pages.
- **No server boot baseline exists in the repo**, so P7's "boot ≤ monolithic" cannot be evaluated.
  Add per-stage boot timers before accepting S1/S2.

Measurement contract (one no-behaviour PR): `page_load{count,p50,p99,max,bytes,tiles}` and
`page_evict{count,ms}`; `open_stage{inflate,prescan,decode,aux,houses,zones,minimap}`;
`save_stage{pages,bytes,gzip_ms,fsync_ms,rename_ms,spawns_ms}`; `rss_peak`, `resident_pages`,
`allocator_calls`; server `boot_stage{inflate,parse,basictile,overlay,lua,houses}` and
`first_access_tile_ms`. Without these, every number here remains an estimate.

---

## 3. Optimization catalogue

Ordered by (gain x confidence) / risk. Gain is expressed against the baseline stage, not against a
theoretical ideal. Risk = correctness/regression risk, not schedule risk.

| # | change | where | gain | cost | risk |
|---|---|---|---|---|---|
| 1 | Incremental dirty-page save + write coalescing | editor `editor_persistence.cpp:169`, new PageWriter; server `iomapsectorstore.cpp:317-368` | 14.3 s → 100–300 ms routine save (48x); server save removes full-sector rescans | 3–5 d editor, 2 d server | low |
| 2 | Spawn registry; save from record, no radius scan | `map_xml_io.cpp:132-182` (nested radius loop `:153-176`) | removes 2.9–3.2 s = 20–22% of save; enables page eviction with creatures | 4–6 d (touches brushes/undo) | low-med |
| 3 | Page residency + parallel page load (PageStore) | `iomap_otbm.cpp:488-549`, new `map/sector/page_store` | open 6.85 → 2.5 s full, 1.5 s first paint; server boot ~3 s | 10–15 d | med |
| 4 | Arena/slab tiles+items; drop per-(node,z) `Floor` | `map_allocator.h:26-51`, `map_region.cpp:94-102`, `basemap.cpp:61-79` | −3.1 GB floors, −1.5 GB allocator overhead; full map ~1.0–1.3 GB; page init 640 B/16 slots → 2 B bitset | 8–12 d | med |
| 5 | Flat page-local tile index (dense page, u16 slot table) | `spatial_hash_grid.h:82-88,124-139`; `basemap.cpp:91-102` | getTile: 1 lower_bound + 2 derefs → 1 shift + 1 u16 load; 20–35% off render/flood-fill hot loops | 5–8 d | med |
| 6 | Minimap mip pyramid (64x64 per page) + atlas batching | `minimap_cache.h:25`, `minimap_cache.cpp:115-234`, `minimap_drawer.cpp:174-196` | zoom-out VRAM 252 MiB → 4 MB; pass 1.3–2.6 s → <50 ms | 3–4 d | low |
| 7 | Uncompressed pages + mmap on server (manifest `compression: none`) | `iomap.cpp:114-136`, new bundle reader | removes inflate from boot and every page load; p50 page ~0.05 ms warm; disk 190 MB vs 53 MB | 2–3 d | low |
| 8 | Batched/parallel compression; zstd v2 page encoding | `sector_bundle_io.cpp:414-466`, `gzip_stream.cpp:79-133` | full save compression −70%; split 4.2 → 1.5–2.0 s | 3 d (v2 reader gate) | low-med |
| 9 | Bounded thread pool + prefetch on movement | new PageStore queue; server `map.cpp:191-246` | hides 4 ms page latency; p99 frame impact 0 | 2–3 d | low |
| 10 | io_uring (Linux only) / overlapped batch reads | server boot reader | 10–15% boot I/O; <5% page path (inflate-bound) | 3 d linux-only | low |
| 11 | Minimap incremental tile updates | `minimap_manager.cpp:129-148` already; add per-page dirty | zoom/pan after edits: avoid full-floor rect union | 1–2 d | low |
| 12 | Undo as page diffs instead of tile copies | `action.h:65-97`, `action.cpp:141-430` | only matters when history spills to disk; in-RAM it is *slower* than copying | 6–8 d | med-high |

### 3.1 Paging and residency policy

Unit = page 256x256x1 (1,208 pages). State per page: `Absent -> Loading -> Resident -> Dirty ->
(Flushed) -> Resident`. Editor: dirty pages are never evicted (ADR6). Key `(qx,qy,z)`, LRU on
`last_access`, pin counters for undo window, selection, clipboard, live action, active brush stroke.
Admission: a page is kept only if its actual bytes fit budget/8; an oversize page still loads, so
account bytes, not pages.

Server: pin a page if any player/creature/decaying item/house/zone watcher is inside, plus a one-page
spectator ring. Evict only at pin == 0 and `Dirty == false`; dirty pages are written through to
`world-live/` before eviction. Never evict during a save, a refresh tick touching the page, or a path
search inside it.

### 3.2 Page mip pyramid

FORMAT §5b already defines `minimap/<page>.mip` at 64x64 R8 (4x4 block reduction). Add levels from the
same source: L0 256x256 (derived on demand), L1 64x64 (4x4), L2 16x16 (16x16), L3 4x4 (64x64). Storage
per page: 4,096 + 256 + 16 + 1 B ≈ 4.4 KB; all 1,208 pages ≈ 5.3 MB. Minimap textures then become
one atlas of page mips instead of 512x512 R8 per page; the zoom-out pass samples L2/L3 and never touches
tiles. Regeneration is a page-local pass (65,536 tile colours worst case, 4,096 output bytes), runs on
the page-load thread, and is invalidated by the existing dirty rect.

Important correction to the current code: minimap page size 512 must become the storage page 256,
otherwise mips and dirty rects do not line up with the bundle.

### 3.3 Arena / slab allocation for tiles and items

Replace `std::make_unique<Tile>` / `Item` (`map_allocator.h:38-40`, `basemap.cpp:74`,
`tile_serialization_otbm.cpp:199`) with per-page bump arenas: a page owns `Tile[]` and `Item[]` slabs
sized from the page's tile/item counts (known from the page header before decode). Benefits:
(1) zero per-object malloc/free, (2) contiguous tile addresses make the renderer and minimap linear,
(3) page eviction is one `free`, not 13k destructor calls, (4) 16 B malloc header disappears
(19.49M x 16 = 312 MB). Items with rare variable payloads (containers, attributes, text) keep a
side allocation; the 90% case (ground, simple item, count/charges) fits a 24–32 B slot. Cost: deletion
becomes free-list/tombstone based; copy/undo still needs owning `unique_ptr` at the API boundary, so
the arena stays behind `Tile*`/`Item*`. Risk is lifetime bugs, not layout.

### 3.4 Flat page-local indices and dense tiles

Current lookup: global sorted `cells_` vector, binary search by 64x64 key (`spatial_hash_grid.h:82-88`),
then a 256-entry node array, then a `Floor` pointer array, then `locs[(x&3)*4+(y&3)]`
(`basemap.cpp:91-102`). Five dependent loads, one of them a binary search.

Proposed page layout (one page = 65,536 slots):

- presence bitset 65,536 bits = 8 KB;
- `uint16_t slot_of[65,536]` = 128 KB (or 1 bit + rank index = 16 KB, one extra op);
- dense `Tile` array of `tiles_in_page` entries (median 7,024 x 88 = 618 KB);
- item slab per page.

Lookup becomes `slot_of[(y<<8)|x]` -> one load. This also removes the 640 B `Floor` per 4x4 node
(3.13 GB derived above) and the duplicated `Position` per `TileLocation` (234 MB). Median page cost
falls from ~3.0 MB to ~0.75 MB. Working set for 16–25 pages = 12–19 MB, which makes the 1.5 s first
paint and 512 MB budget trivial rather than tight. Page-aligned 256 = 4x4 cells and 16x16 server
sectors, so the page can be built and merged without touching neighbouring pages.

Cross-page invariants: an item larger than one tile (multi-tile) is anchored in its top-left tile's
page; neighbour reads for autoborder must `ensureLoaded` the 8-tile ring (RISKS R3). The editor's
`TileLocation` house-exit/spawn counts must move to side tables keyed by position, or be kept per
dense slot; they are currently the reason `TileLocation` is 40 B (`map_region.h:42-49`).

### 3.5 Compression

`gzip` is part of the page contract (FORMAT §3), so v1 stays gzip. Immediate wins:
(1) compression level per page — level 1–3 on the dirty-page path (75 KB page: level 6 ~8–12 ms,
level 1 ~2–3 ms, size +15–25%), level 6 on full save; (2) parallel page compression already exists in
split (`sector_bundle_io.cpp:414-466`) — the full-map save path (`iomap_otbm.cpp:649-672`,
`tile_serialization_otbm.cpp:291-353`) is still one serial gzip stream, so "save full ≤10 s" needs a
per-page writer, not a faster stream; (3) zstd as **v2 opt-in** page encoding: zstd level 3 is
~5–15x faster to compress than zlib 6 and 2–4x faster to inflate at similar ratio on OTBM-like data,
but it breaks the "page is a valid OTBM file" contract unless the page carries a container header.
Keep gzip default; zstd is a manifest-level `compression` value that readers must gate on. Per-page
numbers: 75 KB uncompressed, 4 ms p99 -> compression + fsync + rename must fit ~3 ms after decode.
Level 1 gzip achieves that on one core; level 6 with a cold cache does not.

### 3.6 Async load, mmap, coalescing

- Reads are 75–875 KB. On NVMe read latency (~0.1 ms) < inflate (~0.5–1.5 ms) << decode (~2–3 ms).
  A bounded thread pool is the right primitive. io_uring only helps batch requests (boot, tool
  streaming) and buys 10–15%, not 2x.
- Server: store `sectors/*.otbm` uncompressed behind `mio::mmap_source` (already used for uncompressed
  maps, `iomap.cpp:131-133`). Removes inflate and the 190 MB heap copy; the OS page cache becomes the
  cache and prefetch is `madvise(WILLNEED)`.
- Coalesce dirty writes: today every dirty (sector,floor) is written on each save
  (`iomapsectorstore.cpp:324-363`) and the refresh tick calls `saveDirty` each tick
  (`refresh_manager.cpp:169-171`). Batch to one flush per 30–60 s plus shutdown/server-save; gain is
  syscalls/fsyncs, not bytes.
- Full-save gap: `saveDirty` walks every sector and scans all 256 slots per layer for emptiness
  (`iomapsectorstore.cpp:324-348`) even with one dirty sector. Keep a dirty key set (the flag already
  exists, `mapsector.hpp:107-113`) and iterate only it.

### 3.7 Minimap incremental tiles

The dirty rect machinery already unions per tile (`minimap_manager.cpp:129-148`). Two changes:
(1) key dirty rects by *page*, write the 64x64 mip with a 4x4-granular update, and rebuild the texture
from the mip rather than from tiles; (2) never allocate a texture for a page with no mip data
(`collectVisiblePages` currently calls `getOrCreatePage` + `ensurePageTexture` unconditionally,
`minimap_cache.cpp:221-229`). This converts a zoom-out from 1,008 texture allocations into
1 atlas bind and ≤63 mip draws per floor.

### 3.8 Spawn registry

Save cost is the radius scan, not bytes: for each of 53,788 areas it calls `map.getTile` for every
cell in `[-r,r]^2` (`map_xml_io.cpp:153-176`). With mean r=3 that is 49 lookups/area = 2.6M lookups;
r=5 gives 6.5M. At the measured 3.05 s this is 56.7 µs/area, consistent with a few hundred thousand
2-level lookups per second plus `creature->save()` bookkeeping. A resident `SpawnArea` record with
its own creature list makes the save O(creatures) (87,330 creatures per RISKS R4) instead of
O(areas x radius²), and is a hard prerequisite for evicting pages that contain creatures.

### 3.9 Undo storage

Correction to RISKS R1: `Action` stores a deep copy of the changed tile (`std::variant<...,
std::unique_ptr<Tile>, ...>`, `action.h:65-77`), not a raw `Tile*`. The page bug is that
`commit`/`undo` resolve the live tile at the recorded `Position` and splice the copy into it
(`action.cpp:166-220`, `:394-430`). So (1) undo still needs the page resident -> pinning is mandatory;
(2) history costs one Tile + item deep copy per changed position (`tile_operations.cpp:135-166`):
a 1,000-tile stroke x 3 items ≈ 0.23 MB, 100 such actions ≈ 23 MB. Page diffs of 4x4 blocks are
2–5x larger and slower for typical strokes. Keep tile-copy undo in RAM + pinning/generation checks;
use page diffs only if history spills to disk.

---

## 4. Streaming design for the server

Two-layer model, already chosen in the docs: immutable base bundle + mutable `world-live/`.

```
open(world.sectors.json)
  manifest -> page table (1,208 entries)
  global   -> towns, waypoints, items version
  sidecars -> spawn registry (Lua/XML), houses index, zones
  live     -> scan world-live/ (32x32 files) into an in-memory delta index
  cache    -> page LRU + pin set + budget
```

### 4.1 Base + overlay + swap

- Read order for any tile: `base(page)` then apply `live(sector32)` fragment then `patches/` (future).
  Fragments are full-tile replacements, not additive (`iomapsectorstore.cpp:538-551`), so applying
  them twice is idempotent.
- Write order: mutate in RAM -> mark sector dirty in RAM -> periodic coalesced flush to
  `world-live/<sx>-<sy>-<z>.otbms` (temp+rename, `iomapsectorstore.cpp:432-465`) -> never touch
  `sectors/`. A sector file that becomes empty is deleted (`:350-355`).
- Live format is 32x32x1 while runtime sectors are 16x16 (`SECTOR_SIZE = 16`, `map_const.hpp:31`):
  group 2x2 runtime sectors at write time; keep the 16x16 reader and version the header (already
  `SECTOR_VERSION`, `iomapsectorstore.cpp:34`).
- Swap (`world-swap/`) is cache only. It only pays if decompressing a page costs more than reading a
  serialized sector, which is false once pages are uncompressed and mmapped.
  **Recommendation: do not build swap in S2/S3; use mmap + OS page cache.**

### 4.2 Cache unit and budget

Cache the **page** (256x256x1), not the runtime sector: 1,208 keys vs ~40k, one file per key, exactly
4x4 grid cells and 16x16 runtime sectors. After §3.4 a page costs ≈0.6–0.9 MB, so 512 MB holds 600–800
pages and the 4x4 window around a player is 16 pages (~14 MB). With the current `BasicTile`
representation add the fixed 4,096 B per (sector,floor) and budget ~1.5–2x. Eviction: LRU by page, skip
pinned, dirty, or referenced by an in-flight path search/refresh snapshot. Only the page under a player
loads synchronously; everything else goes to the worker queue with a 2-page in-flight cap.

### 4.3 Prefetch by movement

Player movement is sector-quantised (16), so compute the player's page and enqueue the adjacent page
when the player is within 32 tiles of a page edge. A page covers 8x8 sectors; at 2 tiles/s a player
crosses one every ~2 minutes, so the prefetcher only needs to be correct. The real cost is login: load
the player's page + the 3x3 ring synchronously (≤9 x 4 ms = 36 ms) before sending the map description.

### 4.4 Spectator correctness at page borders

Server viewport is 11x11 tiles (`MAP_MAX_VIEW_PORT_X/Y`, `map_const.hpp:20-23`) plus floor range
(`MAP_LAYER_VIEW_LIMIT = 2`, `:27`). A 256 page always contains the whole 11-tile neighbourhood of any
tile in it except at the page edge; therefore:

- pin every page intersecting `[x-11,x+11] x [y-11,y+11] x [z-2,z+2]` for every spectator query
  (a 3x3 page ring in the worst case, but in practice 1 page);
- never evict a page from the spectator set before all `sendUpdateTile` for the last mutation in it
  have been queued; the mutation must complete (packet built) while the tile is resident, not lazily;
- a creature that is the target of `Spectators().find` must keep its page pinned for the duration of
  the call, otherwise a border tile resolves to `nullptr` and the client sees a hole.

### 4.5 World-change visibility

Rules that keep external mutations coherent with lazy residency:

1. Refresh (`refresh_manager.cpp:199-242`): process only resident pages, or `ensureLoaded` the page of
   each processed cylinder (~4/min) then restore and `sendUpdateTile`. Never "silently" skip an absent
   page: load it or record it for the next pass. Keep snapshots per tile
   (`SectorStore::captureTile`, `iomapsectorstore.cpp:193-212`) because players change tiles in place.
2. Boot-time mutation (Lua items, house settlement, `map.cpp:104-137`) must run after the page table
   exists and go through `ensureLoaded`; never create a tile in an unloaded page by allocation.
3. `world-live/` is authoritative even when the base page is absent: the delta index must be loaded
   before the first `getTile` at a position, or a live fragment cached only in RAM is lost on save.
4. Global scans (spawn, zones, pathfinding, clean) must stream pages or declare themselves
   page-limited. `Map::forEachSector` (`map.hpp:92-96`) sees only resident sectors once lazy load lands.

### 4.6 Invariants the implementation must keep

| id | invariant |
|---|---|
| S1 | `sectors/` is never modified by the server; hash before/after boot+save identical |
| S2 | a page is fully resident or `Absent`; no partial page is observable; a page is 4x4 cells / 16x16 runtime sectors and build/merge touches no neighbour |
| S3 | `getTile` on `Absent` loads synchronously for the player's page and returns a valid tile, or asserts in Debug; never `nullptr` for "not loaded" |
| S4 | a live fragment is applied exactly once per load, idempotently (full-tile replace), and every mutation path calls `ensureLoaded` before writing |
| S5 | dirty pages/sectors are flushed before eviction; a crash loses at most the coalescing window |
| S6 | no eviction at pin > 0 (spectator, path search, refresh tick, house with player, creature) |
| S7 | spawn/zone/house registries are complete without tiles; tile scans are not a source of truth |
| S8 | page loads log p50/p99; a missing manifest page fails boot loudly (no silent empty page) |

---

## 5. ECS / data-oriented assessment

### 5.1 Atlas precedent: not present

Searched `C:\Users\user\Desktop` and the workspace. There is **no local Atlas source tree and no ECS
code or library**: no `EnTT`, `flecs` or `entity_component` hits in `server/src` or
`mapeditor/source`. Only prose references: `server/docs/WORLD-LIGHT.md:110-134` compares world light
with "Atlas/TFS", a Lua-data server (`data/libs/core/world_light.lua`), and
`server/data/libs/core/world_light.lua:344` says "Atlas-style script API". Other `atlas` hits on the
Desktop are texture atlases (`inferna-client/docs/protocol/SPRITE-CAPACITY-15.33.md`, mapeditor
rendering). **No Atlas ECS design transfers.**

### 5.2 What would benefit

| subsystem | current shape | why DOD helps |
|---|---|---|
| conditions | `ConditionList = std::list<shared_ptr<Condition>>` per creature (`creature.hpp:64,776`); `executeConditions` walks the list and virtual-dispatches per node, with a `shared_ptr` copy each visit (`creature.cpp:1471-1488`) | one flat table `{type,id,ticks,interval,subId,damageIndex}` iterated linearly per tick; removes ~1 alloc + 2 atomic ops per condition per tick |
| AI ticks | already partly flat: 16 buckets of `vector<weak_ptr<Creature>>`, manual compaction (`game.cpp:7121-7188`) | keep the bucket structure; replace `weak_ptr` with `{generation,index}` into a creature slot table to drop atomic lock per creature |
| projectiles / magic fields | transient, uniform fields, many objects | classic SoA win; independent of the tile grid |
| spawn timers | Lua-side chunked spawns (CRYSTAL-DIFF 2026-10-11), C++ timers via scheduler | a flat timer ring (due-time buckets) removes one dispatcher event and one closure per creature |
| refresh sweep | already specialised: per-tile snapshot + sorted cylinder list (`refresh_manager.cpp:51-118`) | already DOD; leave it |

Scale check: 87,330 creatures (RISKS R4), ~4 conditions each = ~350k condition nodes and a few million
atomic ops per tick at most. Measurable, but not the dominant server cost; tile memory and I/O are.

### 5.3 What would not benefit

Do **not** rewrite: (1) tile grid — `MapSector` is a fixed 16x16 array per floor in a flat hash map
(`mapsector.hpp:60,137`), already fixed-stride SoA; ECS would add indirection to the hottest call,
`getTile`. (2) item trees — polymorphism (`Container`, `Teleport`, `Bed`, `Door`),
`unique_ptr<ItemAttribute>`, `std::map<string, CustomAttribute>` (`item.hpp:162-213`) and
identity-addressable `shared_ptr<Item>` are consumed by Lua, stack positions and persistence;
components would be reassembled at serialization, which is the hot path. (3) protocol serialization —
`getStackposOfItem`, container recursion, ordering and `sendUpdateTile` depend on identity/tree order;
ECS has none and adapters erase the gain. (4) persistence — OTBM page encoding is already copy-free on
split/merge; a new serializer buys nothing.

### 5.4 First experiment (conditions, not ECS)

Scope: replace only `Creature::conditions` storage and iteration. Keep the `Condition` classes and
their `executeCondition` semantics. Store `ConditionState` in a per-creature small inline array
(4 slots) + overflow vector; for damage-over-time, keep the existing `ConditionDamage` object in a side
table because its payload is a list of intervals.

Acceptance, measured on 10,000 creatures x 4 active conditions x 100 ticks:

| metric | baseline | accept |
|---|---|---|
| ns/creature/tick (conditions only) | measure first | −30% or better |
| allocations | ~4 nodes/creature + shared_ptr | −80% |
| atomic ops (`shared_ptr` inc/dec) | top-10 symbol | absent from top 20 |
| behaviour parity | — | all condition/combat tests green, identical per-creature ordering |
| p99 tick at 10k creatures | measure first | no regression; target ≤2 ms |

Stop rule: <15% gain on ns/creature/tick -> revert and keep the list; an ECS rewrite then has no case.
Cost ~2–3 days, 3 files (`creature.hpp`, `creature.cpp`, maybe `condition.hpp`), no protocol/Lua change.

### 5.5 Verdict

**Do not rewrite the server (or the editor) as an ECS.** Dominant costs are tile memory (3.1 GB Floor
+ 2.0 GB Tile), page I/O/compression (14.3 s save) and full-map scans (spawn 3.0 s, minimap 1.3–2.6 s).
None improve under ECS. The only clear data-oriented win is condition/timer storage, ~1% of the
codebase with a 30% local target. A rewrite touches creature/player/monster/NPC/Lua/protocol/
persistence, breaks Lua and ABI expectations, and has no acceptance metric tied to open/save/streaming.

---

## 6. Roadmap

Ordering is dependency-first; each phase names the single metric it must move. A phase that does not
move its metric is reverted, not extended.

| phase | work | depends on | metric that must move |
|---|---|---|---|
| 0 | instrumentation (page/open/save/boot/RSS/alloc counters) | — | 100% of stages have p50/p99 data (baseline table §1 becomes measured, not derived) |
| 1 | editor incremental save: dirty-page set -> PageWriter -> manifest commit; spawn registry | format helpers (already in `sector_bundle_io.cpp`) | save after 1 tile: 14.3 s -> ≤300 ms |
| 2 | server S1 page loader: parallel inflate, page-parallel parse, merge; uncompressed+mmap option | 0, page geometry | server boot map stage ≤3.0 s and base hash unchanged |
| 3 | editor dense page layout: arena tiles/items, flat `slot_of[]`, drop `Floor`; keep API | 1 | full-map RSS ≤1.3 GB (from ~5.5 GB); page load p50 ≤4 ms |
| 4 | editor PageStore: residency, pins, eviction, prefetch, viewport wiring | 3 | first paint ≤1.5 s; 5-min pan with no frame >16 ms attributable to load |
| 5 | minimap mips + atlas + page-keyed dirty rects | 3 | zoom-out frame ≤16 ms; minimap VRAM ≤32 MB |
| 6 | server S2 lazy + live delta index + pin ring; refresh/zone/spawn page rules | 2 | boot RSS ≤40% of monolithic, 60-min scripted walk without lost/duplicated creatures |
| 7 | compression v2 (zstd opt-in) + parallel full-save writer + write coalescing | 1,2 | full save ≤10 s; split ≤2.0 s; routine save compression CPU −70% |
| 8 | conditions/timers data-oriented experiment | 0 | ns/creature/tick −30% or revert |
| 9 | server swap/eviction only if 6's RSS gate fails | 6 | RSS ≤40% while keeping S2-S10 invariants |

Sequencing notes:

- Phases 1 and 2 are independent and are the only two that must ship before streaming is credible;
  separate branches/PRs.
- Phase 3 is a prerequisite for phase 4 being useful: without it, 512 MB holds 169 pages (fine for a
  viewport, bad for full-map tools); with it the whole world fits in ~1 GB.
- Phase 5 has no paging dependency and can run in parallel with 3–4.
- Phase 6 must not start before phase 0: the P8 gate is RSS-based and the repo has no RSS baseline.
- Phase 9 is optional; the honest recommendation is mmap + OS page cache, not a hand-written swap.
  It becomes necessary only when RSS must stay under 40% while the container also caps page cache.
