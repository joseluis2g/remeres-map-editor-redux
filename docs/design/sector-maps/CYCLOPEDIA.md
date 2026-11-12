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

## 2. herramienta de extracción

```
python mapeditor/tools/extract_cyclopedia.py \
  --client "F:\open tibia\clients\tibia-client-15.25.0a00a0" \
  --out <directorio-local>
```

Genera:

- `cyclopedia-areas.json`: 452 áreas, jerarquía, centros, flags, parents.
- `static-map.json`: 995 entradas con id, posición, tamaño y bytes de objetos.

Los assets son propiedad de CipSoft. El JSON extraído es material derivado:
guardalo local, nunca lo commitees ni lo publiques. La herramienta y el
schema sí se pueden versionar.

## 3. qué se puede construir

### ciudades y refresh

- las 28 regiones/ciudades dan nombres y centros; sirven para clasificar
  ciudad vs no-ciudad.
- no dan polígonos ni lista de sectores. Para una máscara de ciudad hacen
  falta los `Fields`/`houseareas` del 7.7, las PZ/towns del mapa, o polígonos
  autorados.
- con esa máscara se puede implementar el modelo retail 2019+:
  - ciudades: refresh legacy rodante (4×/día, 6 h).
  - resto: refresh diario en el server save.
  - casas: nunca reset.
- el asset no dice la política del server; solo los nombres/áreas.

### Cyclopedia Map / discovery

- el asset define el **catálogo** de áreas, no el estado descubierto por
  personaje.
- el discovery es progreso: bits por área/sector, persistencia, protocolo y
  UI. Es un subsistema aparte, no sale del `map-*.dat`.
- los `minimap-32-*` son la base visual por sector; el cliente los revela al
  explorar. Para reproducir discovery hace falta decidir el criterio
  (sector visitado, área visitada, evento) y el opcode.

### casas

- `staticmapdata` parece contener los layouts estáticos de las 995 casas.
- los metadatos (dueño, renta, subasta, nombre) siguen en DB/XML.
- si se confirma el schema, se puede generar un `houses.idx` con posición,
  tamaño y contenido base para el editor y para validar `world-houses.idx`.

## 4. qué no está en estos assets

- estado de discovery por jugador.
- polígonos de ciudad o de área.
- política de refresh del servidor.
- dueños, rentas o subastas de casas.
- datos de spawns, zonas o waypoints del server.

## 5. relación con el trabajo de sectores

- **nada** para el storage base/live: el bundle y el overlay no dependen de la
  Cyclopedia.
- **mucho** para la excepción de ciudades del floor reset y para la UI de
  Cyclopedia/houses.
- las casas sí se cruzan con `toggleMapOwnsHouseItems` y `world-houses.idx`.

## 6. siguiente paso recomendado

1. validar `staticmapdata` contra las 995 casas (id, centro, tamaño).
2. construir una máscara ciudad/no-ciudad con áreas + PZ/towns + 7.7
   `houseareas`; guardarla como sidecar, no dentro del OTBM.
3. implementar `mapRefreshMode`:
   - `legacy_rolling` (7.7, actual)
   - `retail_daily` (SS diario, ciudades con legacy)
4. separar el discovery de la Cyclopedia en su propio SPEC: sectores
   visitados, persistencia por personaje, opcode y UI.
