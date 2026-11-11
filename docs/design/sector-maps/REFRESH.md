# FLOOR RESET — limpieza por chunks

Implementación de la limpieza del mapa: tiles marcados `Refresh` vuelven a su
estado base cuando el **chunk** que los contiene envejece. No es un timestamp
por item; la edad es la del chunk desde el último cambio de jugador.

## 1. qué hace el 7.7

Evidencia en `tibia-game.tarball` y en el hilo de decompilación de OTLand:

- `Refresh` es un flag de **tile**, no de item:
  `21-4: Refresh, Content={351}`.
- `map/` tiene 694,625 tiles con `Refresh`; `origmap/` 694,421.
- `map.dat`: `RefreshedCylinders = 8` por minuto.
- cilindro = 32×32×16; el barrido recorre el mapa en orden y tarda ~4 h en
  dar una vuelta completa.
- tiempos: 48×48 columnas = 2,304 cilindros; 8/min = 288 min = **4.8 h** por
  ciclo. El tick de ~1 minuto vive en el código, no en la configuración.
- la cifra de ~100 h que aparece en la decompilación es el bug del cursor
  inicial (`RefreshX/RefreshY` en `INT_MAX`), no el ciclo real.
- Tibia moderna hace 4 floor resets por día (cada 6 h).
- `bin/game`: `Refreshe Sektor`, `RefreshSector`, `SectorRefreshable`,
  `RefreshMap`.
- `cannot patch ORIGMAP`: la base no se toca; el reset opera sobre el mapa
  vivo.
- el `.sec` sólo guarda IDs; no hay edad por item.

## 2. importar la marca del 7.7

El mapa original del 7.7 conserva el flag `Refresh`; el mapa actual de 15.x lo
perdió. Las coordenadas coinciden: **99.33 %** de las 694,421 posiciones
Refresh del `origmap` existen en el mapa actual.

```
rme-sectors mark-refresh <world.otbm> <origmap-dir> <out.otbm> --level 4
```

- lee los `.sec` de `origmap` y arma el set de posiciones.
- recorre el OTBM y prende el bit `0x20` en `OTBM_TILE_FLAGS` de cada tile
  existente; conserva todos los demás flags, atributos e ítems.
- no modifica el original: escribe una salida nueva, atómica.
- resultado de referencia: 689,728 tiles cambiados, 18.8 s, 55.6 MB.
- el OTBM conserva 19,492,788 tiles, 109,744 house tiles, towns y waypoints;
  `split` + `verify --deep` del resultado da 1,208 páginas y `ok`.

Después de validar la salida, se usa como base del bundle y se reemplaza el
mundo de producción con backup.

## 3. qué hacemos distinto

El barrido global de 2006 no escala a un mapa de 34k×34k. En vez de recorrer
todo el mundo, la limpieza es **por chunks y por edad**:

- chunk = 64×64×16 (65,536 tiles).
- solo son candidatos los chunks que un jugador tocó. El costo sigue la
  actividad, no el tamaño del mapa.
- `mapRefreshRetentionHours` (default 24) define la edad mínima.
- `mapRefreshChunksPerMinute` (default 8) y `mapRefreshIntervalSeconds`
  (default 60) limitan el ritmo.
- se procesan primero los chunks más viejos.
- si un tile tiene un jugador, el chunk no se completa y se reintenta.
- el estado (`chunk <key> <timestamp>`) se guarda en
  `data/<pack>/world/<map>-refresh.state`; al arrancar se siembra desde la
  fecha de los `.otbms` del overlay vivo.

La edad es explícita: no hace falta que un tile esté en un ciclo global.

## 4. casas

CipSoft guardaba **todo** en el mapa, incluidas las casas; `houses.dat`,
`owners.dat` y `houseareas.dat` eran metadatos (dueño, renta, subastas,
áreas). Hacemos lo mismo con `toggleMapOwnsHouseItems = true`:

- el overlay vivo incluye house tiles (`SectorStore` deja de saltearlos).
- `Map::save` deja de escribir `IOMapSerialize::saveHouseItems`; el mapa es
  la fuente del contenido.
- la primera vez se importan las filas existentes de `tile_store` al mapa,
  se marcan esos sectores sucios y se escribe
  `world/<map>-houses.migrated` después del primer save. En arranques
  siguientes no se vuelve a leer `tile_store`.
- los metadatos de casa (dueño, renta, subastas) siguen en la base de datos.
- el reset **no** toca casas: son propiedad del jugador. Se guardan, no se
  limpian. Es la misma distinción que hacía CipSoft entre guardar el mapa y
  refrescar tiles.
- `toggleMapOwnsHouseItems` requiere `toggleSectorStore = true`; si no, cae a
  `tile_store` y avisa.

## 5. flujo

```
boot:
  IOMap::loadMap                       base
  g_refresh.initialize(map)            captura tiles Refresh de la base
  SectorStore::initialize              overlay vivo
  g_refresh.observeOverlay(dir)        siembra edades desde .otbms
  Lua items / casas / zonas
  SectorStore::activate
  g_refresh.start                      cycleEvent

cada cambio de tile:
  Tile::markDirty -> SectorStore::markDirty -> g_refresh.touch(x,y)
    (solo si el chunk tiene tiles Refresh)

tick:
  chunks con edad >= retention, más viejos primero
  restoreTile desde el snapshot base
  markDirty + sendUpdateTile + saveDirty + saveState
```

## 6. configuración

```lua
toggleMapRefresh = false
mapRefreshChunksPerMinute = 8
mapRefreshIntervalSeconds = 60
mapRefreshRetentionHours = 24
toggleMapOwnsHouseItems = false
```

## 7. prueba

1. marcar tiles con el brush `Refresh (0x20)`.
2. `toggleMapRefresh = true`, `toggleSectorStore = true`,
   `mapRefreshRetentionHours = 1` (o 0 para probar rápido).
3. tirar un item y forzar con Lua: `Game.forceMapRefresh(1000)`.
4. verificar log `[Refresh] reset ...`, el item desaparece y el tile vuelve a
   la base; `world/<map>-refresh.state` avanza.
5. con un jugador en el tile, ese tile se saltea y se reintenta.
6. para casas: activar `toggleMapOwnsHouseItems` en un mundo de prueba,
   confirmar que el contenido de una casa sobrevive a un save/restart y que
   `world/<map>-houses.migrated` aparece.

## 8. límites

- snapshot en RAM solo de tiles Refresh; el mundo actual tiene 8, el 7.7
  completo tendría ~70 MB.
- casas: el reset las excluye aunque el mapa las guarde.
- monstruos: no se recrean; los respawnea el sistema normal.
- `world-swap` (S3) todavía no existe; esto no depende de él.
- el modo map-owned de casas asume que el overlay es la fuente después del
  primer save; si se borra `world-live/` (futuro `-sectors/`), las casas
  vuelven al contenido base y se pierde lo que estaba solo en `tile_store`.
  Hacer backup antes de activar.

## 9. build

- servidor: `cmake --build build/windows-release --config RelWithDebInfo
  --target crystalserver` verde con MSVC 19.44.
- editor: brush de Refresh; el build principal no se pudo configurar en esta
  sesión (`FindwxWidgets` + CMake 4.3). Validar en `windows-release`.
