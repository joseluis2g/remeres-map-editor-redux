# CYCLOPEDIA — ciudades, descubrimiento y casas

El cliente moderno trae la base del mapa de la Cyclopedia en assets locales.
No es el server: son definiciones de áreas y datos estáticos.

## 1. assets del cliente 15.25

En `F:\open tibia\clients\tibia-client-15.25.0a00a0\assets`:

| asset | tamaño | contenido |
|---|---|---|
| `map-149b...dat` | 189 KB | 452 áreas de la Cyclopedia: regiones, ciudades, sub-áreas, centros |
| `staticmapdata-0967...dat` | 1.47 MB | 995 entradas con posición, tamaño y bytes de objetos; coinciden con las 995 casas |
| `minimap-32-<sx>-<sy>-<z>-...bmp.lzma` | variable | minimapa por sector 32×32, por piso |
| `catalog-content.json` | 970 KB | índice de assets |

`map-*.dat` es protobuf sin schema. Decodificado:

```
Map {
  repeated Area areas = 1;
}
Area {
  uint32 id = 1;
  string name = 2;
  uint32 kind = 3;      // 1 = región/ciudad, 2 = sub-área
  repeated uint32 children = 4; // ids de sub-áreas
  Position center = 5;  // x, y, z
  uint32 flag = 6;      // 1 en Dawnport, Boss Lairs, The Void, etc.
}
```

Resultado con el cliente 15.25:

- 452 áreas.
- 28 regiones/ciudades.
- 424 sub-áreas.
- 28 roots; todas las referencias resuelven (0 huérfanas).
- ejemplos: Thais (id 24, centro 32369/32241/7) con Thais City, Thais
  Surroundings, Thais Underground, Thais Northern Dungeon, Thais Trolls'
  Cave, Mount Sternum, Fibula, Mintwallin; Carlin, Venore, Edron, Ab'Dendriel,
  Kazordoon, Yalahar, Oramond, Roshamuul, Kilmaresh, Marapur, etc.

`staticmapdata-*.dat` tiene 995 entradas. La primera es id 101/102 y el resto
10001+, con posición, tamaño y un stream de objetos por tile. Es la forma más
probable de los layouts estáticos de casas; el número coincide exactamente con
las 995 casas del mundo de referencia. Falta confirmar el schema de ítems
antes de usarlo como fuente de contenido.

### 1.1 máscaras de sub-área (geometría real)

`map-*.dat` campo 3 trae un índice de MapFile:

```
MapFile {
  uint32 type = 1;       // 0 = máscara de sub-área, 1 = satellite, 2 = minimapa 64x64
  Position position = 2; // esquina superior izquierda en coordenadas de mundo
  string file = 3;
  uint32 width = 4;
  uint32 height = 5;
  uint32 subarea = 6;    // solo type 0
}
```

Medido en el cliente 15.25: 1,097 entradas, 204 de tipo 0, 698 de tipo 1,
195 de tipo 2. Las 204 máscaras están todas en `z = 7` (superficie) y cubren
1,853,097 tiles dentro de un bbox de 5,627,876. Son el polígono de cada
sub-área, no solo un centro.

Formato del raster `.bmp.lzma`: 32 bytes de cabecera del asset, después el
bloque LZMA1 de 13 bytes (props, `u32` tamaño de diccionario, `u64` tamaño
descomprimido) y después el stream crudo. El BMP es 32 bpp; un píxel no-cero
es área. Las filas vienen de abajo hacia arriba, así que la fila de mundo
`y` es `height - 1 - row`.

Validación ejecutada:

- los centros de las 12 ciudades clásicas caen dentro de una máscara con su
  propio nombre: Thais City, Carlin City, Venore City, Ab'Dendriel City,
  Kazordoon Surroundings, Edron Castle, Liberty Bay City, Port Hope City,
  Ankrahmun City, Darashia City, Svargrond City, Yalahar Centre.
- 978 de las 995 casas del mundo de referencia tienen su `entryx/entryy`
  dentro de una máscara (98.3 %). Las 17 restantes son casas nuevas o de
  borde fuera del catálogo 15.25.

Cobertura: 204 de las 424 sub-áreas. Las 220 sin máscara son en su mayoría
POIs, cuevas y sub-zonas sin huella propia en superficie.

Consecuencia: la máscara ciudad/no-ciudad y el catálogo de discovery no hay
que autorarlos. Salen del asset. Lo que falta es la política (qué área es
ciudad, qué cuenta como descubierta) y el estado por personaje.

## 2. herramienta de extracción

```
python mapeditor/tools/extract_cyclopedia.py \
  --client "F:\open tibia\clients\tibia-client-15.25.0a00a0" \
  --out <directorio-local>
```

Genera:

- `cyclopedia-areas.json`: 452 áreas, jerarquía, centros, flags, parents.
- `static-map.json`: 995 entradas con id, posición, tamaño y bytes de objetos.
- `cyclopedia-area-masks.json`: 204 máscaras georreferenciadas como spans
  horizontales, 1.85M tiles, 603 KB.

Después, el pack que consume el servidor:

```
python mapeditor/tools/build_area_pack.py \
  --areas <out>/cyclopedia-areas.json \
  --masks <out>/cyclopedia-area-masks.json \
  --out <out>
```

Produce `world-areas.json` (804 KB medidos):

```
{ "version": 1, "cell": 256,
  "areas": [ { "id": 28, "main": 24, "name": "Thais City",
               "city": true, "z": 7, "tiles": 15483 } ],
  "pages": [ { "x": 32256, "y": 32000, "z": 7,
               "runs": [x_local, y_local, length, area_id, ...] } ] }
```

- 72 páginas de 256×256, 59,627 runs, 1,853,097 tiles.
- cero solapamientos entre sub-áreas (verificado tile a tile).
- 18 sub-áreas quedan marcadas `city` por nombre (City, Castle, Centre,
  Town, Village). Es heurística de arranque, no política: el operador la
  cura con una lista.
- lookup: página → array plano de runs; expandir a grilla `u16[65536]` da
  O(1) por tile. 128 KB por página expandida.

Los assets son propiedad de CipSoft. El JSON extraído es material derivado:
guardalo local, nunca lo commitees ni lo publiques. Las herramientas y los
schemas sí se pueden versionar.

## 3. qué se puede construir

### ciudades y refresh

- 18 sub-áreas con huella urbana; 978 de las 995 casas caen dentro de una
  máscara, 1,853,097 tiles cubiertos.
- con esa máscara se puede implementar el modelo retail 2019+:
  - ciudades: refresh legacy rodante (4×/día, 6 h).
  - resto: refresh diario en el server save.
  - casas: nunca reset.
- el asset no dice la política del server; solo los nombres/áreas. La lista
  `city` es heurística y se cura aparte.
- la máscara es de superficie (`z = 7`) y se aplica a todos los pisos por
  x/y: el subsuelo de Thais sigue siendo Thais.

### Cyclopedia Map / discovery

Estado real del servidor hoy:

- `data/scripts/discovery_system.lua` ya implementa el flujo completo:
  entrada a sub-área activa discovery, 7 puntos de vista por sub-área,
  progreso en KV por personaje, recompensas (achievements 470/539, outfit
  Discoverer, títulos de mapa) y los opcodes 0xDD sub 1, 5, 10.
- `data/scripts/discovery_geometry.lua` (1.05 MB) trae las huellas
  generadas desde las mismas máscaras: 204 exactas + 3 sub-áreas a mano
  (537, 538, 539); el pack nuevo reproduce las 204 exactas.
- el barrido era un `GlobalEvent` de 1 s por jugador con búsqueda lineal
  sobre ~276 rectángulos por sub-área (ver "implementado" abajo).

Lo que falta, y es donde entra este pack:

1. mover el lookup a C++ con `world-areas.json`: O(1) por tile en vez de
   276 rectángulos por segundo por jugador.
2. disparar en `Player::onCreatureMove` en vez de un timer de 1 s.
3. decidir el criterio de descubrimiento con la evidencia de wire real
   (`evidence/CYCLOPEDIA-WIRE-EVIDENCE.md`): qué manda el cliente, qué
   espera el cliente, y si `progress` es 0-100 o 0-7.
4. cubrir las 220 sub-áreas sin máscara: o se marcan como no descubribles,
   o se les agrega caja a mano en el override.

Implementado en esta ola:

- `src/map/area/area_index.{hpp,cpp}`: carga `world-areas.json`, expande
  páginas a `u16[65536]`, LRU de 64 páginas (8 MB), lookup O(1).
- boot: `Game::setGameState(INIT)` carga el pack antes de los scripts.
- Lua: `Game.getAreaId`, `Game.getAreaInfo`, `Game.isCityArea`.
- `discovery_system.lua`: el tick sale temprano si el jugador no cambió de
  tile, y `findSubarea` usa el índice como primera vía; la geometría de Lua
  queda como respaldo para las 3 sub-áreas manuales y los pisos que el
  override agrega.
- config: `toggleAreaIndex = true`, `areaPackFile = "world-areas.json"`.

Lo que falta de discovery:

- trigger en `Player::onCreatureMove` (hoy sigue el `GlobalEvent` de 1 s,
  ahora barato porque no recalcula si no hubo movimiento).
- decisión de producto sobre las 220 sub-áreas sin máscara.

### evidencia de wire (cliente oficial 15.33)

Corpus: 29 `.oxr` distintos, 684,987 records de servidor, 1,495 mensajes 0xDD.
Detalle completo en `evidence/CYCLOPEDIA-WIRE-EVIDENCE.md`.

| sub | qué manda el oficial | corrección aplicada |
|---|---|---|
| 1 DiscoveryData | dump completo en el login, no se reenvía al cambiar de área; `progress` 0-100 con **255 = sin progreso**; `status` 0 en 1,360 entradas | `progress = 255` y `status = 0` cuando no hay progreso |
| 5 SetDiscoveryArea | único que dispara en transiciones, con `poiTarget = 7` y POIs absolutos | sin cambio |
| 10 SetCurrentArea | **id de área principal** (24 Thais, 25 Venore), no de sub-área | se manda `def.mainArea` |
| 11 SetExploringArea | `0` en 259/259 | se manda `0` en vez de la sub-área |
| 0, 2, 9 | marcadores, raids y donaciones con ids de área principal | sin cambio |

Pendiente de decidir: el oficial manda solo 8-9 áreas principales en el dump
(5, 10, 18, 305, 329, 352, 466, 467, y 24 cuando hay progreso); nosotros
mandamos las 26 con contenido. Es un superconjunto, no un error de formato.

Los `minimap-32-*` son la base visual por sector; el cliente los revela al
explorar. Reproducir el sombreado exacto no requiere datos del server, solo
el estado de discovery.

### casas

- `staticmapdata` parece contener los layouts estáticos de las 995 casas.
- los metadatos (dueño, renta, subasta, nombre) siguen en DB/XML.
- si se confirma el schema, se puede generar un `houses.idx` con posición,
  tamaño y contenido base para el editor y para validar `world-houses.idx`.

## 4. qué no está en estos assets

- estado de discovery por jugador.
- política de refresh del servidor y qué área es ciudad.
- dueños, rentas o subastas de casas.
- datos de spawns, zonas o waypoints del server.
- huella de las 220 sub-áreas sin máscara (cuevas, POIs).
- semántica exacta de `status`/`progress`/`poiTarget` en 0xDD.

## 5. relación con el trabajo de sectores

- **nada** para el storage base/live: el bundle y el overlay no dependen de la
  Cyclopedia.
- **mucho** para la excepción de ciudades del floor reset y para la UI de
  Cyclopedia/houses.
- las casas sí se cruzan con `toggleMapOwnsHouseItems` y `world-houses.idx`.

## 6. siguiente paso recomendado

1. validar `staticmapdata` contra las 995 casas (id, centro, tamaño).
2. `AreaIndex` en C++: cargar `world-areas.json`, expandir páginas a
   `u16[65536]` con LRU, lookup O(1), hook en `Player::onCreatureMove`.
3. `mapRefreshMode`: `legacy_rolling` (7.7, actual) y `retail_daily`
   (SS diario, ciudades con legacy), con la máscara `city` del pack.
4. reemplazar la geometría aproximada de Lua por el pack y borrar el
   `GlobalEvent` de 1 s cuando el hook C++ esté en su lugar.
5. decidir las 220 sub-áreas sin máscara y la política de pisos.
