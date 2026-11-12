# mapas en sectores — pase medio

estado: plan listo, pendiente de aprobación. sin código de feature todavía.
rama sugerida para el plan: `docs/sector-maps-plan` (no creada todavía).
alcance: editor (RME Redux) + servidor (CrystalServer), con un formato común.

## meta

Reemplazar la carga de un `world.otbm` monolítico por un bundle de páginas
OTBM de 256×256×1, cargadas bajo demanda en el editor, y adoptar el mismo
bundle en el servidor en dos etapas (carga completa primero, carga perezosa
después). El OTBM monolítico queda como export/import y como camino de
compatibilidad.

## por qué 256×256 y por qué OTBM

Tres grids convivieron en CipSoft y conviene no confundirlos:

| grid | tamaño | uso original | uso acá |
|---|---|---|---|
| sector de servidor | 32×32 por piso | `.sec` de `origmap/` y `map/`, swap `.swp` | unidad lógica de runtime y archivo del live |
| cuadrante de automapa | 256×256 por piso | archivo `xxxyyyzz.map` del cliente | unidad de archivo/página de la base |
| chunk de render | 16×16 | — | caché VBO del editor |

La base y el live son datasets distintos, como en el 7.7: `origmap/` es la
base prístina y `map/` la copia viva de jugadores. Acá la base es el bundle de
páginas 256×256 y el live del servidor es `world-live/` con archivos 32×32.
El detalle está en `EVIDENCE-7.7.md`.

El editor ya está alineado a 256: el loader agrupa áreas en bloques de
256×256 (`source/io/iomap_otbm.cpp:500`) y el writer emite áreas con base
`pos & 0xFF00` (`source/io/otbm/tile_serialization_otbm.cpp:346-355`).
Una página de 256×256 por piso es exactamente 4×4 celdas de 64×64 del
`SpatialHashGrid` y 8×8 sectores históricos de 32×32.

Datos del mundo de referencia (`server/data-global/world/world.otbm`,
53,471,153 B gzip):

- 190,130,926 B descomprimidos, 19.49M nodos de tile.
- 123 cuadrantes, 1208 páginas (cuadrante, piso).
- página sin comprimir: mediana 75,368 B, media 157,392 B, máx 875,215 B.
- tiles por página: mediana 7,024, media 16,136, máx 65,536.
- 42 cuadrantes usan los 16 pisos; 25 usan uno solo.

32×32 como unidad de archivo de la base daría ~19k archivos y obligaría a
leer cientos de páginas por viewport; 256 es el punto donde archivo, página
residente y bloque del loader coinciden. El live del servidor sí usa 32×32
porque es la unidad de escritura de jugadores y el original. OTBM se mantiene:
cero migración de ítems, atributos, casas ni zonas, y cualquier herramienta
existente puede abrir una página suelta porque es un OTBM válido.

## decisiones

- ADR1 unidad de archivo = página 256×256×1 piso; unidad lógica = sector 32×32;
  runtime del editor = celda 64×64 / chunk 16×16. Ver `FORMAT.md`.
- ADR2 el encoding sigue siendo OTBM. El "pase medio" es de layout, no de
  formato binario. Un formato tipo `.sec` puede reemplazar la capa de página
  más adelante sin tocar editor ni servidor (la abstracción `PageStore` lo
  permite, no se implementa ahora).
- ADR3 el manifiesto es el punto de commit. Las páginas son inmutables por
  generación; un save escribe páginas nuevas, fsync, y recién entonces
  reemplaza `world.sectors.json` de forma atómica.
- ADR4 los sidecars globales (spawns, casas, zonas, waypoints) siguen siendo
  fuente de verdad y compatibilidad TFS. Los registros espaciales viven en
  RAM (spawns, casas, zonas) para que una página descargada no pierda datos.
- ADR5 el editor conserva un único `SpatialHashGrid` global. Cargar una página
  inserta 16 celdas en un piso; descargarla las quita. No hay un `Map` por
  página.
- ADR6 en v1 las páginas sucias nunca se descargan (no hay swap a disco en el
  editor). El presupuesto de memoria se defiende descargando páginas limpias.
- ADR7 el servidor adopta el bundle primero en modo lectura completa (S1);
  la carga perezosa (S2) y la eviction con swap (S3) son entregas separadas
  con gates propios.
- ADR8 `world.otbm` sigue existiendo como export monolítico y como entrada
  para servers/herramientas que no conocen el bundle.

## glosario

- **bundle**: manifest + páginas + global + sidecars. Se abre por
  `world.sectors.json`.
- **página**: `sectors/0128-0125-07.g0007.otbm`, 256×256 tiles, un piso, un
  `OTBM_TILE_AREA`.
- **cuadrante**: `(qx, qy) = (x >> 8, y >> 8)`; 123 en el mundo de referencia.
- **sector**: 32×32 tiles, unidad histórica de CipSoft; una página = 8×8
  sectores.
- **celda**: 64×64 tiles del `SpatialHashGrid`; una página = 4×4 celdas.
- **overlay / live**: `world-live/` del servidor (mutaciones de jugadores),
  equivalente a `map/` del 7.7. No es el bundle y no se mezcla con las páginas
  base (`origmap/`).

## orden de lectura

1. `ANALYSIS.md` — flujo actual, consumidores, datos medidos, referencia
   histórica.
2. `EVIDENCE-7.7.md` — modelo base/live del servidor original, con conteos y
   strings del binario.
3. `REFRESH.md` — floor reset: flag Refresh, cilindros, configuración y
   límites.
4. `FORMAT.md` — layout, manifiesto, página, protocolo de commit, CLI.
5. `CYCLOPEDIA.md` — ciudades, discovery, casas y assets del cliente moderno.
6. `LOADING-PERF.md` — baseline medido/derivado, catálogo de optimizaciones,
   streaming del servidor y veredicto ECS.
7. `PLAN.md` — olas, ramas, archivos, aceptación, gates.
8. `RISKS.md` — registro de riesgos y criterios de abandono.
9. `VERIFY.md` — evidencia de ejecución.
10. `evidence/` — reportes de investigación crudos (servidor, wire).

## invariantes

- V1 commit: el manifiesto es el único punto de commit. Un save deja el mapa
  en la generación vieja o en la nueva, nunca en una mezcla.
- V2 página: un archivo = un área = un cuadrante/piso; base correcta; todo
  tile dentro de su página.
- V3 manifiesto: sin duplicados, suma de tiles = `tile_count`, rutas
  relativas (M1–M5 de `FORMAT.md`).
- V4 integridad: hash de cada página y sidecar coincide con el manifiesto.
- V5 determinismo: mismo input y settings → mismos bytes de manifiesto y
  páginas.
- V6 no silencio: ninguna operación devuelve resultados parciales sin avisar;
  `getTile` sobre página ausente asevera en Debug.
- V7 memoria: residencia ≤ presupuesto; eviction solo de páginas limpias y
  sin pin.
- V8 punteros: descargar una página no deja `Tile*`/`Item*` vivos fuera del
  mapa (undo, selección, clipboard, live).
- V9 compatibilidad: el export monolítico carga en TFS, Canary y RME
  upstream.
- V10 sidecars: byte-estables, fuente de verdad, save desde registro sin
  escanear tiles.
- V11 crash: la generación anterior es recuperable; ninguna página
  referenciada queda ausente.
- V12 servidor: S1 produce el mismo mundo que el monolítico (hash).

## no objetivos

- no cambiar la serialización de tiles/ítems ni la semántica de OTBM.
- no reemplazar OTBM por un binario nuevo en este pase.
- no swap a disco en el editor v1.
- no eviction de páginas en el servidor en la primera entrega.
- no parches de mapa (`map.dat`) en S1/S2: se diseñan después, siempre sobre
  `world-live/`, nunca sobre la base.
- no abrir `world-live/` desde el editor en v1: la base es la fuente de
  autoría; ver el live es una vista/merge explícita posterior.
- no tocar cliente ni AAC: el cliente recibe el mundo por red y no lee mapas.
