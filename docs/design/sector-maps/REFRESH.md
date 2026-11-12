# FLOOR RESET — limpieza estilo CipSoft

Copia el algoritmo del 7.7: un cursor recorre cilindros 32×32×16 en orden
x-rápido/y-lento y restaura los tiles `Refresh` desde la base. La adaptación
para un mapa grande y disperso es no recorrer cilindros vacíos y calcular el
ritmo para conservar el tiempo de ciclo.

## 1. qué hace el 7.7

Evidencia en `tibia-game.tarball` y en el hilo de decompilación de OTLand:

- `Refresh` es un flag de **tile**, no de item:
  `21-4: Refresh, Content={351}`.
- `map/`: 694,625 tiles con `Refresh`; `origmap/`: 694,421.
- `map.dat`: `RefreshedCylinders = 8` por minuto.
- cilindro = 32×32×16 (inferido por el timing); cursor `RefreshX`/`RefreshY`,
  x-rápido.
- 48×48 columnas = 2,304 cilindros; 8/min = **288 min = 4.8 h** por ciclo
  (cálculo, no un valor impreso por el server).
- el tick de ~1 minuto está en el código, no en la configuración.
- `RefreshSector`, `SectorRefreshable`, `Refreshe Sektor` y `RefreshMap` en
  `bin/game`.
- `cannot patch ORIGMAP`: el reset trabaja sobre el mapa vivo, nunca sobre la
  base.
- casas: el mapa guarda los tiles de casa; `houses.dat`, `owners.dat` y
  `houseareas.dat` son metadatos. El reset no borra una casa con dueño.
- no hay timestamp por item; la "edad" es la posición del cilindro en el
  ciclo.

La cifra de ~100 h de la decompilación es el bug del cursor inicial
(`RefreshX/RefreshY` en `INT_MAX`), no el ciclo real.

Sobre el retail moderno hay dos cosas:

- TibiaWiki/TibiaQA describen el floor reset clásico: 4 veces por día, cada
  6 h, por zonas, sin reset si hay jugadores cerca; algunas zonas nunca
  resetean. Son **4 resets, no 4 pisos**; "floor reset" es el reset del estado
  del mapa.
- el anuncio oficial del 2019-09-16 cambió el modelo: desde entonces el
  server save diario hace un map refresh de **todas las áreas excepto
  ciudades y casas**, y las ciudades mantienen el mecanismo viejo. Citado
  textualmente en `EVIDENCE-7.7.md`.

O sea: el barrido continuo de cilindros es el 7.7; el retail 2019+ usa un
refresh diario en el SS para casi todo. Nuestro código implementa el 7.7; el
modo retail diario es una entrega aparte.

## 2. qué hacemos

Mismo algoritmo, con dos concesiones para mapas de 34k:

- cilindro = 32×32×16, lista ordenada por `(sy, sx)`, cursor x-rápido.
- sólo entran cilindros que contienen al menos un tile `Refresh`. El 7.7
  recorría también los vacíos; en un mapa disperso eso daría meses.
- el cursor se persiste en `world/<map>-refresh.state` para no reiniciar el
  ciclo en cada boot (`mapRefreshPersistCursor`). CipSoft lo reiniciaba.
- el ritmo se puede fijar con `mapRefreshCylindersPerMinute`; si es 0 se
  calcula desde `mapRefreshCycleHours` para mantener el ciclo de 4.8 h.

Con la máscara importada del 7.7 hay **1,102 cilindros** con tiles Refresh. A
4.8 h eso da ~4/min; con 8/min el ciclo baja a 2.3 h. CipSoft tenía 2,304
columnas y 8/min = 4.8 h.

Cada tick procesa `rate * interval / 60` cilindros (mínimo 1), restaura sólo
los tiles `Refresh`, saltea tiles con jugador y notifica a los espectadores.
Si un tile se saltea, se reintenta en la vuelta siguiente (el cursor avanza).

## 3. importar la marca del 7.7

El mapa original del 7.7 conserva el flag `Refresh`; el mapa actual de 15.x lo
perdió. Las coordenadas coinciden: **99.33 %** de las 694,421 posiciones
Refresh del `origmap` existen en el mapa actual.

```
rme-sectors mark-refresh <world.otbm> <origmap-dir> <out.otbm> --level 4
```

- lee los `.sec` de `origmap` y arma el set de posiciones.
- recorre el OTBM y prende el bit `0x20` en `OTBM_TILE_FLAGS` de cada tile
  existente; conserva flags, atributos, ítems, casas, towns y waypoints.
- no modifica el original: escribe una salida nueva, atómica.
- resultado de referencia: 689,728 tiles cambiados, 18.8 s, 55.6 MB.
- `split` + `verify --deep` del resultado: 1,208 páginas, `ok`.

## 4. casas

CipSoft guardaba **todo** en el mapa, incluidas las casas; los `.dat` de casas
eran metadatos. Hacemos lo mismo con `toggleMapOwnsHouseItems = true`:

- el overlay vivo incluye house tiles.
- `Map::save` deja de escribir `IOMapSerialize::saveHouseItems`.
- la primera vez importa `tile_store` al mapa, marca esos sectores sucios y
  escribe `world/<map>-houses.migrated` después del primer save.
- los metadatos de casa (dueño, renta, subastas) siguen en la DB.
- el reset no toca casas: se guardan, no se limpian.
- requiere `toggleSectorStore = true`; si no, cae a `tile_store`.

## 5. configuración

```lua
toggleMapRefresh = false
mapRefreshCylindersPerMinute = 0    -- 0 = calcular desde cycleHours
mapRefreshIntervalSeconds = 60
mapRefreshCycleHours = 4.8
mapRefreshPersistCursor = true
toggleMapOwnsHouseItems = false
```

## 6. flujo

```
boot:
  IOMap::loadMap                  base
  g_refresh.initialize(map)       captura tiles Refresh, arma cilindros
  SectorStore::initialize         overlay vivo
  Lua items / casas / zonas
  SectorStore::activate
  g_refresh.start                 cycleEvent

tick:
  N cilindros desde el cursor
  restoreTile desde el snapshot base
  markDirty + sendUpdateTile + saveDirty + saveState
```

## 7. prueba

1. marcar tiles con el brush `Refresh (0x20)` o importar la máscara del 7.7.
2. `toggleMapRefresh = true`, `mapRefreshIntervalSeconds = 10`,
   `mapRefreshCylindersPerMinute = 1000` para no esperar.
3. tirar un item y esperar el tick, o `Game.forceMapRefresh(1000)`.
4. verificar `[Refresh] reset ...`, el item desaparece y el tile vuelve a la
   base; `world/<map>-refresh.state` avanza.
5. con un jugador en el tile, se saltea y se reintenta en la vuelta siguiente.

## 8. límites

- snapshot en RAM sólo de tiles Refresh; el mundo actual tiene 8 sin importar
  la máscara, 689k con la máscara del 7.7 (~70 MB).
- el reset no recrea monstruos; los respawnea el sistema normal.
- cilindros vacíos no se recorren: desviación deliberada del 7.7.
- el cursor persistente es una mejora; `mapRefreshPersistCursor = false` imita
  el reinicio de CipSoft.
- `world-swap` (S3) todavía no existe.
- modo retail `daily_server_save` (SS diario, ciudades con legacy 4×/día) no
  implementado. La pieza que faltaba ya existe: `Game.isCityArea(x, y)` lee
  la máscara del pack de sub-áreas, así que el modo es un filtro de política
  sobre el mismo `RefreshManager`, no un sistema nuevo.

## 9. build

- servidor: `cmake --build build/windows-release --config RelWithDebInfo
  --target crystalserver` verde con MSVC 19.44.
- editor: brush de Refresh; el build principal no se pudo configurar en esta
  sesión (`FindwxWidgets` + CMake 4.3). Validar en `windows-release`.
