# PLAN — mapas en sectores (pase medio)

Ejecución por olas. Una rama y un PR por ola (`AGENTS.md` regla 3). Cada ola
cierra con evidencia en `VERIFY` (se crea en la ola 1, patrón
`docs/quality/save-load/VERIFY.md`).

Rama base del editor: `master`. Del servidor: su rama por defecto. Las ramas
de este plan se cortan de ahí, no de `perf/save-compression-level`.

## dependencias

- `util/atomic_file` (temp + fsync + replace) — lo introduce la ola 1 si
  `fix/save-atomic-replace` (SPEC T5) no está mergeado todavía. No se
  duplica: si T5 entra primero, se reutiliza.
- `SpatialChangeTracker` ya emite chunks 16×16; una página son 16×16 chunks.
  La ola 2 engancha un listener para acumular páginas sucias.
- `ChunkCacheManager` es el molde de LRU/presupuesto/eviction de la ola 3.
- `SectorStore` del servidor (`0f545b13`) se mantiene como overlay de
  mutaciones; no se reescribe en este plan.

## métricas de referencia

| métrica | baseline | objetivo |
|---|---|---|
| abrir mapa (editor) | 6.6–7.1 s | ≤ 1.5 s a primer frame (P3); ≤ 2.5 s carga completa (P2) |
| save por edición | 14.2–14.4 s | ≤ 300 ms (1–3 páginas) |
| save completo | 14.2–14.4 s | ≤ 10 s (paralelo) |
| spawn save | 2.9–3.2 s | ≤ 250 ms (registro) |
| carga de página | — | mediana ≤ 4 ms, p99 ≤ 8 ms |
| RAM residente editor | mapa completo (medir) | ≤ 512 MB (configurable) |
| páginas del mundo ref | — | 1,208 |

## olas

| ola | rama | objetivo | entregable |
|---|---|---|---|
| P0 | `docs/sector-maps-plan` | plan y formato | estos 4 documentos |
| P1 | `feature/sector-bundle-core` | formato + CLI | split/merge/verify/diff, commit atómico, tests |
| P2 | `feature/sector-editor-load` | editor sobre bundle, residencia completa | abrir/guardar bundle, dirty-page save, registro de spawns, índice de casas |
| P3 | `feature/sector-page-manager` | carga dinámica | `PageStore`, prefetch por viewport, eviction limpia, pinning |
| P4 | `feature/sector-global-tools` | herramientas globales | búsqueda, replace, stats, cleaner, versión, export, zonas por streaming |
| P5 | `feature/sector-durability` | durabilidad | crash matrix, `.prev`, retención, recuperación al abrir |
| P6 | `feature/sector-editor-ux` | flujo de trabajo | overlay de páginas, presupuesto, navegación, autosave opcional |
| P7 | server `feat/sector-base-load` | servidor S1 | carga base desde bundle, fallback monolítico |
| P8 | server `feat/sector-lazy-load` | servidor S2 (gate) | carga perezosa sin eviction |
| P9 | `chore/sector-migration` | migración | mundo de producción sectorizado + deploy + rollback |
| P10 | `docs/sector-maps-handoff` | cierre | guía, evidencia, deuda |

P2 es el mínimo shippable. Si P3 no pasa sus gates, el producto se queda en
P2 (bundle + residencia completa + save rápido) sin romper nada.

---

## P1 — formato y CLI

Objetivo: demostrar que el bundle es correcto y determinista sin tocar el
editor. Todo el I/O de páginas entra acá.

Pasos:

1. `map/sector/sector_geometry.h/.cpp`: `PageSize=256`, `SectorSize=32`,
   `page_of(x,y,z)`, `page_base()`, `cells_of_page()`, validación de rangos.
2. `util/atomic_file.h/.cpp`: `ReplaceFile(tmp,target)`, `FsyncFile`,
   `FsyncDirectory` (Windows/POSIX).
2b. `io/progress_sink.h`: interfaz mínima (`text`, `percent`, `cancelled`)
   con adaptador a `g_gui` para el editor y sink de consola para el CLI. El
   I/O deja de llamar `g_gui` directo.
3. `map/sector/map_bundle.h/.cpp`: parse/validate/serialize del manifiesto
   (nlohmann-json), `generation`, hashes SHA-256, M1–M5.
4. `map/sector/page_reader.h/.cpp`: leer una página a un `Map` (reutiliza
   `FastOTBMStream` y `TileSerializationOTBM::readTileArea`).
5. `map/sector/page_writer.h/.cpp`: escribir una página desde un área;
   reutiliza `NodeFileWriteHandle` + `serializeTile`, un solo
   `OTBM_TILE_AREA`.
6. `io/sector_bundle_io.{h,cpp}`: split/merge a nivel de áreas:
   - split: pasada 1 asigna `OTBM_TILE_AREA` a página y guarda rangos;
     pasada 2 copia nodos de tile verbatim bajo un área por página.
   - merge: global + páginas en orden `(z,qy,qx)`.
7. `tools/sectorize_main.cpp` + target `rme-sectors` con CMake propio
   (`tools/sectorize/CMakeLists.txt`, sin wx): subcomandos
   `split|merge|verify|diff`.
8. `world-houses.idx`: generación y lectura; tests de tamaño. Los mips de
   minimapa quedan para P2 (necesitan la paleta de ítems del editor).
9. Tests:
   - unitarios de geometría y manifiesto.
   - round-trip sobre fixture chico y sobre el mundo de referencia:
     split → merge → split; hashes de página iguales; conteos semánticos
     iguales (tiles, house tiles, ítems, towns, waypoints, zonas).
   - determinismo: dos splits del mismo input → manifiesto byte-idéntico.
   - corrupción: hash malo, página faltante, `qx/qy` fuera de base, página
     duplicada, versión de ítems distinta.
   - fixture con área no alineada a 256: el split la re-emite por página y el
     merge conserva cada tile.

Archivos nuevos (editor):

```
source/map/sector/sector_geometry.{h,cpp}
source/map/sector/map_bundle.{h,cpp}
source/map/sector/page_reader.{h,cpp}
source/map/sector/page_writer.{h,cpp}
source/map/sector/houses_index.{h,cpp}
source/io/sector_bundle_io.{h,cpp}
source/io/progress_sink.h
source/util/atomic_file.{h,cpp}
source/util/sha256.{h,cpp}
source/tools/sectorize_main.cpp
tools/sectorize/CMakeLists.txt
tests/test_sector_bundle_cpp.cpp
```

Aceptación:

- `split` del mundo de referencia ≤ 30 s; `merge` ≤ 20 s; `verify` ≤ 10 s.
- 1,208 páginas, 19,492,788 nodos de tile, 109,744 house tiles, 35 towns,
  18 waypoints; 0 páginas > 1 MB; 0 páginas sin tiles escritas.
- `split` dos veces → manifiesto y páginas byte-idénticos.
- `merge` → OTBM que abre en el editor y en el servidor con los mismos
  conteos y spot checks de tiles (incluye ítems con atributos, contenedores,
  casas y zonas).
- `verify` detecta los 5 casos de corrupción del test (hash, faltante, base,
  duplicado, versión).
- Ninguna página excede 256×256 ni su base.

Riesgos: orden de tiles y `z` (ver ANALYSIS hallazgo 1); offsets locales;
gzip por archivo; nombres de archivo en Windows.

---

## P2 — editor sobre bundle, residencia completa

Objetivo: el editor usa el bundle como formato de trabajo, pero sigue
cargando todo en RAM. Sin paging todavía. Entrega el save rápido.

Pasos:

1. `Map` gana `MapBundle` + `PageDirtySet` y metadatos
   (`width/height/description/tile_count`) tomados del manifiesto. `PageStore`
   (con eviction) llega en P3; acá todas las páginas quedan residentes.
2. Ruta de apertura:
   - `EditorManager::LoadMap` y `EditorPersistence::loadMap` aceptan
     `*.sectors.json`.
   - `IOMapOTBM::getVersionInfo`/`peekStartupInfo` delegan al manifiesto
     cuando la ruta termina en `.sectors.json` (welcome, recent files,
     drag&drop, título).
   - carga: global → sidecars → páginas en paralelo → houses idx → índice de
     zonas.
   - título = nombre del bundle; recent files guardan la ruta del manifiesto;
     Map Properties lee/escribe `width/height/description` del manifiesto y
     marca el global como sucio.
3. Registro de spawns (requisito de paging y del save rápido):
   - `SpawnArea` con centro/radio/kinds/npc size + lista de criaturas
     (nombre, spawntime, dirección, weight, alternativas).
   - carga desde monster/npc XML sin depender de tiles.
   - materialización de criaturas sobre tiles al cargar página; escritura de
     vuelta al registro al editar/mover/borrar.
   - save de spawns desde el registro: sin escaneo de radio.
4. Dirty-page tracking: listener de `SpatialChangeTracker` acumula páginas
   sucias; `Map::doChange` no cambia.
5. Save:
   - dirty pages → `PageWriter` → commit del manifiesto (FORMAT §7).
   - si no hay páginas sucias pero cambiaron sidecars, solo sidecars +
     manifiesto.
   - Save As: escribe bundle completo en el destino.
   - backup/rollback: `.prev` + generaciones; `~` deja de usarse para el
     OTBM base.
6. Export/Import en menú: Export → OTBM (merge), Import → sectorizar un
   OTBM existente (split) con reporte.
7. `world-houses.idx`: cargar al abrir; regenerar si falta; actualizar si
   cambian house tiles.
8. Minimapa: leer mips cuando existan; si faltan, generarlos en background
   con `minimap/mips` (no bloquear el primer frame).

Archivos a tocar:

```
source/map/map.{h,cpp}
source/map/basemap.{h,cpp}          (solo metadatos/iteración; sin eviction)
source/editor/managers/editor_manager.cpp
source/editor/persistence/editor_persistence.{h,cpp}
source/io/iomap_otbm.{h,cpp}        (desvío a bundle)
source/io/map_xml_io.{h,cpp}        (spawns desde registro)
source/game/spawn.h + nuevo spawn_registry
source/rendering/drawers/minimap_cache.cpp
source/CMakeLists.txt
```

Aceptación:

- abrir bundle con residencia completa ≤ 2.5 s y salida visual idéntica al
  monolítico (20 vistas, diff de píxeles sin diferencias).
- save tras editar 1 tile ≤ 300 ms; save completo ≤ 10 s.
- save de spawns ≤ 250 ms con el mundo de referencia.
- guardar y reabrir conserva: tiles, ítems con atributos, contenedores,
  criaturas por área, casas, zonas, towns, waypoints.
- export monolítico abre en TFS/Canary sin cambios.
- el guardado monolítico actual sigue funcionando (sin regresión).
- crash matrix de FORMAT §7: 5/5 puntos dejan el mapa abrible; el punto 6
  nunca referencia una página ausente. La recuperación asistida y la
  retención quedan para P5.

Riesgos: refactor del spawn registry toca brush de spawn, creature brush,
pick, delete, move y undo. Va con tests de paridad antes de tocar paging.

---

## P3 — PageStore y carga dinámica

Objetivo: dejar de tener todo el mapa en RAM. La vista manda.

Pasos:

1. `PageStore`: tabla `(qx,qy,z) → estado {Absent, Loading, Resident, Dirty}`,
   pines y LRU; presupuesto en MB; métricas (`pages_resident`, `load_ms`,
   `evict_ms`).
2. Integración con el grid global:
   - `BaseMap::loadPage(page)`: inserta/crea 16 celdas del piso.
   - `BaseMap::evictPage(page)`: quita floors del piso; borra celdas vacías.
   - bump de `generation` y `invalidateChunk` por página.
3. Prefetch por viewport: al cambiar cámara/piso, `ensureLoaded(rect)` con el
   margen del renderer (512 tiles) y margen extra de brush (8 tiles). Carga
   en el hilo principal con presupuesto por frame; cola de prefetch cuando
   hay hueco.
4. Pinning:
   - páginas sucias (hasta el save).
   - páginas tocadas por el historial de undo (ventana; se descarta historial
     si excede el presupuesto, con aviso).
   - páginas con selección activa o clipboard pegado pendiente.
   - páginas con casas/zonas/spawns ya cubiertas por registros; no necesitan
     pin salvo edición en curso.
5. Eviction: solo `Resident` y sin pin, la más vieja por `last_access`.
   Nunca durante un stroke, un save o una operación global.
6. Renderer: `ChunkCacheManager` invalida chunks de la página al cargar y
   descargar; el minimapa sigue por mips.
7. Undo/redo: política de pin + descarte explícito; test de puntero colgado
   con ASan/valgrind en Linux CI.
8. Telemetría: overlay de depuración con páginas residentes/sucias/pinned y
   contadores.

Aceptación:

- abrir a primer frame ≤ 1.5 s; cambiar de piso ≤ 60 ms en la zona inicial.
- página mediana ≤ 4 ms, p99 ≤ 8 ms (instrumentado, 1000 muestras).
- pan continuo por 5 minutos: sin frame > 16 ms atribuible a carga; sin
  huecos visuales (screenshot en 20 puntos).
- RSS ≤ 512 MB con el set de trabajo por defecto; forzar presupuesto bajo
  (128 MB) descarga sin corromper y recarga sin perder ediciones.
- editar cruzando el seam de 4 páginas conserva bordes, autoborder y
  multi-tile ítems; guardar y reabrir idéntico.
- undo/redo después de evict no cuelga y no pierde acciones pinned.
- `getTile` sobre página ausente: en Debug asevera; ningún call site lo usa
  como "vacío" (auditoría de `getTile`/`tiles()` en el PR).

Riesgos: la ola más grande. Si el pinning no cierra, se corta a P2
(residencia completa) y se deja P3 como experimento.

---

## P4 — herramientas globales por streaming

Objetivo: que ninguna herramienta devuelva resultados parciales en silencio.

Pasos:

1. `SectorStream`: recorrer páginas en orden determinista, cargar (con
   margen), ejecutar callback, descargar si no estaba residente.
2. Adaptar, uno por uno, con test de igualdad contra carga completa:
   - búsqueda (`map_search`), replace (`replace_tool`), estadísticas,
     cleaner de unreachables (flood fill con frontera entre páginas),
     change version (`map_version_changer`), clean de tiles/zonas inválidas,
     convert de house tiles, export de minimapa, rebuild de zonas, import de
     mapa, live editing (ensureLoaded antes de aplicar una acción remota),
     Lua (`lua_api_map` por stream) e ingame preview (ensureLoaded del
     viewport).
3. Cada herramienta reporta `pages_visited`, `pages_loaded`, `ms`.
4. Si una herramienta no se puede streamear con seguridad (p. ej. flood fill
   global con memoria acotada), ofrece "cargar mapa completo" explícito y lo
   informa en el diálogo.

Aceptación:

- resultados idénticos a residencia completa en un fixture de 5 cuadrantes y
  en el mundo de referencia (conteos + hash de posiciones).
- ninguna herramienta toca `getTile` fuera del stream sin `ensureLoaded`.
- el cleaner no marca islas falsas en el seam (fixture con isla a caballo).

---

## P5 — durabilidad y recuperación

Objetivo: que un crash no pierda el mapa.

Pasos:

1. Implementar la matriz de crash de FORMAT §7 y automatizarla (matar el
   proceso en 5 puntos con un harness).
2. `world.sectors.json.prev` + retención configurable (`SECTOR_BACKUP_RETENTION`,
   default 1 generación anterior).
3. Recuperación al abrir: detectar `.tmp` viejos, manifiesto faltante, página
   faltante, hash malo; ofrecer `.prev` con nombre de archivo y fecha.
4. GC de páginas huérfanas; nunca toca archivos referenciados por actual o
   `.prev`.
5. Integrar con el marker de crash existente y con la rotación de backups.

Aceptación:

- 5/5 crash points: el mapa abre con la generación anterior o la nueva
  completa; nunca una página referenciada ausente.
- save cancelado a mitad: manifiesto intacto, `.tmp` limpiado al abrir.
- retención: N generaciones, las más nuevas; error de GC no rompe el save.
- test de disco lleno/read-only: mensaje con ruta y estado consistente.

---

## P6 — flujo de trabajo del mapper

Objetivo: que el sector no sea invisible ni sorpresivo.

Pasos:

1. Overlay de páginas: límites de cuadrante, estado (residente/sucia/
   ausente), toggle en View.
2. Barra de estado: `Saved 3 pages, 2.1 MB, 180 ms`; durante carga:
   `Loading page 0128-0125-07 (12/28)`.
3. Preferencias: presupuesto de RAM, prefetch (on/off), autosave de páginas
   sucias cada N minutos (default off).
4. Navegación: ir a cuadrante/página, "centrar en página sucia siguiente".
5. File → Export → OTBM / Import → Sectorizar, con reporte y cancelación.
6. Documentación de usuario (mapeditor/docs/user/sector-maps.md).

Aceptación:

- un mapper completa: abrir bundle, editar en 3 cuadrantes, guardar, exportar
  monolítico, reabrir, sin tocar consola ni conocer rutas internas.
- el reporte de save nombra páginas y tiempos (V3 del SPEC save/load).

---

## P7 — servidor S1: carga base desde bundle

Objetivo: que el servidor lea el mismo bundle, sin cambiar el modelo de
residencia.

Pasos:

1. `io/iomapsectorbundle.{hpp,cpp}`: leer manifiesto (nlohmann-json), cargar
   `world-global.otbm`, páginas en paralelo y sidecars; insertar en `Map`.
   La base (`sectors/`) es de solo lectura: el servidor no la reescribe nunca.
2. `Map::loadMap`: autodetectar `world.sectors.json`; config
   `toggleSectorMapLoad` (default true si existe bundle, fallback monolítico).
   Los custom maps se componen después de la base, igual que hoy
   (`Map::loadMapCustom`), con el offset aplicado al insertar.
3. Separar el live: `SectorStore` pasa a `world-live/` (lee el viejo
   `<map>-sectors/` si el nuevo no existe). Unidad de archivo 32×32 por piso,
   como el `.sec` original; los cuatro `MapSector` de 16×16 se agrupan al
   escribir. El live nace vacío y solo guarda lo sucio; no se copia la base.
4. Paridad: comparar contra el monolítico con un hash de mundo (tiles +
   house ids + zone links + towns + waypoints + spawn areas).
5. Telemetría de boot: páginas, ms por etapa, RSS.
6. Verificación de límites: hash del manifiesto y de `sectors/` sin cambios
   después de boot + save + reinicio; solo `world-live/` cambia.
7. Parches: `world-live/patches/` queda fuera de S1. Cuando entre, se aplica
   después de base + live y nunca a `sectors/`.

Aceptación:

- boot con bundle produce el mismo mundo (hash) que el monolítico.
- boot ≤ baseline monolítico en la máquina de referencia.
- fallback `toggleSectorMapLoad=false` arranca el monolítico sin tocar datos.
- overlay de mutaciones sigue funcionando sobre la base paginada.
- hash de la base idéntico antes/después de un save; `world-live/` contiene
  solo los sectores tocados.
- borrar `world-live/` con el servidor apagado devuelve el mundo a la base.

---

## P8 — servidor S2: carga perezosa (gate)

No se ejecuta sin datos de P7. Gate: RSS de boot y tiempo de boot justifican
el riesgo; si no, se posterga.

Objetivo: cargar solo páginas activas, sin eviction (crece con lo visitado).

Pasos:

1. Páginas con `loaded/absent`; la carga se dispara al cruzar el borde de
   página, no por tile: `Map::getTile`/`getOrCreateTile` consultan la tabla y
   cargan de forma síncrona solo si la página está `Absent` (sin recursión ni
   deadlock).
2. Activación de spawns por página (usando el registro del XML); no spawnear
   al boot.
3. Casas: cargar páginas con house tiles al boot o al primer acceso de casa
   (medir); nunca evictar páginas con `HouseTileList` viva.
4. Zonas: reconstruir posiciones al cargar página; documentar que las
   consultas de zona solo ven páginas cargadas.
5. Pinning: criaturas, jugadores, ítems con decay, casas y zonas.
6. Tests: caminata scripted por 20 cuadrantes, spawns, casas, pathfinding
   largo, server save.
7. Eviction y `world-swap/` quedan para S3, no para S2. Los parches
   (`world-live/patches/`) tampoco entran en S2.

Aceptación:

- RSS de boot ≤ 40% del monolítico, mismo mundo activo.
- 60 minutos de caminata scripted sin criaturas perdidas ni doble spawn.
- server save escribe lo mismo que con carga completa.
- cualquier divergencia de gameplay conocida queda documentada y aceptada.

Si falla: se queda S1. No se hace eviction (S3) sin un spec aparte.

---

## P9 — migración y deploy

1. Backup del mundo actual (`.otbm` + sidecars + DB si aplica).
2. `rme-sectors split` sobre el mundo de producción a un directorio staging.
3. `verify --deep` y `diff` contra el monolítico (conteos, spot checks,
   screenshots del editor).
4. Copiar bundle a `server/data/<pack>/world/` dejando `world.otbm` intacto.
5. Arrancar con `toggleSectorMapLoad` en un entorno de prueba; comparar hash
   de mundo; luego producción.
6. Rollback: apagar, `toggleSectorMapLoad=false`, listo; no se borra nada.

Criterio de aborto: cualquier diferencia de tiles/casas/zonas/spawns no
explicada; cualquier crash de arranque.

---

## P10 — cierre

- `VERIFY.md` con una fila por métrica y comando.
- Guía de operación: split, deploy, rollback, verify, diff.
- Deuda explícita: swap a disco, eviction del servidor, mips de más
  resolución, `world-live/` legacy.
- `check` sin drift contra los invariantes V1–V12 de este plan.

---

## gates globales

- build verde en Windows y Linux (`cmake --build … --target rme rme-sectors`).
- `rme-sectors verify --deep` verde sobre el bundle de referencia.
- screenshots de paridad sin diferencias en 20 vistas.
- sin warnings nuevos de MSVC/GCC en los archivos tocados.
- `SPEC.md` de save/load sigue verde (no se rompe el pipeline actual).
- cada ola actualiza su rama de `VERIFY.md` con números, no con adjetivos.

## criterios de abandono (kill criteria)

- P3 no logra p99 ≤ 8 ms por página o aparecen punteros colgados en ASan
  después de dos intentos de pinning → se queda P2.
- P4 no logra paridad en búsqueda o cleaner → esas herramientas mantienen
  modo "cargar mapa completo" explícito; el resto se streamea.
- P7 no iguala el hash de mundo → no se adopta en el servidor.
- P8 no baja el RSS de boot al 40% o pierde criaturas → no se hace.

## preguntas a cerrar antes de P1

1. página 256 (recomendado) vs 128.
2. bundle por defecto para mapas nuevos (recomendado sí).
3. presupuesto de RAM default del editor (medir RSS actual primero).
4. retención de generaciones (default 1 anterior).
5. autosave: default off en P6.
