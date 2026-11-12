# FORMAT — bundle de sectores OTBM

## 1. layout

Un bundle es un directorio. Se abre por el manifiesto. En el servidor es el
mismo directorio del mapa (`data/<pack>/world/`); en el editor puede ser
cualquier carpeta.

```
world/
  world.sectors.json            manifiesto, punto de entrada y commit
  world.sectors.json.prev       manifiesto anterior (rollback)
  world-global.otbm             atributos de mapa + towns + waypoints
  world-houses.idx              índice de house tiles (derivado)
  sectors/
    0128-0125-07.g0007.otbm     página: cuadrante 128,125 piso 7, generación 7
    ...
  minimap/
    0128-0125-07.mip            sombra 64×64 del minimapa (regenerable)
  world-spawn.xml               sidecars globales, formato TFS/OTBM actual
  world-monster.xml
  world-npc.xml
  world-house.xml
  world-zones.xml
  world-waypoint.xml
  export/
    world.otbm                  export monolítico (artefacto, no fuente)
  world-live/                   SOLO servidor: delta de jugadores (= map/ del 7.7)
    patches/                    futuro: parches aplicados al live, nunca a la base
  world-swap/                   SOLO servidor: eviction de sectores (= .swp del 7.7)
```

Reglas:

- `sectors/` es la base inmutable, equivalente a `origmap/` del 7.7. El
  servidor la lee y nunca la escribe.
- `world-live/` es el equivalente a `map/`: cambios de jugadores, solo lo
  escribe el servidor, por sector. No se mezcla con la base ni con el editor.
- `world-swap/` es el equivalente a los `.swp`: sectores sacados de memoria.
  Se borra al limpiar; no es fuente de verdad.
- `world-live/patches/` se aplica después de base + live y nunca a la base
  (`cannot patch ORIGMAP`). Fuera de S1/S2.
- Un archivo ausente en `sectors/` significa página vacía. No se escriben
  páginas sin tiles.
- `export/` se puede borrar sin perder datos.
- `minimap/` y `world-houses.idx` se pueden regenerar; si faltan, el editor
  los reconstruye en background.

## 2. manifiesto

`world.sectors.json`, UTF-8, sin timestamps (determinista).

```json
{
  "format": "rme-sector-map",
  "format_version": 1,
  "generation": 7,
  "otbm_version": 5,
  "items": { "major": 4, "minor": 4 },
  "client": 1525,
  "map": {
    "name": "world",
    "width": 34812,
    "height": 35143,
    "description": "Inferna",
    "page_size": 256,
    "compression": "gzip",
    "tile_count": 19492788,
    "house_tile_count": 109744
  },
  "global": { "file": "world-global.otbm", "sha256": "…" },
  "sidecars": {
    "monster":  { "file": "world-monster.xml",  "sha256": "…" },
    "npc":      { "file": "world-npc.xml",      "sha256": "…" },
    "house":    { "file": "world-house.xml",    "sha256": "…" },
    "zones":    { "file": "world-zones.xml",    "sha256": "…" },
    "waypoint": { "file": "world-waypoint.xml", "sha256": "…" }
  },
  "houses_index": { "file": "world-houses.idx", "sha256": "…", "houses": 4123, "tiles": 109744 },
  "pages": [
    { "qx": 128, "qy": 125, "z": 7, "tiles": 65536, "bytes": 183221,
      "file": "sectors/0128-0125-07.g0007.otbm", "sha256": "…" }
  ]
}
```

Campos:

| campo | regla |
|---|---|
| `format` | constante `rme-sector-map` |
| `format_version` | 1; un lector rechaza versiones mayores |
| `generation` | entero monotónico; sube en cada save |
| `otbm_version`, `items`, `client` | validados contra el mapa cargado |
| `map.page_size` | constante 256 en v1 |
| `map.tile_count` | nodos de tile escritos; permite progreso y stats sin residencia |
| `pages` | ordenado por `(z, qy, qx)`; sin duplicados de `(qx,qy,z)` |
| `sha256` | del archivo comprimido tal cual está en disco |
| `sidecars` | rutas relativas al bundle; nunca absolutas |

Invariantes del manifiesto:

- M1 todo `file` es relativo al bundle, sin `..` y sin rutas absolutas.
- M2 cada `(qx,qy,z)` aparece una vez; `qx = qx*256 .. qx*256+255`.
- M3 la suma de `pages[].tiles` es `map.tile_count`.
- M4 un `sha256` que no coincide con el archivo es corrupción, no warning.
- M5 el manifiesto no contiene fechas ni rutas de máquina.

## 3. página

Archivo `sectors/QQQQ-YYYY-ZZ.gNNNN.otbm`. Es un OTBM completo y válido:

```
[4 bytes]  "OTBM" (o 4 NUL según SAVE_WITH_OTB_MAGIC_NUMBER)
[FE 00]    nodo root
  u32      versión OTBM
  u16/u16  width/height del mapa
  u32/u32  items major/minor
[FE 02]    OTBM_MAP_DATA
  (sin atributos de descripción ni sidecars)
  [FE 04]  un único OTBM_TILE_AREA
    u16/u16/u8   base_x, base_y, base_z (= qx*256, qy*256, z)
    [FE 05|0E]   tiles, coords locales 0..255
[FF]       fin de MAP_DATA
[FF]       fin de root
```

Reglas:

- exactamente un `OTBM_TILE_AREA`; cero si la página está vacía (no se escribe
  archivo).
- `base_x = qx * 256`, `base_y = qy * 256`, `base_z = z`.
- sin `OTBM_TOWNS` ni `OTBM_WAYPOINTS`; viven en `world-global.otbm`.
- sin atributos de descripción ni `EXT_*_FILE`; el manifiesto los tiene.
- compresión gzip por archivo, nivel `Config::OTBM_COMPRESSION_LEVEL`.
- orden de tiles: el del writer actual restringido a la página (celdas en
  orden de clave, nodos, pisos, tiles). Determinista.
- los bytes de cada nodo de tile se pueden copiar verbatim desde un OTBM
  monolítico: el base de un área existente ya es `pos & 0xFF00`, así que los
  offsets locales no cambian. El repack no re-encodea ítems.

Abrir una página con cualquier herramienta OTBM debe funcionar y mostrar solo
ese cuadrante/piso. Eso es parte del contrato.

## 4. archivo global

`world-global.otbm`: OTBM válido con root + MAP_DATA (atributos completos:
descripción, versión, sidecars) + `OTBM_TOWNS` + `OTBM_WAYPOINTS`, sin áreas
de tiles.

Se carga siempre (es pequeño) y es la fuente de los metadatos de mapa. El
editor lo usa para versión, descripción, towns y waypoints. El export
monolítico lo fusiona con las páginas.

## 5. índice de casas

`world-houses.idx`, binario little-endian:

```
"RMEH"  u32 version=1  u32 house_count
house_count x {
  u32 house_id
  u32 tile_count
  tile_count x { u16 x, u16 y, u8 z }
}
```

Tamaño del mundo de referencia: 109,744 tiles × 5 B + cabeceras ≈ 550 KB.

Motivo: `House` del editor guarda posiciones, no punteros
(`source/game/house.h:89`), así que el índice hidrata las casas sin cargar
todas las páginas. Se regenera desde las páginas cuando el usuario lo pida o
cuando falte; el editor lo actualiza al guardar si cambiaron house tiles.

Consistencia: al cargar una página, cada `OTBM_HOUSETILE` debe existir en el
índice con la misma casa. Una diferencia se reporta como warning de
verificación, no rompe la carga.

## 5b. mips de minimapa

`minimap/QQQQ-YYYY-ZZ.mip`: 64×64 R8 (índice de la paleta del minimapa), fila
mayor, un píxel por bloque 4×4 del page (color del tile más alto visible).
Sin cabecera, sin compresión. Es caché regenerable: no lleva hash en el
manifiesto y se puede borrar. El minimapa usa el mip para zoom-out y los
tiles residentes para zoom 1:1.

## 6. sidecars

Siguen siendo los XML actuales y la fuente de verdad de:

- spawns: áreas (centro, radio, kinds, npc size) y criaturas por área.
- casas: id, nombre, rent, town, guildhall, beds, exit.
- zonas: id y nombre.
- waypoints: posición, nombre, icono, town.

No se particionan por página en v1. El editor mantiene registros en RAM
(spawn areas + criaturas, casas por posición, zonas por posición) para que
descargar una página no pierda información. El save de spawns deja de
escanear tiles: escribe desde el registro. Ese cambio es requisito de P2 y
está detallado en `PLAN.md`.

### 6.1 `world-areas.json` (pack de sub-áreas)

Sidecar global, generado, no editable a mano. Es la huella de las sub-áreas
de la Cyclopedia, derivada de las máscaras del cliente:

```
python mapeditor/tools/extract_cyclopedia.py --client <client> --out <tmp>
python mapeditor/tools/build_area_pack.py \
  --areas <tmp>/cyclopedia-areas.json \
  --masks <tmp>/cyclopedia-area-masks.json --out <world-dir>
```

```
{ "version": 1, "cell": 256,
  "areas": [ { "id": 28, "main": 24, "name": "Thais City",
               "city": true, "z": 7, "tiles": 15483 } ],
  "pages": [ { "x": 32256, "y": 32000, "z": 7,
               "runs": [x_local, y_local, length, area_id, ...] } ] }
```

- 204 áreas, 72 páginas, 59,627 runs, 807 KB, cero solapamientos.
- `unique version = 1`; el servidor lo carga una vez al boot y lo indexa.
- `area_id` es el id del cliente: es el que viaja en 0xDD.
- `city` es una etiqueta de política (heurística por nombre) para el floor
  reset; no cambia la geometría.
- config: `toggleAreaIndex`, `areaPackFile` (default `world-areas.json`).
- no entra en el bundle sectorizado: es un sidecar del mundo, igual que
  `world-houses.idx`, y se regenera cuando cambia el cliente.
- en el servidor: `src/map/area/area_index.*`, páginas expandidas a
  `u16[65536]` con LRU de 64 páginas (8 MB), lookup O(1).
- en Lua: `Game.getAreaId(x, y)`, `Game.getAreaInfo(id)`,
  `Game.isCityArea(x, y)`.

## 7. protocolo de commit

Un save no reescribe el bundle en sitio. Genera una generación nueva.

```
save():
  1. snapshot: manifiesto actual + lista de páginas sucias
  2. para cada página sucia:
       escribir sectors/<page>.g<gen>.otbm.tmp
       flush + fsync
       rename .tmp -> sectors/<page>.g<gen>.otbm
  3. si cambió un sidecar:
       escribir <sidecar>.tmp, fsync, replace atómico
  4. escribir world.sectors.json.tmp (nueva generación, hashes nuevos)
     flush + fsync
  5. copiar world.sectors.json -> world.sectors.json.prev (si existe)
  6. replace atómico world.sectors.json.tmp -> world.sectors.json
  7. fsync del directorio (POSIX)
  8. GC: borrar páginas no referenciadas por el manifiesto actual ni por .prev
  9. limpiar dirty flags; generation++
```

Punto de commit: paso 6. Antes, el manifiesto viejo y sus páginas siguen
completos. Después, el manifiesto nuevo referencia solo archivos ya
fsynceados.

Matriz de crash:

| crash entre | estado al abrir | acción |
|---|---|---|
| 2 y 3 | manifiesto viejo, página nueva huérfana | abrir viejo; GC borra huérfana |
| 3 y 4 | sidecars nuevos, manifiesto viejo | abrir viejo; warning de hash de sidecar; ofrecer `.prev` |
| 4 y 6 | manifiesto viejo completo, `.tmp` presente | abrir viejo; borrar `.tmp` |
| 6 y 8 | manifiesto nuevo, páginas viejas extra | abrir nuevo; GC en el próximo save |
| después de 6 | consistente | abrir nuevo |

Reglas adicionales:

- nunca se borra una página referenciada por el manifiesto actual o `.prev`.
- `world.sectors.json.tmp` y `sectors/*.tmp` se limpian al abrir si tienen
  más de 1 hora.
- Windows: `ReplaceFileW`/`MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`;
  POSIX: `rename` + `fsync` del directorio. Un helper único
  (`util/atomic_file`) usado por páginas, sidecars y manifiesto.
- el save es modal (SPEC save/load V4); no hay dos saves concurrentes.

## 8. export e import

### export monolítico

`rme-sectors merge` o File → Export → OTBM:

- root + MAP_DATA copiados de `world-global.otbm` (atributos, towns,
  waypoints).
- para cada página en orden `(z, qy, qx)`: un `OTBM_TILE_AREA` y sus tiles.
- resultado: OTBM válido para TFS/Canary/RME upstream.
- bytes distintos al writer actual (hoy intercala pisos dentro de cada nodo);
  la igualdad es semántica: mismos tiles, ítems, casas, zonas, towns,
  waypoints.

### split

`rme-sectors split`:

1. descomprimir el monolítico (buffer único, como hoy).
2. pasada 1: recorrer nodos, asignar cada `OTBM_TILE_AREA` a su página
   `(base >> 8, base >> 8, z)` guardando rangos de bytes. 171k rangos ≈ 2 MB.
3. pasada 2: por página, escribir header + un área + copiar los nodos de tile
   de sus rangos verbatim. No se re-encodean ítems. Un área cuyo `base` no es
   múltiplo de 256 (mapa de terceros) se decodifica tile por tile y se
   re-emite con `base = página`, `offset = x & 0xFF`, `y & 0xFF`.
4. comprimir en paralelo (jobs = hardware_concurrency, tope configurable).
5. emitir `world-global.otbm` y `world-houses.idx`; los mips de minimapa los
   genera el editor en P2 (necesitan la paleta de ítems).
6. verificar: contar tiles por página, hashes, M1–M5.

Ventaja: split/merge preservan cada nodo de tile byte a byte, lo que hace
triviales los tests de round-trip y el diff por página.

## 9. CLI

Binario nuevo, sin wx: `rme-sectors` (target CMake aparte, reutiliza
`io/`, `map/`, `game/`).

```
rme-sectors split   <world.otbm> <bundle-dir> [--jobs N] [--level N]
rme-sectors merge   <bundle>/world.sectors.json <out.otbm>
rme-sectors verify  <bundle>/world.sectors.json [--deep] [--json]
rme-sectors diff    <a>/world.sectors.json <b>/world.sectors.json
```

`repack` y `mips` quedan reservados para P2.

Códigos de salida: 0 ok, 2 verificación fallida, 3 error de I/O, 4 formato
inválido. `--json` imprime un reporte estable para CI.

`verify` comprueba: manifiesto válido, archivos presentes, sha256, tile count,
base de página, house index vs páginas (deep), sidecars presentes, versión de
ítems, páginas huérfanas y `.tmp` viejos.

`diff` compara por hash de página y reporta: páginas nuevas, borradas,
modificadas y sidecars cambiados. Es la herramienta de review del flujo.

## 10. compatibilidad y migración

- Un lector que no conoce el bundle sigue abriendo `export/world.otbm` o el
  `world.otbm` monolítico legado.
- Si conviven `world.sectors.json` y un `world.otbm` monolítico, el bundle
  gana. Si el monolítico es más nuevo que el manifiesto (mtime), el editor
  avisa "monolítico más nuevo que el bundle" y pide confirmación antes de
  abrir el bundle.
- El servidor S1 detecta `world.sectors.json` al lado de `world.otbm`;
  `toggleSectorMapLoad` permite forzar el monolítico.
- `world-sectors/` (overlay de mutaciones) se renombra a `world-live/` en S1,
  leyendo el nombre viejo si el nuevo no existe. No se mueve nada
  automáticamente en el primer arranque.
- El bundle no cambia IDs de ítems, atributos ni casas: no hay migración de
  contenido, solo de layout.

## 11. live del servidor

Equivalente a `map/` + `map.dat` + `.swp` del 7.7, con la base intacta.

```
world-live/
  00996-00984-07.otbms        sector 32×32 modificado (x/32, y/32, z)
  patches/                    opcional, futuro
world-swap/
  00996-00984-07.swp          sector fuera de memoria (S3)
```

- unidad de archivo del live: 32×32 tiles por piso, como el `.sec` original;
  una página base 256×256 contiene 8×8 sectores 32×32.
- el runtime de CrystalServer sigue con `MapSector` 16×16; al guardar, los
  cuatro sectores 16×16 se agrupan en un archivo 32×32.
- escritura: temp + rename por archivo; el live no tiene manifiesto global.
- arranque: base primero, live encima por coordenada; si el live no existe,
  se crea vacío y solo se llena con cambios. No se copia la base completa
  (divergencia deliberada del 7.7, que copiaba 9,873 archivos).
- un sector live vacío se borra, igual que un `.sec` vacío no se escribe.
- `patches/` se aplica después de base + live. Nunca toca `sectors/`.
- el editor no abre `world-live/` salvo una vista/merge explícita; guardar
  desde el editor escribe solo la base.
- el swap (`world-swap/`) es caché: se puede borrar con el servidor apagado
  sin perder datos.
- casas: con `toggleMapOwnsHouseItems = true` el live guarda también los
  house tiles (como el `map/` original) y `tile_store` deja de ser la fuente
  del contenido. Los metadatos de casa siguen en la base de datos.
- limpieza: `RefreshManager` recorre cilindros 32×32×16 en orden x-rápido,
  igual que el 7.7, con el ritmo calculado para un ciclo de 4.8 h. Sólo entran
  cilindros con tiles `Refresh`.
