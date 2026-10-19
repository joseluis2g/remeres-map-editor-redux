# VERIFY — save/load pipeline

Only evidence goes here. A claim without a number, hash or screenshot is not evidence.
Every row cites the method used.

## Reference setup

- Build: `build-vs2022/Release` (MSVC Release). The app reads `config.toml` **from the
  working directory**, and finds its assets relative to the executable, so run it from
  `build-vs2022/Release`.
- Reference map: `C:\Users\user\AppData\Local\Temp\opencode\mapref\world.otbm`
  (copy of the user's `world.otbm`, 53,252,872 B) + its sidecar XMLs.
  Never save into the user's server directory (C8).
- Harness: `C:\Users\user\.config\opencode\skills\redux-harness\scripts\RmeAuto.ps1`
  (`[Rme]::GetMain`, `ByTitle`, `Shot`, `Dismiss`, `PostMessage`, `SetWindowPos`).
- Menu command: `WM_COMMAND 0x0111`, `wParam = 6003` = Save
  (`MAIN_FRAME_MENU 6001 + ActionID`).

## Recipes

### 1. Load and wait until the map is ready

```powershell
$p = Start-Process rme.exe -WorkingDirectory $bd -ArgumentList "`"$map`"" -PassThru `
     -RedirectStandardOutput "$bd\run.log" -RedirectStandardError "$bd\run.err"
$main = [IntPtr]::Zero
while ((Get-Date) -lt $deadline) {
  $m = [Rme]::GetMain([uint32]$p.Id); if ($m -ne [IntPtr]::Zero) { $main = $m }
  if ($m -ne [IntPtr]::Zero -and [Rme]::Title($m) -match '\.otbm') { break }
  [void][Rme]::Dismiss([uint32]$p.Id)     # dismiss loader dialogs/warnings
  Start-Sleep -Milliseconds 250
}
```

Title contains the map name only after a successful load — use it, not a timer.

### 2. Capture dialog text (progress / stage names)

```powershell
# EnumWindows + EnumChildWindows, GetWindowText on visible children
$d = [Dlg]::ByTitle([uint32]$p.Id, 'Saving')
foreach ($t in [Dlg]::Texts($d)) { $t }
```

Poll every 20–40 ms to catch short stages. `wxGenericProgressDialog` exposes its
message as a child static text; screenshots (`[Rme]::Shot`) are the fallback.

### 3. Save and time it

```powershell
[void][Rme]::PostMessage($main, 0x0111, [IntPtr]6003, [IntPtr]::Zero)
# wait until a dialog titled 'Saving' appears, then until it disappears
```

Measure from the post to the dialog disappearing. **Do not** break early: a modal
dialog swallows `WM_COMMAND`, so posting during a load silently does nothing (this
produced an invalid byte-comparison run once).

### 4. Byte-identical comparison (determinism)

The binary must live in `build-vs2022/Release` (assets are resolved next to it).

1. keep the previous binary as `Release\rme-before.exe`;
2. fresh copy of the reference map for each run;
3. save with each binary, same input bytes;
4. `Get-FileHash -Algorithm SHA256` on every sidecar XML.

Compare multi-MB XML by hash, not by eye. A 2 KB delta in a 10 MB file is invisible
in a diff preview but is a behaviour change (see B4).

### 5. Drag test (modal input block)

```powershell
Add-Type -TypeDefinition 'using System;using System.Runtime.InteropServices;
public class Mouse { [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
[DllImport("user32.dll")] public static extern void mouse_event(uint f,uint dx,uint dy,uint d,IntPtr e); }'
# caption centre -> left down -> move +320,+180 -> left up
```

Assert the frame rect (e.g. `2100,60 3700,960`) is unchanged after the drag.

### 6. Status bar / result line

Status field 0 is overwritten by the FPS tick within a frame. Screenshot immediately or
read the log line instead (`Map saved: …`, `Map loaded: …`). Crop the status strip with
`Graphics.CopyFromScreen` to keep the image small.

### 7. Peak memory

```powershell
$p = Get-Process -Id $pid; $p.PeakWorkingSet64   # after the save completes
```

Read after the save, before closing, on a freshly loaded map (same state each run).

### 8. Crash / cancel

- **Cancel**: post the save, then post `WM_COMMAND` to the dialog's Cancel button or
  send `BM_CLICK` to it; assert `Cancelling...` within 250 ms, then the canonical file
  parses and no `.tmp`/`~` remain.
- **Kill**: `Stop-Process -Id $pid -Force` mid-write; then load the canonical file and
  assert it is the previous generation. `~` + `.saving.txt` may remain (expected on
  the rename-away model, must not on the temp+replace model after T5).

### 9. Automated round-trip and failure-path test (T10, T11)

`tests/test_save_load_roundtrip.cpp` links the editor's object library, so it runs
the real `IOMapOTBM` and `MapXMLIO` writers with no dialog or harness:

1. builds a small OTBM 5 map in memory (2 spawn tiles, 1 house tile + zone,
   1 house exit tile, 1 waypoint tile) and saves generation A;
2. loads A with `IOMapOTBM::loadMap` and saves generation B;
3. compares tiles/spawns/houses/zones/waypoints and the SHA256 of
   `fixture-monster.xml`, `fixture-npc.xml`, `fixture-house.xml`,
   `fixture-zones.xml` and `fixture-waypoint.xml` between A and B;
4. makes the canonical OTBM read-only, attempts a save and asserts it fails
   while the previous bytes stay identical; repeats with `fixture-monster.xml`;
5. asserts no `.tmp` or `~` files remain after the successful saves.

Every path is under one directory in the system temp directory and is removed at
the end; the user's map directory is never touched.

```powershell
cmake --build build-vs2022 --config Release `
  --target rme_save_load_roundtrip_test --parallel 12

ctest --test-dir build-vs2022 -C Release `
  -R save_load_roundtrip --output-on-failure
```

The executable prints the SHA256 of each sidecar and the counts, so a failure
names the file that drifted.

## Evidence log

| date | metric | baseline | now | method |
|---|---|---|---|---|
| 2026-10-19 | M2 spawn stage | 6.8 s frozen | 2.9–3.2 s moving | dialog text @25 ms + stage log |
| 2026-10-19 | M1 save total | 18.7 s | 14.2–14.4 s | post → dialog gone |
| 2026-10-19 | M3 load total | 6.6–7.1 s | 6.6–7.1 s | `Map loaded` log line |
| 2026-10-19 | M7 spawn XML determinism | unknown | identical | SHA256, same input, two binaries |
| 2026-10-18 | M4 closing dialog centred | off-monitor | centred, 2722,472–3078,547 | window rects |
| 2026-10-19 | V4 not draggable | yes (tool frame) | no | real mouse drag |
| 2026-10-19 | M6 partial canonical file | possible | **unmeasured** (T5) | kill mid-write |
| 2026-10-19 | M9 peak memory | **unmeasured** | — | `PeakWorkingSet64` (T13) |
| 2026-10-19 | M5 cancel latency | **unmeasured** | — | cancel click (T11) |
| 2026-10-19 | T10 sidecar determinism | manual §4 only | 5/5 SHA256 equal (`monster 560cf1ed…`, `npc a7eff537…`, `house d36d4b88…`, `zones 0c1865f4…`, `waypoint bcab7150…`) | `rme_save_load_roundtrip_test` |
| 2026-10-19 | T10 counts round-trip | — | tiles 5, spawns 2, houses 1, zones 1, waypoints 1 in A and B | same test output |
| 2026-10-19 | T11 canonical on failed OTBM write | unmeasured | save returned false, canonical SHA256 unchanged | read-only canonical, same test |
| 2026-10-19 | T11 canonical on failed sidecar write | unmeasured | save returned false, `fixture-monster.xml` SHA256 unchanged | read-only sidecar, same test |
| 2026-10-19 | T11 no `.tmp`/`~` after success | — | none | recursive scan of the temp fixture |
| 2026-10-19 | T10/T11 test runtime | — | 0.15–0.25 s | `ctest -R save_load_roundtrip` |

## Pitfalls seen during this work

- Modal dialog (load/save) swallows `WM_COMMAND`; posting a save during a load does
  nothing and looks like a fast save.
- Copying `rme.exe` outside `Release` breaks asset/version resolution → map load fails.
- Killing a process mid-save leaves `world.otbm~` + partial XML; the map copy must be
  discarded and re-created from the source.
- `wxGenericProgressDialog` repaints per `Update()`; a stage with one percent for
  6.8 s means the writer does not report, not that it is hung.
- Status field 0 is shared with the FPS tick; result lines are ephemeral.
- Two monitors: the editor may be on DISPLAY2 (1920..3840); centre checks must compare
  against the frame rect, not the primary screen.
