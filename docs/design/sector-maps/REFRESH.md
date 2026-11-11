# FLOOR RESET — limpieza de sectores

Implementación del mecanismo que CipSoft usa para limpiar el mapa: tiles
marcados `Refresh` vuelven a su estado base en un barrido cíclico. No es la
"edad de un item"; es la edad del **cilindro** (32×32×16) dentro del ciclo.

## 1. qué hace el 7.7

Evidencia en `tibia-game.tarball` y en el hilo de decompilación de OTLand:

- el flag `Refresh` es un flag de **tile**, no de item:
  `21-4: Refresh, Content={351}`.
- `map/` tiene 694,625 tiles con `Refresh`; `origmap/` 694,421. La base y la
  copia viva comparten el flag.
- `map.dat` configura `RefreshedCylinders = 8` por minuto.
- `bin/game`: `Refreshe Sektor %d/%d/%d ...`, `RefreshSector`,
  `SectorRefreshable`, `RefreshMap: Fehler beim Bearbeiten der Datei`.
- el hilo de OTLand confirma: cada tile refreshable se renueva
  aproximadamente cada 4 horas; el barrido avanza por sectores en orden y
  tarda horas en dar la vuelta.
- `cannot patch ORIGMAP`: la base no se toca; el reset opera sobre el mapa
  vivo.

Semántica: un cilindro es una columna de 32×32 tiles en todos los pisos. El
servidor restaura el contenido base de sus tiles refreshable, lo que borra
ítems tirados por jugadores, y deja el resto del sector intacto. Los tiles
con jugadores se saltean y se reintentan.

## 2. qué implementamos

### editor

- `TILESTATE_REFRESH = 0x20` ya existía en `source/map/tile.h` y ya se
  serializa en `OTBM_ATTR_TILE_FLAGS`.
- se agrega el brush `Refresh brush (0x20)` al palette de flags
  (`brush.cpp`, `brush_manager.h`, `tool_options_surface.cpp`,
  `flag_brush.cpp`). Pintar con él marca el tile; el flag viaja en el OTBM.
- las casas se excluyen del reset en el servidor; no hace falta marcar casa.

### servidor

- `OTBM_TILEFLAG_REFRESH = 1 << 5` (`io_definitions.hpp`).
- `TILESTATE_REFRESH = 1 << 29` (`items_definitions.hpp`, flag de mapa).
- `IOMap::parseTileArea` traduce el bit OTBM al flag del tile.
- `SectorStore` guarda/restaura el flag en el overlay vivo y expone:
  - `captureTile(const Tile&)` → blob con flags, ground e items.
  - `restoreTile(Tile&, span)` → reemplaza el contenido.
- `RefreshManager` (`src/game/refresh/refresh_manager.cpp`):
  - al cargar el mapa base, antes del overlay y de los scripts de arranque,
    captura el contenido de cada tile con flag y lo agrupa por cilindro.
  - un `cycleEvent` procesa N cilindros por intervalo.
  - restaura los tiles, saltea tiles con jugadores, notifica a los
    espectadores, marca los sectores sucios y persiste el cursor.
  - el estado vive en
    `data/<dataPackDirectory>/world/<mapName>-refresh.state`
    (`cursor` + `last_refresh`).
- configuración (`config.lua.dist`):
  - `toggleMapRefresh` (default `false`)
  - `mapRefreshCylindersPerMinute` (default `8`)
  - `mapRefreshIntervalSeconds` (default `60`, mínimo 10)

### por qué no hay "item age"

El original no guarda un timestamp por item ni lo escribe en el `.sec`. El
`.sec` sólo tiene IDs (`Content={4601}`). La limpieza es por tile y por
cilindro; la "edad" es la posición en el ciclo. Agregar un timestamp por item
sería un sistema distinto, más caro y no es lo que hace Tibia. Si más adelante
se necesita retención fina por item, se diseña aparte.

## 3. flujo

```
boot:
  IOMap::loadMap                       base OTBM
  g_refresh.initialize(map)            captura tiles Refresh (antes del live)
  SectorStore::initialize              overlay de jugadores
  Lua items / houses / zones
  SectorStore::activate
  g_refresh.start                      cycleEvent

tick (cada N segundos):
  por cada cilindro del cursor:
    por cada tile snapshot:
      si hay jugador -> skip
      restoreTile
      markDirty
      sendUpdateTile a espectadores
  saveDirty
  guardar cursor
```

Un tile refrescado en el `map/` vivo se reescribe a base en el próximo
`saveDirty`; el overlay no se borra a ciegas porque el mismo sector 16×16
puede contener tiles no refreshable con ítems de jugadores.

## 4. límites

- casas: excluidas (`tile->getHouse()`); su contenido lo maneja la
  persistencia de casas.
- jugadores: el tile se saltea; se reintenta en la vuelta siguiente.
- monstruos: no se recrean en el tick; el sistema de spawn normal los
  respawnea. CipSoft llama `RefreshSector` para monstruos; separarlo es
  deuda explícita.
- memoria: el snapshot es sólo de tiles refreshable. En el mundo de
  referencia hay 8; con los 694k del 7.7 serían ~70 MB. Se mide al habilitar.
- el snapshot se toma del **base**, no del live; un ítem de quest puesto por
  Lua sobre un tile refreshable se pierde en el reset. Es la misma semántica
  de `origmap`: no marcar tiles con contenido de quest.
- el estado del cursor no es crítico: si se pierde, el ciclo reinicia en 0.
- no hay patch system (`map.dat`) todavía; cuando exista, se aplica después
  de base + live y antes del snapshot.

## 5. cómo probar

1. marcar tiles con el brush `Refresh` (por ejemplo, una plaza con basura).
2. `toggleMapRefresh = true`, `mapRefreshIntervalSeconds = 10`,
   `mapRefreshCylindersPerMinute = 1000` para no esperar.
3. tirar un ítem y esperar el tick, o forzar el barrido desde Lua:
   `Game.forceMapRefresh(1000)`.
4. verificar: el ítem desaparece, el tile vuelve al contenido base, el log
   muestra `[Refresh] reset ...`, y `world/<map>-refresh.state` avanza.
5. con un jugador parado en el tile, el reset se saltea y se ve el aviso en
   debug.

## 6. verificación de build

- servidor: `cmake --build build/windows-release --config RelWithDebInfo
  --target crystalserver` verde con MSVC 19.44.
- editor: los cambios son de brush/palette; el build principal no se pudo
  configurar en esta sesión por `FindwxWidgets` con CMake 4.3. Validar en el
  preset `windows-release` antes de mergear.
