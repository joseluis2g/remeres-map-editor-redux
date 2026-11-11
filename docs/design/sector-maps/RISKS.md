# RISKS — mapas en sectores

Severidad: A = pierde datos o corrompe, B = resultado incorrecto, C = UX o
rendimiento. Probabilidad: alta/media/baja.

| id | riesgo | sev | prob | mitigación | prueba |
|---|---|---|---|---|---|
| R1 | undo/redo guarda `Tile*`/`Item*`; al descargar una página quedan colgados | A | alta | pin de páginas del historial; descarte explícito del historial al exceder presupuesto; ASan/valgrind | test de editar, evict, undo/redo; CI Linux con ASan |
| R2 | selección, copy/paste y drag guardan punteros a tiles ausentes | A | alta | selección por posiciones; `ensureLoaded` del bounding box + margen; pin temporal durante drag | test de seleccionar, cambiar de piso, pegar |
| R3 | brushes de borde leen vecinos fuera de la página | B | alta | margen de carga de 8 tiles; `ensureLoaded` del footprint + borde | fixture de autoborder en el seam (4 páginas) |
| R4 | el registro de spawns cambia pick/delete/move/undo y rompe criaturas | A | media | refactor en P2 con paridad XML byte a byte y conteos; tests de move/delete | save→load→save XML idéntico; 87,330 criaturas |
| R5 | house tiles repartidos entre páginas; índice desincronizado | B | media | `world-houses.idx` como fuente de posiciones; verificación en `verify --deep`; regeneración | comparar índice vs páginas en el mundo ref (109,744 tiles) |
| R6 | zonas dependen de posiciones de tiles y de páginas cargadas | B | media | `ZoneIndex` residente y actualizado en edición; documentar semántica en servidor S2 | rebuild de zonas igual a carga completa |
| R7 | minimapa al zoom-out fuerza todo el mapa y crea miles de texturas 512×512 | C | alta | mips por página (64×64) y muestreo por nivel; límite de texturas visibles | abrir minimapa en zoom máximo, medir VRAM y ms |
| R8 | páginas sucias nunca se descargan; sesión larga crece hasta el mapa completo | C | alta | presupuesto + aviso; swap a disco como deuda posterior; autosave opcional | editar 500 páginas, medir RSS y aviso |
| R9 | sidecars y manifiesto no commitean juntos; crash deja XML de otra generación | B | media | escribir sidecars antes del manifiesto, hashes en el manifiesto, `.prev`, aviso al abrir | crash matrix punto 3 |
| R10 | 1,208 archivos por mundo; antivirus/OneDrive/red bloquean replaces | B | media | helper único con reintento y error con ruta; nunca escribir en el directorio del usuario desde tests | test read-only, archivo bloqueado |
| R11 | `std::filesystem::rename` no reemplaza en Windows | A | alta | `ReplaceFileW`/`MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`, un helper | test de replace sobre archivo existente |
| R12 | gzip por página agrega overhead y el nivel default puede inflar el total | C | baja | nivel configurable; medir total comprimido vs monolítico (3.56× hoy) | split con niveles 1/3/6 y tabla de tamaño/tiempo |
| R13 | orden de tiles distinto al writer actual cambia bytes del export | C | alta | aceptar igualdad semántica; documentar; `verify` compara contenido, no bytes | merge→load→save y comparación semántica |
| R14 | inflar 1,208 streams cuesta más que un stream grande | C | media | prefetch presupuestado; medir p50/p99; cache de página en RAM | benchmark de 1,000 cargas |
| R15 | manifiesto JSON corrupto o borrado deja el bundle inabrible | A | media | `.prev`, escritura atómica, verificación de schema, recuperación al abrir | truncar el manifiesto y abrir |
| R16 | el save duplica espacio (generaciones) y puede llenar el disco | B | media | retención 1, GC tras commit, chequeo de espacio antes de escribir | disco lleno simulado |
| R17 | `House` del servidor guarda `shared_ptr<HouseTile>`; evict deja tiles vivos o duplica | A | alta | pin de páginas con casas; S2 solo si se puede garantizar; no evict en S1 | test de casa con jugador dentro y page swap |
| R18 | spawns al boot tocan casi todo el mapa y anulan la carga perezosa | A | alta | activación de spawns por página; no spawnear al boot en S2 | boot S2 sin cargar páginas de spawn; caminata |
| R19 | zonas del servidor se llenan al parsear; páginas ausentes = zonas incompletas | B | alta | cargar posiciones de zona por página; documentar; pin de zonas críticas | consulta de zona antes/después de cargar página |
| R20 | pathfinding A* cruza páginas no cargadas | A | media | cargar páginas del trayecto o limitar pathfinding al área activa; S3 | ruta larga entre cuadrantes |
| R21 | live editing aplica acciones sobre páginas ausentes | B | media | `ensureLoaded` en el receptor antes de aplicar; cola si está en carga | sesión live con pan a zona no cargada |
| R22 | scripts Lua iteran o leen el mapa global | B | media | `lua_api_map` pasa por el stream; `getTile` asegura página; documentar | script que recorre todo el mapa |
| R23 | split necesita el buffer de 190 MB + rangos de áreas | C | baja | rangos por área (171k ≈ 2 MB); buffer único como hoy; opción de streaming futuro | medir pico de RSS del CLI |
| R24 | páginas con distinta versión de ítems | A | baja | validar `items.major/minor` por página; rechazar mezcla | página con versión alterada |
| R25 | manifiesto con páginas duplicadas o base inválida | B | media | V2/V3 en `verify`; el loader rechaza duplicados | manifiesto manipulado |
| R26 | colisión `world-live/` (live) vs `sectors/` (páginas base) | C | alta | renombrar overlay a `world-live/` en S1 con lectura compat; documentar | deploy con overlay existente |
| R27 | CI no puede usar el mundo real (tamaño/licencia) | C | media | fixtures chicos versionados + job opcional con el mapa local | CI verde sin el mundo; job manual documentado |
| R28 | datos de fusion32 tienen restricción legal (HTTP 451) | C | media | usar solo documentación pública; no vendorizar código decompilado | revisión de fuentes en `ANALYSIS.md` §6 |
| R29 | varias pestañas de mapa compiten por el presupuesto | C | media | presupuesto global repartido; LRU entre mapas; mínimo por mapa | abrir 3 bundles y medir |
| R30 | confusión de vocabulario (sector/página/cuadrante/celda/chunk) | C | alta | glosario en README; nombres de código `Page*`, `SectorSize=32` solo lógico | revisión de PR |
| R31 | `getTile` devuelve null en página ausente y una herramienta lo lee como vacío | B | alta | aserción en Debug; API de stream obligatoria; auditoría de call sites | grep de `getTile(` + tests de paridad |
| R32 | spawn con centro en una página y criaturas en la vecina (radio hasta 30) | B | alta | materializar criaturas por área con índice criatura→página, no por página de tile | fixture de spawn en el seam |
| R33 | cambio de `width/height` invalida páginas fuera del nuevo límite | C | baja | manifest+props actualizan límites; páginas fuera quedan hasta el próximo save | cambiar propiedades y guardar |
| R34 | confundir base con live y guardar jugadores dentro del bundle base | A | alta | base `sectors/` de solo lectura; live `world-live/` separado; hash de base verificado tras cada save | hash base antes/después de boot+save |
| R35 | el editor abre `world-live/` y pisa la base al guardar | A | media | editor abre solo la base; ver el live es una vista/merge explícita, nunca un save implícito | abrir bundle + live y guardar, hash base intacto |
| R36 | migrar el live de 16×16 a archivos 32×32 mezcla formatos | B | media | leer 16×16 viejo si falta el 32×32; escribir siempre 32×32; marcar versión en el archivo | fixture con live 16×16 y boot nuevo |
| R37 | `world-swap/` tratado como fuente de verdad | A | baja | swap es caché; se borra al limpiar; no se versiona ni se copia | borrar swap y reiniciar |

## matriz de verificación

| invariante | prueba |
|---|---|
| V1 commit: manifiesto viejo o nuevo, nunca mezcla | crash matrix P5 |
| V2 página = un área, base correcta | `verify` + unit |
| V3 sin páginas duplicadas ni tiles fuera | `verify` + fixture manipulado |
| V4 hashes | `verify` + corrupción inducida |
| V5 manifiesto determinista | split dos veces, diff byte |
| V6 no hay operación silenciosamente parcial | paridad de herramientas P4 |
| V7 presupuesto de RAM se respeta | forzar 128 MB |
| V8 paginación no deja punteros colgados | ASan + undo/evict |
| V9 export monolítico compatible | abrir en TFS/Canary/RME upstream |
| V10 sidecars byte-estables | save→load→save SHA256 |
| V11 crash no pierde la generación previa | kill en 5 puntos |
| V12 servidor S1 = mismo mundo | hash de mundo |

## criterios de abandono

- P3: p99 > 8 ms o punteros colgados tras dos intentos → quedarse en P2.
- P4: búsqueda o cleaner sin paridad → modo "mapa completo" explícito.
- P7: hash de mundo distinto → no adoptar en servidor.
- P8: RSS de boot > 40% o criaturas perdidas → no hacer S2.
