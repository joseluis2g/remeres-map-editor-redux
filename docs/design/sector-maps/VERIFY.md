# VERIFY — mapas en sectores

Una fila por métrica, con comando y número. Sin adjetivos.

## P1 — formato y CLIMáquina: dev workstation, MSVC 19.44, Release, `build-sectorize`.
Input: `server/data-global/world/world.otbm` (53,471,153 B gzip).
Comando base:

```
cmake -S tools/sectorize -B build-sectorize -G "Visual Studio 17 2022" -A x64
cmake --build build-sectorize --config Release --parallel 8
rme-sectors split <world.otbm> <bundle> --jobs 8
rme-sectors verify <bundle>/world.sectors.json --deep
rme-sectors merge <bundle>/world.sectors.json <out.otbm>
```

| # | métrica | objetivo | resultado | evidencia |
|---|---|---|---|---|
| P1.1 | split del mundo de referencia | ≤ 30 s | **4.2 s** | 1,208 páginas, 19,492,788 tiles |
| P1.2 | páginas generadas | 1,208 | **1,208** | manifest |
| P1.3 | tiles preservados | 19,492,788 | **19,492,788** | manifest + verify |
| P1.4 | house tiles preservados | 109,744 | **109,744** | houses index + verify |
| P1.5 | casas | — | **995** | houses index |
| P1.6 | page bytes | ~54 MB | **54,509,958 B** | manifest |
| P1.7 | verify --deep | ok ≤ 10 s | **ok, 2.6 s** | 1,208 páginas, hashes, house index |
| P1.8 | merge | ≤ 20 s | **4.5 s** | 54,722,384 B, 19,492,788 tiles |
| P1.9 | round-trip split→merge→split | pages idénticas | **equal** | `rme-sectors diff`, 0 cambios |
| P1.10 | tests unitarios | verdes | **ok** | `sector-bundle-tests` |
| P1.11 | determinismo del manifiesto | byte-idéntico | **ok** | test `manifest deterministic` |
| P1.12 | corrupción detectada | sí | **sí** | test `corruption detected` |

Detalle del round-trip real:

```
rme-sectors split world.otbm sector-world          -> 1,208 pages, 54,509,958 B
rme-sectors merge sector-world/world.sectors.json world-merged.otbm
                                                   -> 54,722,384 B
rme-sectors split world-merged.otbm sector-world-merged
                                                   -> 1,208 pages, 54,509,958 B
rme-sectors diff sector-world/world.sectors.json sector-world-merged/world-merged.sectors.json
                                                   -> equal
```

Los hashes de página, el global y los sidecars coinciden. La única diferencia
esperada es el nombre del mapa (`world` vs `world-merged`) y el nombre del
manifiesto; `diff` no los compara porque no son contenido.

## floor reset (refresh)

| # | métrica | resultado | evidencia |
|---|---|---|---|
| R.1 | servidor compila con el reset | **ok** | `cmake --build ... --target crystalserver`, MSVC 19.44 |
| R.2 | flag OTBM Refresh se lee y se escribe en el live | **ok** | `OTBM_TILEFLAG_REFRESH` / `packTileFlags` bit 5 |
| R.3 | snapshot de tile base | **ok** | `SectorStore::captureTile` / `restoreTile` |
| R.4 | limpieza por chunks 64×64×16, sólo tocados | **ok** | `RefreshManager::process` / `touch` |
| R.5 | edad persistente por chunk | **ok** | `world/<map>-refresh.state` |
| R.6 | casas map-owned con migración | **ok** | `toggleMapOwnsHouseItems`, `world/<map>-houses.migrated` |
| R.7 | import de la máscara Refresh del 7.7 | **ok** | 689,728 tiles, 99.33% de 694,421 posiciones |
| R.8 | OTBM marcado conserva el mapa | **ok** | 19,492,788 tiles, 109,744 house tiles, towns/waypoints |
| R.9 | split+verify del OTBM marcado | **ok** | 1,208 páginas, verify --deep ok |
| R.10 | runtime con jugador | **no ejecutado** | no se levanta Crystal en esta sesión |

Tiles refreshable en el mundo de referencia: **8** (en el 7.7 original,
694,625). El operador debe marcarlos con el brush `Refresh`; sin marcas el
sistema queda inerte.

## límites conocidos de P1

- Los mips de minimapa no se generan en el CLI (necesitan la paleta de ítems
  del editor). Quedan para P2, como dice `PLAN.md`.
- El CLI enlaza zlib por DLL en Windows. En la máquina de desarrollo hay que
  agregar `...\vcpkg_installed\x64-windows\bin` al `PATH` para correr los
  binarios; el build principal del editor ya resuelve esto.
- `split` no verifica el bundle al terminar; el flujo es `split` y `verify`.
  P2 puede encadenarlo.
