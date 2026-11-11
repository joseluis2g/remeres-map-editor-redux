# ANALYSIS — flujo actual, consumidores y datos

Referencia medida: `server/data-global/world/world.otbm`, 53,471,153 B gzip.
Mundo: 123 cuadrantes 256×256, 1208 páginas (cuadrante, piso), 19.49M nodos de
tile, 6.13M nodos de ítem, 109,744 house tiles, 35 towns, 18 waypoints.

Baseline del editor (de `docs/quality/save-load/ANALYSIS.md`): load total
6.6–7.1 s, save total 14.2–14.4 s, tiles 11.3–11.7 s, spawns 2.9–3.2 s.

## 1. qué existe hoy

### editor

- `source/map/spatial_hash_grid.h:18-24`: celdas 64×64, nodos 4×4, 16 pisos.
- `source/map/basemap.h:92`: `tiles()` itera todas las celdas pobladas;
  `getTile` resuelve por celda + nodo.
- `source/rendering/core/chunk_cache_manager.h:198-205`: chunks 16×16, margen
  de 32 chunks (512 tiles), presupuesto de bake 8 ms/frame, prune cada 120
  frames y LRU por `last_accessed_frame`. Es el patrón que `PageStore` debe
  reutilizar.
- `source/rendering/drawers/minimap_cache.h:25`: minimapa en texturas de
  512×512 por piso, construidas bajo demanda para páginas visibles.
- `source/editor/persistence/editor_persistence.cpp:54`: save con backup `~`,
  marker de crash, barra cancelable, rollback y rotación.
- `docs/quality/save-load/PLAN.md` T5: temp + fsync + replace atómico. Mismo
  patrón que necesita el commit del manifiesto.

### servidor

- `src/map/map_const.hpp:31`: `SECTOR_SIZE = 16` (runtime).
- `src/map/utils/mapsector.hpp:67`: `MapSector` con floors, dirty flag y
  `floorBits`.
- `src/io/iomapsectorstore.{hpp,cpp}` (commit `0f545b13`): overlay incremental
  de mutaciones por sector 16×16 en `data/<pack>/world/<map>-sectors/*.otbms`,
  con escritura temp + rename. Ya existe la semántica de "solo lo sucio".
  CrystalServer usa 16×16, no los 32×32 de CipSoft; el plan no cambia ese
  tamaño: la página de 256 es múltiplo de ambos y el "sector 32" queda como
  referencia histórica, no como unidad de runtime del servidor.
- `src/map/house/house.hpp:92`: `HouseTileList` guarda `shared_ptr<HouseTile>`.
- `src/io/iomap.cpp:103`: carga monolítica; `:208` parsea tile areas; `:318`
  aplica `OTBM_TILE_ZONE`; `:346` inserta el tile.
- `config.lua.dist:489-494`: `toggleSectorStore = false` por defecto.

### punto de partida del "brother"

El trabajo de sectores del servidor es un overlay de persistencia, no un
cambio de carga: el mapa base sigue siendo un `world.otbm` completo. El plan
lo reutiliza como capa de mutaciones y agrega la capa que falta: el bundle
base paginado.

## 2. flujo de carga actual

### editor

```
EditorManager::LoadMap                    editor/managers/editor_manager.cpp:348
  IOMapOTBM::getVersionInfo               :364
  ClientVersion::getByItemsVersion        :375
  EditorFactory::LoadFromFile             :402
    Map::open                             map/map.cpp:84
      IOMapOTBM::loadMapFromDisk          io/iomap_otbm.cpp:219
        gzip inflate 0..5%                :223-258
        loadMapFast                       :374
          pre-scan de nodos 5%            :462-546
          preallocateCells                :549
          lectura paralela por bloque     :561-628
          towns/waypoints                 :653-660
        sidecars XML (monster/npc/house/zones/waypoint) :270-365
        SetLoadDone(100)                  :370
  MapTab + FitToMap                       editor_manager.cpp:409-419
  minimap invalidate + update             :434-435
```

El loader ya agrupa por bloque de 256 con `bx % 256 == 0` y
`by % 256 == 0` (`iomap_otbm.cpp:500`). El writer emite un `OTBM_TILE_AREA`
nuevo cuando cambia el piso o se sale de la ventana de 256
(`tile_serialization_otbm.cpp:346`).

### servidor

```
Map::load                                  src/map/map.cpp:44
  IOMap::loadMap                           src/io/iomap.cpp:103
    parseMapDataAttributes                 :175
    parseTileArea                          :208
      setBasicTile                         :346
    parseTowns / parseWaypoints            :355 / :381
  loadHouseInfo / spawns / zones / Lua     (boot)
  SectorStore::initialize                  iomapsectorstore.cpp:171
  SectorStore::activate                    :201
```

## 3. flujo de guardado actual

```
EditorPersistence::saveMap                 editor/persistence/editor_persistence.cpp:54
  renombrar existentes a "~"               :112-160
  crash marker                             :163
  CreateLoadBar                            :173
  IOMapOTBM::saveMap                       :178
    saveMapToDisk
      writeTileData                        io/otbm/tile_serialization_otbm.cpp:292
      spawns (monster+npc, un pase)        map_xml_io.cpp:231
      houses / zones / waypoints
  rollback si falla/cancela                :187-257
  rotación de backups                      :287-340
  clearChanges                             :~342
```

El stage de spawns recorre las 53,788 áreas y escanea el radio de cada una
(`map_xml_io.cpp:258-320`): 2.9–3.2 s. El costo es el escaneo, no los bytes.

## 4. consumidores que hoy asumen mapa completo

| consumidor | evidencia | qué pasa si falta una página |
|---|---|---|
| minimapa | `minimap_cache.cpp:115` recorre tiles del rect visible | huecos y carga forzada de todo el mapa al zoom-out |
| búsqueda | `map_search.cpp:118,167` | resultados incompletos silenciosos |
| replace | `replace_tool/replacement_engine.cpp:130` | reemplazo parcial |
| estadísticas | `map_statistics.cpp:15` | conteos menores al mapa real |
| rebuild de zonas | `zone_index.cpp:330` | zonas sin tiles |
| cambio de versión | `map_version_changer.cpp:77` | tiles sin convertir |
| cleaner de unreachables | `unreachable_cleaner.h:51` (flood fill global) | islas y falsos positivos |
| export de minimapa | `minimap_exporter_images.cpp:84` | pisos incompletos |
| import de mapa | `editor_persistence.cpp:602` | merge parcial |
| save de spawns | `map_xml_io.cpp:258` | criaturas perdidas |
| Lua | `lua/lua_api_map.*` | `getTile` nil inesperado |
| live editing | `live/live_*` | acciones sobre tiles ausentes |
| ingame preview | `ingame_preview/*` | viewport vacío |
| undo/redo | `editor/action.*` guarda `Tile*`/`Item*` | punteros colgados al descargar |
| selección/copy | `editor/selection.*` | posiciones sin tile |
| brushes con borde | `brushes/*border_calculator*` lee vecinos | bordes incorrectos en el seam |

Cada fila es un ítem del plan, no un detalle.

## 5. datos medidos (mundo de referencia)

| métrica | valor |
|---|---|
| archivo comprimido | 53,471,153 B |
| descomprimido | 190,130,926 B (3.56×) |
| nodos de tile | 19,492,788 |
| nodos de ítem | 6,130,251 |
| nodos `OTBM_TILE_AREA` actuales | 171,381 |
| área actual: mediana / media / máx | 976 B / 1,109 B / 17,064 B |
| cuadrantes 256×256 | 123 |
| páginas (cuadrante, piso) | 1,208 |
| página: mediana / media / máx sin comprimir | 75,368 B / 157,392 B / 875,215 B |
| tiles por página: mediana / media / máx | 7,024 / 16,136 / 65,536 |
| páginas > 500 KB sin comprimir | 85 |
| páginas > 1 MB sin comprimir | 0 |
| cuadrantes con 16 pisos | 42 |
| cuadrantes con 1 piso | 25 |
| páginas con < 16 tiles | 81 |
| house tiles | 109,744 |
| towns / waypoints | 35 / 18 |
| zone links / zonas distintas | 476 / 1 |

Método: parser de nodos OTBM sobre el gzip descomprimido, agregando cada
`OTBM_TILE_AREA` por `(base_x >> 8, base_y >> 8, base_z)`.

## 6. referencia histórica

| fuente | dato | uso en el plan |
|---|---|---|
| CipSoft 7.x, servidor (fusion32/tibia-game) | `TSector` 32×32 por piso; matriz 3D; `STATUS_FREE/LOADED/SWAPPED`; swap LRU a `.swp`; `.dat` como parche; pool de objetos | define sector lógico, dirty set y swap futuro |
| CipSoft 7.7 local (`tibia-game.tarball`) | `MAPPATH`/`ORIGMAPPATH`; 9,873 `.sec` en cada uno; 2,612 sectores y 55,735 tiles distintos; `SaveSector` temp `~`; `cannot patch ORIGMAP` | modelo base/live y límites de escritura |
| CipSoft 7.x, cliente | automapa en archivos de 256×256 por piso, nombre `xxxyyyzz.map` (x/256, y/256, z) | define cuadrante y nombre de página |
| 7.5 binario | `XXXYYYZ.sec`, coordenadas de sector en hex, 32×32 | referencia de nomenclatura |
| 7.7 texto | `XXXX-YYYY-ZZ.sec`, decimal, 32×32 | referencia de nomenclatura |
| `danilopucci/cipsoft-binary-sector-converter` | layout binario: header, flags 32×32, stream comprimido | evidencia del grid y del dirty por sector |
| `tibiamaps.io/guides/map-file-format` | `*.map` 256×256, 3 secciones, coordenadas 124..132 | rango real del mundo y tamaño de cuadrante |
| `rookgaard/MinimapEditor` | carga de `.map` 256×256 y `.otmm` | precedente de mips de minimapa |

Nota de evidencia: `fusion32/tibia-game` responde HTTP 451 desde esta
máquina (código decompilado de CipSoft). Los datos usados vienen de la
documentación pública del repo, del README del converter, de los hilos de
OTLand y del tarball local del servidor 7.7 que el operador tiene en
`C:\Users\user\Downloads\tibia-game.tarball`. No se vendoriza código
decompilado ni datos del juego en el repo; el detalle está en
`EVIDENCE-7.7.md`.

## 7. hallazgos que cambian el diseño

1. **El archivo actual no está ordenado por piso.** El writer itera los 16
   pisos dentro de cada nodo 4×4, así que abre un área nueva cada vez que
   cambia `z`. Por eso hay 171,381 áreas para 123 cuadrantes. Sectorizar es
   un repack completo (orden z, y, x), no un corte por bytes.
2. **Una página es barata.** Mediana 75 KB sin comprimir, 0 páginas > 1 MB.
   Cargar 9–16 páginas por viewport cuesta, estimado por proporción del load
   actual, 5–8 ms por página; el presupuesto de 8 ms p99 es plausible.
3. **El save monolítico reescribe todo por un tile.** Con páginas, un save
   normal toca 1–3 archivos de ~20 KB gzip. El save completo sigue existiendo
   para export.
4. **El spawn save depende de los tiles.** El registro de criaturas en RAM
   (por área) elimina el escaneo de 2.9–3.2 s y es requisito para descargar
   páginas con criaturas.
5. **El undo guarda punteros.** Sin pinning, descargar una página deja el
   historial colgado. Es una decisión de arquitectura, no un bug menor.
6. **El minimapa fuerza todo el mapa al zoom-out.** Con páginas hay que
   desacoplarlo: mips por página generados en el repack, no muestreo de tiles.
7. **El servidor tiene dos problemas distintos.** Cargar por páginas (S1) es
   barato y paralelo; descargar páginas (S2/S3) choca con casas, zonas,
   criaturas y `shared_ptr`. Van separados.
8. **Ya existe el patrón de LRU.** `ChunkCacheManager` resolvió presupuesto,
   prune y dirty por frame; `PageStore` debe copiar esa forma, no inventar
   otra.
9. **Ya existe el patrón de commit atómico.** El SPEC de save/load tiene
   T5/T6; el manifiesto y las páginas usan el mismo helper.
10. **Hay colisión de nombres.** El servidor ya usa `<map>-sectors/` para
   mutaciones. Las páginas base van en `sectors/` y conviene renombrar el
   overlay a `world-live/` con compatibilidad de lectura.
11. **La base y el live son datasets distintos, no dos formatos del mismo
   archivo.** El 7.7 guarda la base prístina en `origmap/` y la copia viva en
   `map/`; el servidor escribe solo la segunda (`cannot patch ORIGMAP`). El
   bundle es la base; el live del servidor va aparte, y el editor no lo pisa
   al guardar. `SectorStore` ya implementa el delta; falta el nombre, el
   tamaño de archivo 32×32 y el swap `.swp`.

## 8. preguntas abiertas para el operador

1. ¿página 256×256 (recomendado) o 128×128? 128 duplica archivos y baja el
   costo de carga por página; 256 ya coincide con el loader y el automapa.
2. ¿el bundle es el formato por defecto para mapas nuevos, con export
   monolítico a mano? (recomendado sí).
3. ¿presupuesto de RAM por mapa en el editor: 512 MB por defecto?
   Requiere medir el RSS del mapa completo antes de fijarlo.
4. ¿autosave de páginas sucias cada N minutos además de Ctrl+S? (opcional,
   P6).
5. ¿S2 del servidor (carga perezosa) entra en este mismo esfuerzo o se decide
   con telemetría de S1? (recomendado: decidir después de S1).
