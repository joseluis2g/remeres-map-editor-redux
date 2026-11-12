# EVIDENCE — el modelo de dos datasets del servidor 7.7

Fuente local: `C:\Users\user\Downloads\tibia-game.tarball`, servidor 7.7
(fechas 21-05-2006). No se copia contenido al repo; solo rutas, conteos,
formato y strings del binario.

## 1. configuración

`.tibia`:

```
MAPPATH     = "/game/map"
ORIGMAPPATH = "/game/origmap"
DATAPATH    = "/game/dat"
SAVEPATH    = "/game/save"
```

Dos directorios de mapa, no uno.

## 2. contenido

| directorio | archivos | formato | rol |
|---|---|---|---|
| `map/` | 9,873 `.sec` | texto 7.7, cabecera `# Data for sector X/Y/Z`, claves `x-y` sin padding | copia viva que el servidor lee y reescribe |
| `origmap/` | 9,873 `.sec` | texto, cabecera `# Sector File`, claves `00-00` con padding | base prístina, nunca se parchea |
| `map.bak/` | 9,478 `.sec` | binario 7.5, nombre hex de 7 caracteres, 12,288 B | backup previo al cambio de formato 7.55 |
| `save/` | `game.pid` | — | estado de proceso |
| `dat/` | `map.dat`, `mem.dat`, `houses.dat`, `owners.dat`, `moveuse.dat`, `circles.dat`, `houseareas.dat`, `objects.srv`, `conversion.lst` | texto/binario | metadatos globales, no sectores |

`dat/map.dat`:

```
SectorXMin =  996
SectorXMax = 1043
SectorYMin =  984
SectorYMax = 1031
SectorZMin =    0
SectorZMax =   15
RefreshedCylinders = 8
NewbieStart / VeteranStart
Mark = ("Thais",[32369,32215,7]) ...
Depot = (0,"Thais",1000) ...
```

`dat/mem.dat`:

```
Objects   = 33554432
CacheSize = 20971520
```

## 3. diferencia entre base y vivo

Comparación de los 9,873 pares `(map, origmap)`:

- 2,612 sectores distintos.
- 55,735 tiles distintos.
- las diferencias son ítems agregados, por ejemplo:
  - `353` → `353, 3559`
  - `354` → `354, 3376`
  - `799, 4636` → `799, 4636, 3270, 3562`

Eso es exactamente el rastro de jugadores: drops, cuerpos, objetos movidos.
`map/` es la copia mutable; `origmap/` queda intacta.

## 4. strings del binario `bin/game`

```
origmappath
InitSector: Sektor %d/%d/%d existiert schon.
SwapSector: Es kann kein Sektor ausgelagert werden.
Lagere Sector %d/%d/%d ein...
UnswapSector: Sektor %d/%d/%d ist nicht ausgelagert.
DeleteSwappedSectors: Unterverzeichnis %s nicht gefunden
LoadSector: Kann Datei "%s" nicht lesen.
LoadMap: Unterverzeichnis %s nicht gefunden
SaveSector: Sektor %d/%d/%d ist leer.
SaveSector: Kann Datei %s nicht schreiben.
SaveMap: Karte wird schon gespeichert.
RefreshSector: Fehler beim Auslesen der Daten (%s).
PatchSector: Fehler %d beim Umbenennen von %s.
%s/%08ld.swp
%d-%d-%d.sec
%s/%04u-%04u-%02u.sec
%s/%04u-%04u-%02u.sec~
cannot patch ORIGMAP
%s/map.dat
ApplyPatch / ApplyPatches
Patche kompletten Sektor %d/%d/%d ...
Patche Teile von Sektor %d/%d/%d (Patch %d) ...
user werden nicht gepatcht.
LoadSectorOrder / ProcessLoadSectorOrder
```

Lectura:

- `InitSector` crea/inicializa un sector en el mapa vivo si no existe.
- `LoadSector` lee de `map/`; `SaveSector` escribe con temp `~`.
- `SwapSector`/`UnswapSector` mueven sectores a `%s/%08ld.swp` y los
  devuelven; `DeleteSwappedSectors` limpia.
- `PatchSector`/`ApplyPatches` aplican parches al mapa vivo. El string
  `cannot patch ORIGMAP` confirma que la base no se toca.
- `LoadSectorOrder` permite cargar sectores en un orden explícito (patches,
  puertas, dependencias).

## 5. geometría

- `map.dat`: 48×48×16 sectores posibles (36,864), 9,873 existentes.
- sector = 32×32 tiles por piso, nombre `%04u-%04u-%02u.sec`
  (x/32, y/32, z). Ejemplo: `0996-0984-07` cubre x 31,872..31,903,
  y 31,488..31,519, piso 7.
- rango del mundo 7.7: x 31,872..33,408, y 31,488..33,024 (1,536×1,536).
- cliente: automapa en archivos de 256×256 por piso, `xxxyyyzz.map`.

## 6. floor reset (Refresh)

- flag de tile `Refresh` en el `.sec`: `21-04: Refresh, Content={351}`.
- `map/`: 694,625 tiles con el flag; `origmap/`: 694,421.
- `map.dat`: `RefreshedCylinders = 8`; cilindro = 32×32×16; el hilo de
  decompilación calcula un ciclo de ~4 horas por tile (el orden recorre
  sectores en x/y).
- `RefreshSector`, `SectorRefreshable`, `Refreshe Sektor %d/%d/%d ...` y
  `RefreshMap: Fehler beim Bearbeiten der Datei (%s)` en `bin/game`.
- `cannot patch ORIGMAP`: el reset trabaja sobre el mapa vivo, nunca sobre la
  base.
- casas: el mapa guarda los tiles de casa; `houses.dat`, `owners.dat` y
  `houseareas.dat` son metadatos. El reset no borra una casa con dueño.
- el `.sec` sólo guarda IDs; no hay timestamp por item. La "edad" es la
  posición del cilindro en el ciclo.

### tiempos y hardcode

| dato | valor | dónde vive |
|---|---|---|
| `RefreshedCylinders` | 8 por minuto | `dat/map.dat` (config) |
| tick del refresh | ~1 minuto | código (no está en `.tibia` ni `map.dat`) |
| cilindro | 32×32 tiles × 16 pisos (inferido) | código |
| columnas del mundo 7.7 | 48×48 = 2,304 | bounds 996..1043 / 984..1031 |
| ciclo completo | 2,304 / 8 = 288 min = 4.8 h (inferido) | cálculo |
| primer sector tras boot | minutos | cursor `RefreshX/RefreshY` |
| bug de la decompilación | cursor en `INT_MAX` → ~100 h hasta el primero | hilo OTLand |
| Tibia moderna (retail) | daily map refresh at server save, cities/houses excluded; legacy city resets 4×/day | official news 2019-09-16 + TibiaWiki |

### qué es hecho y qué es inferencia

Hecho, con evidencia local:

- `map.dat` trae `RefreshedCylinders = 8` y los bounds 996..1043 / 984..1031.
- el flag `Refresh` está en 694,421 tiles de `origmap` y 694,625 de `map`.
- `bin/game` contiene `refreshedcylinders`, `RefreshSector`, `SectorRefreshable`
  y `RefreshMap`.
- el hilo de OTLand reporta ~4 h por tile y documenta el cursor
  `RefreshX/RefreshY` y el bug de las ~100 h.

Inferencia:

- que el cilindro sea la columna completa 32×32×16. El timing lo sostiene:
  2,304 columnas / 8 por minuto = 4.8 h, cerca de las ~4 h observadas. Si
  fuera un sector 32×32×1, los 9,873 sectores existentes tardarían 20.6 h.
  El texto citado no define explícitamente la altura del cilindro; para
  confirmarlo al 100 % hay que leer `map.cc` de la decompilación de fusion32.
- el ciclo de 4.8 h es el cálculo con esos números, no un valor impreso por el
  servidor.

### evidencia moderna (retail)

La evidencia más fuerte es un anuncio oficial de CipSoft del 2019-09-16
(`tibia.com/news/?subtopic=newsarchive&id=5200`), citado textualmente por
TibiaQA y Tibiopedia:

> Tomorrow's server save will result in a map refresh which affects all areas
> except cities and houses. Any items which are left on the ground will be
> removed. This will from then on be a daily occurrence. Cities where refresh
> mechanisms have existed previously will continue to function as before.

Eso cambia el modelo: desde 2019 el retail hace **un refresh diario en el
server save** para casi todo el mapa, salvo ciudades y casas; las ciudades
mantienen los mecanismos viejos. No es el barrido continuo de cilindros del
7.7 para todo el mundo.

Evidencia de comunidad que lo confirma:

- TibiaQA #95: el floor reset "clásico" ocurre 4 veces por día cada 6 h, en
  zonas separadas, similar a respawns; no resetea si hay jugadores cerca; hay
  lugares que sólo resetean en updates; después del server save siempre hay
  reset; después del reset aparecen Daily Respawns. Feyrist resetea cada 30
  min.
- TibiaQA #9311: excepciones observadas al reset diario del SS: sewers de
  Issavi, un spot de Edron, Hellspawns de Yalahar, partes de WOTE, Grim
  Reapers y Pirates.
- Reddit (r/TibiaMMO): "when floor reset happens, it occurs on each sector
  separately, and prioritising those sectors that don't have players on".
- Tibiantis (servidor old-school que reimplementa el 7.7), foro oficial:
  "Map is divided on sectors, each sector has a size of 32x32 tiles... Cylinder
  is a set of sectors of the same [x, y] coordinates but different floors...
  Every minute 8 cylinders are refreshed... the interval is 4h48min
  everywhere." Eso confirma el modelo de cilindro 32×32×16 y 8/min.
- Tibiopedia (PL): el hilo "Map Refresh" cita el anuncio oficial; "Reset
  podłogi" reporta que después del SS desaparece la basura.

Conclusión: hay dos eras.

- 7.7 (2006): barrido continuo de cilindros, 8/min, ~4.8 h por ciclo.
- retail 2019+: refresh diario en el server save para todo menos ciudades y
  casas; las ciudades conservan el mecanismo viejo de 4×/día; algunas zonas
  quedan fuera por bugs/decisiones.

Nuestro código implementa la era 7.7. Para la era retail falta un modo
`daily_server_save` que dispare el reset de todas las áreas elegibles en el
save diario y excluya ciudades/casas; hoy no está implementado.

Fuentes modernas:

- `https://www.tibia.com/news/?subtopic=newsarchive&id=5200` (2019-09-16;
  bloquea fetch directo, el texto está citado en TibiaQA/Tibiopedia).
- `https://www.tibiaqa.com/95/when-are-the-floor-resets-and-are-they-at-the-same-time-on-every-world`
- `https://www.tibiaqa.com/9311/public-places-that-are-not-affected-by-the-daily-server-save-floor-reset`
- `https://tibiantis.online/?page=viewtopic&id=215`
- `https://tibiopedia.pl/forum/t/25838,Map-Refresh,1`
- `https://tibiopedia.pl/forum/t/27530,Reset-podlogi,1`
- `https://www.reddit.com/r/TibiaMMO/comments/x1zbr7/time_is_everything/`
- `https://tibia.fandom.com/wiki/Floor_Reset`

Nuestra limpieza sí es CipSoft-style: cilindros 32×32×16, cursor x-rápido y
restauración de tiles `Refresh`, con el ritmo calculado para 4.8 h. Detalle en
`REFRESH.md`.

## 7. qué cambia en nuestro plan

1. El bundle es la **base** (`origmap`), inmutable. El servidor nunca escribe
   en `sectors/`; solo lee.
2. El servidor tiene un **live** propio (`map`), separado:
   `world-live/`, por sector, con escritura temp + rename. Nuestro
   `SectorStore` ya es ese delta; falta el nombre y el tamaño de archivo.
3. El live se puede escribir por sector 32×32 como CipSoft, aunque el runtime
   de CrystalServer siga usando `MapSector` 16×16. Una página base 256×256
   contiene 8×8 sectores 32×32.
4. La eviction (S3) usa `world-swap/*.swp`, equivalente a `%08ld.swp`, y se
   borra al cerrar/limpiar.
5. Los parches (`world-live/patches/*.dat`) se aplican **después** de base +
   live y **nunca** a la base. Quedan fuera de S1/S2; son una entrega aparte.
6. El editor abre la base. Ver el live es una vista/merge explícito, no un
   guardado implícito. El mapper no debe pisar datos de jugadores por abrir
   un mapa.
7. `map.dat` (bounds, starts, marks, depots) es metadato global: bounds y
   descripción viven en el manifiesto; starts/marks/depots son config del
   servidor, no del bundle.
