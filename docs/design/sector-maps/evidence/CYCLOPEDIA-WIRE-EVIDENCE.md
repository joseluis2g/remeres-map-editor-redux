# CyclopediaMapData (0xDD) — wire evidence from Albot recordings

Source: `.oxr` recordings in `albot/out/**` and `albot/tests/fixtures/`.
Probe: `albot/tools/oxr_cyclopedia_probe.py` (read-only, Python 3, no client needed).
Date: 2026-11-12. Everything below is measured from the recordings, not inferred
from the server source.

## 1. Method

`.oxr` container (`src/Albot.Proxy/Oxr/OxrReader.cs`):

```
BinaryWriter string version        // 7-bit length + UTF-8, e.g. "15.33"
repeated: u8 type | i64 ts_ms | i32 length | payload
          type 1 = server->client, type 0 = client->server
```

Server payload is the game framing the proxy exposes (`SessionDecoder.PayloadStart = 7`):

```
u16 chunkCount | u32 sequence | u8 padding | body...
```

The body is a **batch**: several concatenated game messages, each starting with its
opcode byte. 0xDD therefore does not only occur at `body[0]`; a naive
`payload[0] == 0xDD` scan finds **none** in 29 recordings.

Because the recorder carries no opcode→length table, 0xDD messages are located by:

1. self-delimiting subtypes (1, 5, 7, 9) whose counts must consume exactly to the end,
2. adjacency (a validated 0xDD message that ends exactly where another begins),
3. for the 4-byte subtypes 10/11, the observed companion signature
   (`DD 0A xx xx` is always followed by `DD 0B 00 00`; `DD 0B` always carries area 0).

Counts for self-delimiting subtypes are exact; for fixed-size subtypes they are a
lower bound (a message not adjacent to another 0xDD message is not counted).

```
python albot/tools/oxr_cyclopedia_probe.py \
  --root albot/out --root albot/tests/fixtures [--json out.json]
```

## 2. Recordings inventory

29 distinct files (34 `.oxr` paths; the 5 in `albot-ckpt/tests/fixtures` are
byte-identical copies — md5 verified). 684,987 server records total, 1,495 0xDD
messages total. Subtype histogram per file:

| file | MB | records | server | 0xDD | subtypes |
|---|---|---|---|---|---|
| out/client-update-2026-10-27/15.33.8791c6.oxr | 0.04 | 113 | 70 | 19 | 1:1 2:2 5:12 9:1 10:1 11:2 |
| out/client-update-2026-10-27/capture.oxr | 5.41 | 93687 | 65003 | 161 | 0:7 1:16 2:10 5:77 9:15 10:15 11:21 |
| out/consolidation-live.oxr | 0.05 | 148 | 70 | 4 | 1:1 9:1 10:1 11:1 |
| out/demo-20261102.oxr | 9.27 | 78652 | 61398 | 288 | 1:17 2:21 5:164 9:17 10:17 11:52 |
| out/evidence/20261025-154802-qt-runtime-live/25_10_2026__15_37_56.oxr | 0.15 | 1485 | 1027 | 5 | 1:1 2:1 9:1 10:1 11:1 |
| out/liacam-native-recording.oxr | 2.91 | 46745 | 33842 | 36 | 1:8 2:4 9:8 10:8 11:8 |
| out/live-new.oxr | 5.66 | 100285 | 70291 | 199 | 0:7 1:18 2:14 5:101 9:17 10:17 11:25 |
| out/live-now.oxr | 3.18 | 53554 | 37342 | 56 | 1:11 2:7 5:5 9:11 10:11 11:11 |
| out/live-now2.oxr | 3.61 | 64580 | 44390 | 65 | 1:12 2:8 5:9 9:12 10:12 11:12 |
| out/loot-live-20261029.oxr | 0.71 | 11162 | 4621 | 13 | 1:1 2:1 5:7 9:1 10:1 11:2 |
| out/loot-live-recording.oxr | 2.86 | 45933 | 33379 | 36 | 1:8 2:4 9:8 10:8 11:8 |
| out/loot-review/25_10_2026__15_37_56.oxr | 2.12 | 29909 | 21009 | 18 | 1:4 2:2 9:4 10:4 11:4 |
| out/newhaven-assassin.oxr | 1.54 | 21686 | 15197 | 18 | 1:4 2:2 9:4 10:4 11:4 |
| out/newhaven-current.oxr | 0.64 | 10416 | 7108 | 18 | 1:4 2:2 9:4 10:4 11:4 |
| out/newhaven-extra-live.oxr | 1.94 | 27784 | 19509 | 18 | 1:4 2:2 9:4 10:4 11:4 |
| out/newhaven-live-final.oxr | 1.34 | 18866 | 13096 | 18 | 1:4 2:2 9:4 10:4 11:4 |
| out/newhaven-paladin-followup.oxr | 0.13 | 1365 | 945 | 7 | 0:3 1:1 9:1 10:1 11:1 |
| out/newhaven-paladin-live.oxr | 0.13 | 1365 | 945 | 7 | 0:3 1:1 9:1 10:1 11:1 |
| out/p2-live/20_10_2026__19_35_02.oxr | 0.23 | 4660 | 2882 | 9 | 1:1 2:1 5:4 9:1 10:1 11:1 |
| out/pouch-20261102.oxr | 9.55 | 81964 | 63774 | 288 | 1:17 2:21 5:164 9:17 10:17 11:52 |
| out/refill-floor-20261105.oxr | 4.99 | 66340 | 54963 | 16 | 1:1 2:1 5:8 9:1 10:1 11:4 |
| out/session/newclient-20_10_full.oxr | 0.23 | 2077 | 1242 | 11 | 1:2 2:1 5:2 9:2 10:2 11:2 |
| out/session/newclient-20_10_main.oxr | 0.25 | 2258 | 1345 | 20 | 1:3 2:2 5:6 9:3 10:3 11:3 |
| out/session/newhaven-live-22_39_15.oxr | 0.96 | 11273 | 7754 | 5 | 1:1 2:1 9:1 10:1 11:1 |
| tests/fixtures/newhaven-18_10_2026__14_58_2.oxr | 1.78 | 25704 | 19153 | 78 | 1:11 2:1 5:29 9:10 10:10 11:17 |
| tests/fixtures/s6-run11-newhaven.oxr | 5.04 | 64428 | 45289 | 21 | 1:4 2:4 9:5 10:4 11:4 |
| tests/fixtures/s6-run12-newhaven.oxr | 5.92 | 74845 | 52810 | 21 | 1:4 2:4 9:5 10:4 11:4 |
| tests/fixtures/s6-run9-newhaven.oxr | 0.62 | 9197 | 6248 | 36 | 0:9 1:4 2:1 5:9 9:4 10:4 11:5 |
| tests/fixtures/session-2026-10-18.oxr | 0.08 | 620 | 285 | 4 | 1:1 9:1 10:1 11:1 |

## 3. Per-subtype result

`length` = bytes including opcode and subtype byte.

| sub | name | count | length | layout status |
|---|---|---|---|---|
| 0 | MinimapMarker | 29 | 14,21,22,23,24,26,50 | confirmed (pos + type + u16-len string) |
| 1 | DiscoveryData | 165 | 378 (125×), 382 (40×) | confirmed |
| 2 | ActiveRaid | 119 | 8 | confirmed (pos u16,u16,u8 + u8 state) |
| 3 | ImminentRaidMainArea | 0 | — | never observed |
| 4 | ImminentRaidSubArea | 0 | — | never observed |
| 5 | SetDiscoveryArea | 597 | 7,13,19,25,31,37,43,49 (=7+6n) | confirmed |
| 6 | Passage | 0 | — | never observed |
| 7 | SubAreaMonsters | 0 | — | never observed |
| 8 | MonsterBestiary | 0 | — | never observed |
| 9 | Donations | 164 | 231 (153×), 242 (11×) | confirmed (20 / 21 entries) |
| 10 | SetCurrentArea | 162 | 4 | confirmed (`DD 0A` + u16) |
| 11 | SetExploringArea | 259 | 4 | confirmed (`DD 0B` + u16, always 0) |

Subtypes 3, 4, 6, 7, 8 were never received by the client in 685k server packets.

## 4. Decoded examples

Login burst, `s6-run12-newhaven.oxr` segment 7 (timestamp 1792870308897):

```
0F 64 37 7F F1 7E 07              WorldEntered + FullMap, player at 32567,32497,7
...
DD 0A 18 00                       sub 10 SetCurrentArea  = 24  (Thais)
DD 0B 00 00                       sub 11 SetExploringArea = 0  (none)
C0 01 01 1F 26 0B 26 0B 82 FF D7 9F 00 00 ...   next message (0xC0), see §7
...
DD 01 08 00 0A00 00FF 4901 00FF 6001 00FF D301 00FF D201 00FF 0500 00FF 1200 00FF 3101 00FF
      00 00                       nDiscovered = 0
      A9 00 1C 00 1D 00 21 00 ... nDiscoverable = 169, ids 28,29,33,...
DD 02 D9 80 B5 7E 09 00         sub 2 raid at 32985,32437,9 state 0
DD 09 80 96 98 00 00 00 00 00 14 ...  sub 9, goal 10 000 000, 20 entries
```

Sub 1 head/tail (378 bytes, `s6-run12` seg 7 @3011):

```
head dd 01 08 00 0a 00 00 ff 49 01 00 ff 60 01 00 ff d3 01 00 ff
     d2 01 00 ff 05 00 00 ff 12 00 00 ff 31 01 00 ff 00 00 a9 00
     1c 00 1d 00 21 00 22 00 23 00 26 00 27 00 28 00 2b 00 2d 00
tail ba 01 bb 01 bc 01 bd 01 db 01 f2 01 f8 01 ff 01 04 02 06 02
     07 02 0e 02 10 02 19 02 1a 02 1b 02
```

Sub 5 with POIs, `demo-20261102.oxr` seg 4428 @332 (preceded by
`B4 1E 59 00 "You have entered the subarea Venore City. Find 3 points..."`):

```
dd 05 14 01 01 07 04  c1 80 60 7d 06 01  9f 80 47 7d 06 01
                     a7 80 80 7d 06 01  b7 80 46 7d 06 01
     area=276 active=1 poiTarget=7 poiCount=4, POIs at 32961/32096/6 ...
```

Sub 0 marker (`s6-run9` seg 6135) and sub 2 raid:

```
dd 00 bf 7c ac 7c 07 0d 04 00 "Bank"    pos 31935,31916,7 type=13 name="Bank"
dd 02 d9 80 b5 7e 09 00                 pos 32985,32437,9 state=0
```

Sub 10 / sub 11 pair at every login:

```
DD 0A 18 00 | DD 0A 19 00      area 24 (Thais) | 25 (Venore)
DD 0B 00 00                     area 0, 259/259 samples
```

## 5. Subtype 1 decoded distribution (165 messages)

Main areas (`nMain`): 125 messages carry 8 entries, 40 carry 9.

```
8-entry set  : 5, 10, 18, 305, 329, 352, 466, 467
9-entry set  : same + 24
```

- `status`: **0 in all 1,360 entries**. No 1/2/3 was ever observed.
- `progress`: **255 in 1,320 entries, 13 in 40 entries** (area 24 only).
  ⇒ progress is a 0–100 percentage with 0xFF sentinel, **not a 0–7 count**.
  status 0 co-occurs with non-zero progress, so status and progress are independent.
- `nDiscovered`: 0 in 125 messages, 1 in 40 (`[528]` 34×, `[526]` 6×).
- `nDiscoverable`: 168 or 169 ids, always the same set; 169 distinct ids observed,
  range 28–539:

```
28,29,33,34,35,38,39,40,43,45,46,47,49,50,53,54,55,57,58,59,60,61,63,64,66,
68,69,70,71,72,73,74,75,76,77,78,81,84,85,86,87,90,92,94,95,96,97,98,99,100,
101,102,104,106,107,109,110,111,112,113,114,116,117,125,127,128,129,130,131,
132,133,134,135,136,138,141,142,143,144,145,148,149,150,151,152,167,168,184,
192,195,198,200,208,209,210,213,214,217,228,235,238,239,242,243,254,256,271,
272,273,274,275,276,279,280,281,282,283,284,285,286,287,288,289,290,295,296,
297,298,299,301,302,303,308,309,312,313,314,319,354,356,357,360,361,362,365,
391,394,397,437,438,439,440,441,442,443,444,445,475,498,504,511,516,518,519,
526,537,538,539
```

The current area id sent in sub 10 (24 or 25) is **never present** in `nMain`.

## 6. Correlation with player position / area transitions

Login detection: a segment whose body starts `0F 64` (WorldEntered + FullMap, which
carries the player position). **162 logins** across the 29 files.

- Every login batch carries exactly one sub 10, one sub 11, one sub 1 and one sub 9,
  in that order (sub 2 in 25 of 29 files, sub 5 when spawning inside a discovery
  sub-area).
- Sub 10 area vs login position (x band), 162/162 consistent:

```
x 319xx -> area 24 (Thais)    22 logins
x 325xx -> area 24 (Thais)   112 logins
x 329xx -> area 25 (Venore)   13 logins
x 330xx -> area 25 (Venore)   15 logins
```

  ⇒ sub 10 carries the **main region** id (24 Thais, 25 Venore), not a sub-area id.
- Sub 5 (`SetDiscoveryArea`) is the only subtype that fires on area transitions:
  597 messages, 51 inside a login batch, 546 in movement segments later in the
  same session. 100 of them have the `You have entered the subarea X` text message
  within 400 bytes before them in the same segment.
- Sub 5 areas are always sub-areas, and only six of them appear:
  `28 Thais City`, `77 Venore Southern Swamp`, `276 Venore City`, `514 Newhaven`,
  `526 Targuna`, `528 Aragonia` (names from `server/data-global/world/world-areas.json`).
  All six are in the sub 1 discoverable list.
- Sub 5 fields: `poiTarget` = 7 in 597/597; `poiCount` 0–7 (0:400, 1:9, 2:31,
  3:60, 4:49, 5:11, 6:25, 7:12); POI `state` 1 in 674 points, 0 in 62.
  27 distinct POI positions, all absolute world coordinates
  (e.g. area 276: 32927/32071/6, 32935/32128/6, 32951/32070/6, 32961/32096/6).
- Sub 1 is **not** re-sent on area transitions: 162 of 165 messages sit in a login
  batch. The 3 exceptions are mid-session (capture.oxr/live-new.oxr seg 91412 —
  same session duplicated — and newhaven-18 seg 14977); in both cases the
  immediately preceding record is a client walk packet (0x67 / 0x65), so a client
  request (C2S 0x92 fallback) is the likely trigger.
- Sub 2 positions are absolute and stable (17 distinct, e.g. 32752/32601/15,
  32938/32420/13); state 0 in all 119.
- Sub 0 is a real map pin with name: 10 distinct markers over 5 files, e.g.
  `31935,31916,7 type 13 "Bank"`, `31951,31890,7 type 9 "Post Office"`,
  `31946,31904,7 type 3 "Depot and Multi Offline Trainings Statue"`,
  `33517,32745,7 type 19 "Morla's Cave"`.
- Sub 9 donation area ids are main ids
  (1,2,3,4,5,7,8,9,11,14,16,17,19,20,22,23,24,25,27,355,434; includes 24 and 25);
  goal is 10,000,000 in 164/164 messages; 20 or 21 entries.

## 7. Two unresolved bytes

`DD 0B 00 00` is followed at every login by a nearly constant 17-byte run

```
C0 01 01 1F 26 0B 26 0B 82 FF D7 9F 00 00 00 00 00 01
```

which is exactly the frame quoted in `albot/docs/PROTOCOL-DIFF-c9e45e2.md`
(`DD 0B 0000 C001 01 1F 250B 250B 82FF 2D9F 0000`). Two readings are consistent
with the data: 0x0B is 4 bytes and 0xC0 starts a separate message (153 of 259
`DD 0B 00 00` are followed by 0xC0, 45 by 0xB4 TextMessage, 43 by 0x85), or the run
belongs to sub 11. Nothing in the captures settles it; the 4-byte boundary is the
only reading that keeps the following text messages parseable.

## 8. Server identity

- Protocol: `15.33` (27 files) and `15.33.9d148f` (2 files: newhaven-18,
  session-2026-10-18). Build-suffixed versions are the retail client format.
- Official strings present: `https://static.tibia.com/images/store` (store catalog),
  the full official game-world list (`Aethera, Antica, Astera, Belobra, Blume, ...
  Secura, Serdebra, Sinistra`), `Today's boosted creature/boss` with CET times,
  achievement `Newhaven` / `Welcome to Newhaven` (grade 5), official NPC dialogue
  placeholders (`{bank}`, `{trade}`).
- `Inferna` appears only inside creature names (`Infernal Phantom`, `Infernal Hound`);
  it is not in the world list and never appears as a server/world identifier.
- Content is the retail New Haven/Thais/Venore map (achievement `Newhaven`,
  sub-areas named Venore City, Venore Southern Swamp, Targuna, Aragonia).

⇒ These are recordings of the **official CipSoft client on retail Tibia 15.33**,
not of an Inferna server. They are the reference behaviour to reproduce, not
evidence of what Inferna currently sends.

## 9. What this proves

- The client receives `0xDD` as batched, unframed game messages; sub 1/10/11/9 are
  enough to reconstruct the Cyclopedia map state at login.
- Login state = `SetCurrentArea(main region)` then `SetExploringArea(0)` then
  `DiscoveryData(main areas + discovered + discoverable)` then `Donations`.
- `progress` is 0–100 with 0xFF sentinel, not 0–7.
- `status` 0 is compatible with non-zero progress; no status other than 0 occurs.
- `DiscoveryData` at login is a full dump (169 discoverable ids), not a delta.
- Area transitions are driven by `SetDiscoveryArea` (sub 5) with absolute POI
  positions and `poiTarget = 7`; `DiscoveryData` is not re-sent.
- `SetExploringArea` was 0 in every sample; the client never saw a non-zero value
  in 685k server packets.

## 10. What this does not prove

- The 3/4/6/7/8 subtypes were never sent by the retail server in this content;
  their layouts are untested against a real client.
- `status` 1/2/3 semantics and `state` 0/1 semantics of POIs are unobserved beyond
  "0 occurs with progress>0" and "1 dominates".
- Whether `nMain` is a full list or a filtered one: the 8 fixed ids are never
  explained by the captures, and 24 only appears with 13% progress.
- The 17-byte run after `DD 0B` (§7) is unattributed.
- Sub 11 non-zero semantics: no sample exists.
- No client->server Cyclopedia request was isolated; the mid-session sub 1 cases
  are correlated with a preceding walk, not with a parsed request.
- Retail server behaviour ≠ Inferna server behaviour; the Inferna C++ sender must
  be checked against §3/§5, not assumed equal.
