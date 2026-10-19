# UI Design Spec — Action History & Session Recorder

> **Estado: `approved`.** El usuario aprobó el spec y, además, la opción **B**
> de grabación en dos PRs, con pruebas locales antes de publicar. La Fase 1
> (historial + jump) y la Fase 2 B (recorder) están especificadas; la Fase 2
> agrega el Anexo D para que el `SessionRecorderWindow` tenga diseño completo
> antes de codificarse (`WD-P03`).

| Campo | Valor |
|---|---|
| **Módulo** | Action History & Session Recorder |
| **Slug** | `action-history` |
| **Estado** | `approved` (Fase 1) — Fase 2 B aprobada en Anexo D |
| **Modo** | `DESIGN` → `IMPLEMENT` |
| **Patrón** | `C` (paleta/panel dockable; variante de panel AUI dedicado) |
| **Rama** | `feature/ui-action-history` |
| **Worktree** | `.local/share/opencode/worktree/8a936a/design/action-history` |
| **Baseline** | `master` @ `848dc5d7` |
| **Playbook** | `docs/ui/window-design-playbook.md` v`1.0` |
| **Reglas** | `WD-P01`…`WD-P06`, `WD-S01`…`WD-S07`, `WD-L01`…`WD-L09`, `WD-T01`…`WD-T06`, `WD-C01`…`WD-C08`, `WD-U01`…`WD-U09`, `WD-I01`…`WD-I05`, `WD-LC01`…`WD-LC05`, `WD-D01`…`WD-D04`, `WD-Q01`…`WD-Q06` |
| **Autor** | OpenCode design pass (DeepSeek V4.1 Flash) |
| **Fecha** | 19/10/2026 |

> **Nota de baseline documental:** el playbook existe en el checkout principal
> como `docs/ui/window-design-playbook.md`, pero hoy está **sin trackear** en
> git (`?? docs/`). Antes de mergear este spec hay que versionarlo en la misma
> rama o en un PR previo. El spec no lo modifica.

---

## 1. Objetivo, no-objetivos y usuarios

### 1.1 Objetivo

Permitir que un mapper vea la pila real de `BatchAction` del `ActionQueue`,
sepa en qué paso está, y salte a cualquier paso anterior o posterior con
`N` undo/redo, sin perder el contexto del mapa ni crear acciones nuevas.

### 1.2 No-objetivos

- **No** graba ni reproduce sesiones en este PR. La grabación se especifica en
  el Anexo A y se implementa en una segunda fase.
- **No** cambia la semántica de `Action`, `BatchAction`, `Change`, `undo()` ni
  `redo()`.
- **No** introduce un editor de acciones ni permite borrar/editar un paso
  individual. Solo navega y limpia el historial completo.
- **No** ordena la tabla por columnas: el orden cronológico es la semántica del
  historial.
- **No** modifica el mapa directamente. Toda mutación ocurre por el
  `ActionQueue` existente (`undo()`, `redo()`, `jumpTo()`).
- **No** se usa en vivo para saltos masivos: un jump multi-paso se deshabilita
  en sesiones live para evitar una tormenta de broadcasts.
- **No** reemplaza el menú `Edit → Undo/Redo` ni el toolbar estándar.

### 1.3 Usuarios y trabajos

| Usuario | Trabajo (job) | Frecuencia | Éxito |
|---|---|---|---|
| Mapper | Ver qué acciones recientes hay y volver a un estado anterior | Diaria | Lista clara + fila actual + jump |
| Mapper | Corregir un error de hace varios pasos sin hacer Ctrl+Z repetido | Ocasional | Jump directo con un solo comando |
| Mapper | Entender por qué el undo está limitado | Ocasional | Estado de `UNDO_SIZE`/`UNDO_MEM_SIZE` visible |
| Mapper en live | Navegar el historial sin desincronizar a los peers | Ocasional | Jump/clear deshabilitados con explicación |
| Mapper | Grabar y reproducir una sesión | Fase 2 | Diseño separado (Anexo A) |

---

## 2. Patrón y justificación

**Pattern:** `C` — panel dockable que acompaña al mapa, con la anatomía
`search + tabla virtualizada + acciones 2×2`.

**Por qué:**

- El historial es una lista tabular densa, no un formulario de configuración.
  La interacción principal es seleccionar y saltar, exactamente el caso de
  `TownPalettePanel` (search + `NanoVGTableCtrl` + `wxGridSizer(2,2,4,4)`).
- El usuario lo consulta **junto al mapa**, mientras dibuja; un diálogo modal
  cortaría el flujo y un dashboard de tarjetas (B) no aporta comparación ni
  drag & drop entre paneles.
- No es un editor sobre canvas (D): no hay drag & drop, hit-testing de celdas
  ni geometría propia. `NanoVGTableCtrl` ya resuelve filas, scroll virtual,
  selección, iconos y doble clic.
- La grabación de sesión (Fase 2) necesita transporte, archivo, progreso y
  replay; eso sí justifica un **Patrón B modeless separado**
  (`SessionRecorderWindow`). No se mezcla con la paleta de historial en este
  PR.
- **Variante de implementación:** el panel es un `wxPanel` en un pane AUI
  dedicado (`ActionHistory`), no una página de `PaletteWindow`. El historial es
  global al editor activo, no contenido del mapa; una página de palette se
  duplicaría por cada `PaletteWindow` y al seleccionarla se perdería el brush
  activo (`PaletteWindow::OnPageChanged` consulta `GetSelectedBrush()`). El
  shell reutiliza el patrón existente de `TilePropertiesPanel` y
  `LuaScriptsWindow`; el contenido respeta la anatomía C. No se crea un patrón
  nuevo.

**Alternativas descartadas:**

| Alternativa | Por qué no |
|---|---|
| **A** (formulario + ejecutar) | No hay una acción primaria de ejecución; el historial se navega, no se configura. La tabla quedaría desproporcionada frente a una rail vacía. |
| **B** (dashboard de tarjetas) | Solo hay un panel de datos; las tarjetas agregan chrome sin comparación ni drag & drop. Se reserva para el `SessionRecorderWindow` de Fase 2. |
| **D** (canvas custom) | La interacción es tabular. `NanoVGTableCtrl` ya es virtualizado; un canvas propio duplicaría selección, scroll y teclado. |
| Página dentro de `PaletteWindow` | Se duplica por cada palette, compite con el brush activo y no sigue el editor activo de forma natural. |

---

## 3. Anatomía

```
┌──────────────────────────────────────────────────────────────┐
│ Action History                                        [×]    │  ← AUI pane
├──────────────────────────────────────────────────────────────┤
│ [ Search actions...                                  ]      │  ← PaletteSearchCtrl
│ [ All types ▾ ]                                             │  ← wxChoice
│ ┌──────────────────────────────────────────────────────────┐ │
│ │ #   ●   Action                         State            │ │  ← header 24 DIP
│ ├──────────────────────────────────────────────────────────┤ │
│ │ 0   ⚑   Session start                 Now              │ │  ← start row
│ │         Beginning of undo history                        │ │
│ │ 1   ✏   Draw                           Done             │ │  ← past
│ │         Draw · 14:32:05                                  │ │
│ │ 2   ✏   Draw                           Now              │ │  ← current
│ │         Draw · 14:32:07                                  │ │
│ │ 3   🗑   Delete                         Redo             │ │  ← future
│ │         Delete · 14:33:10                                │ │
│ │ ...                                                      │ │
│ └──────────────────────────────────────────────────────────┘ │
│ Step 2 of 3.                                                │  ← status
│ Limit: 400 actions / 40 MB.                                │  ← hint (tooltip;
│                                                             │     visible en Warning
│                                                             │     si hay trim/redo)
│ ┌───────────────────┐ ┌───────────────────┐                 │
│ │ ↶ Undo            │ │ ↷ Redo            │                 │  ← 2×2, gap 4
│ ├───────────────────┤ ├───────────────────┤                 │
│ │ ⌖ Jump to Current │ │ 🗑 Clear History   │                 │
│ └───────────────────┘ └───────────────────┘                 │
└──────────────────────────────────────────────────────────────┘
```

- El ancho útil de la tabla es angosto (panel de 360 DIP por defecto). Por eso
  hay **4 columnas**: `#`, icono, acción (2 líneas) y estado. El tipo y la hora
  van en la segunda línea de la celda `Action`, no en columnas separadas.
- La fila actual se marca de dos formas: la selección accent del
  `NanoVGTableCtrl` (porque el panel la selecciona por `id`) y el texto
  `Now` en la columna `State`.
- `Session start` es una fila sintética que representa el estado anterior a la
  primera acción. Es la única forma de saltar a `current = 0` con un click.
- El panel no dibuja un título propio: el caption del pane AUI ya dice
  `Action History`.

---

## 4. Árbol de widgets

| # | Widget | Clase | Parent | Sizer | Proportion | Border | Notas |
|---|---|---|---|---|---|---|---|
| 1 | Pane | `wxAuiPaneInfo` + `ActionHistoryPanel` | `MainFrame` / `wxAuiManager` | — | — | — | `Name("ActionHistory")`, caption `Action History`, `Right().Layer(1).Position(2)`, `BestSize(360,540)`, `MinSize(300,380)`, `Hide()` |
| 2 | Root panel | `wxPanel` (`ActionHistoryPanel`) | 1 | `wxBoxSizer(VERTICAL)` | — | — | `Theme::Get(Theme::Role::Surface)` |
| 3 | Search | `PaletteSearchCtrl` | 2 | — | 0 | `wxEXPAND\|wxALL, 5` | `SetDescriptiveText("Search actions...")`, `Theme::GetFont(9,false)` |
| 4 | Type filter | `wxChoice` | 2 | — | 0 | `wxEXPAND\|wxLEFT\|wxRIGHT\|wxBOTTOM, 5` | Items fijos: `All types` + categorías; `Theme::GetFont(9,false)` |
| 5 | History table | `NanoVGTableCtrl` | 2 | — | 1 | `wxEXPAND\|wxLEFT\|wxRIGHT, 5` | `SetRowHeight(36)`, header 24 DIP, 4 columnas, sin sort |
| 6 | Status | `wxStaticText` | 2 | — | 0 | `wxEXPAND\|wxLEFT\|wxRIGHT\|wxTOP, 5` | `Theme::Role::TextSubtle`, `Theme::GetFont(9,false)` |
| 7 | Limit hint | `wxStaticText` | 2 | — | 0 | `wxEXPAND\|wxLEFT\|wxRIGHT\|wxTOP, 2` | `Theme::Role::Warning`; oculto salvo trim/redo descartado |
| 8 | Action grid | `wxGridSizer(2,2,4,4)` | 2 | — | 0 | `wxEXPAND\|wxALL, 5` | 4 botones, gap 4 (paleta) |
| 9 | Undo | `wxButton` | 8 | — | 1 | `wxEXPAND` | icono 16, 9 pt; `ICON_UNDO` |
| 10 | Redo | `wxButton` | 8 | — | 1 | `wxEXPAND` | icono 16, 9 pt; `ICON_REDO` |
| 11 | Jump to Current | `wxButton` | 8 | — | 1 | `wxEXPAND` | icono 16, 9 pt; `ICON_LOCATION_ARROW` |
| 12 | Clear History | `wxButton` | 8 | — | 1 | `wxEXPAND` | icono 16, 9 pt; `ICON_TRASH` |
| 13 | Row context menu | `wxMenu` | 5 | — | — | — | Se abre con click derecho; mismas acciones que los botones |

> El search matchea `HistoryEntry.label` y `HistoryEntry.type_name`; el
> `wxChoice` filtra por `ActionIdentifier`. No hay controles ocultos fuera de
> esta tabla. La fila sintética `Session start` es un `TableRow`, no un widget.
>
> `Record/Stop` no aparece en el MVP. Si se agrega en Fase 2, va en el
> `SessionRecorderWindow` (Patrón B), no en este panel.

---

## 5. Medidas exactas

| Elemento | Valor | Unidad | Fuente |
|---|---|---|---|
| Tamaño default del pane | `360 × 540` | DIP | Decisión de este spec; ancho mínimo para 4 columnas |
| Tamaño mínimo del pane | `300 × 380` | DIP | Decisión de este spec; valida labels de 2 líneas |
| Margen exterior del panel | `5` | px | Playbook §4.2 / `TownPalettePanel` (paleta) |
| Padding de búsqueda | `5` | px | `wxALL, 5` |
| Gap search → type filter | `5` | px | `wxBOTTOM, 5` del search; el choice no lleva `wxTOP` |
| Gap type filter → tabla | `5` | px | `wxBOTTOM, 5` del choice; la tabla no lleva `wxTOP` |
| Gap tabla → status | `5` | px | `wxTOP, 5` del status |
| Gap status → botones | `5` | px | `wxALL, 5` del grid |
| Gap entre botones | `4` | px | Playbook §4.2 / Patrón C (`wxGridSizer(2,2,4,4)`) |
| Alto de fila | `36` | DIP | Playbook §5.3 / `WD-L06` (paleta) |
| Header de tabla | `24` | DIP | `NanoVGTableCtrl::HeaderHeight()` |
| Columna `#` | `40` | DIP | Derecha; `0` y `1..N` |
| Columna icono | `24` | DIP | Centrada; icono 14 DIP |
| Columna `Action` | `0` (flex) | DIP | Ocupa el resto; 2 líneas |
| Columna `State` | `52` | DIP | Centrada; `Now`/`Done`/`Redo` |
| Ancho fijo total de columnas | `116` | DIP | `40 + 24 + 52` |
| Ancho útil a 360 DIP | `350` | DIP | `360 - 2×5` |
| Ancho flex de `Action` a 360 | `234` | DIP | `350 - 116` |
| Ancho flex de `Action` a 300 | `174` | DIP | `290 - 116` |
| Alto de botón | nativo del tema | px | Patrón C; no hay footer de 32 px |
| Icono de botón | `16` | px | `WD-T05` |
| Icono de tabla | `14` | px | `WD-T05` |
| Fuente de labels wx | `Theme::GetFont(9,false)` | pt | `WD-T02` |
| Fuente de tabla (interna) | `12` / `10` | px | `NanoVGTableCtrl`; no se duplica |
| Línea de estado | `9` | pt | `Theme::GetFont(9,false)` |

> No se usa `SetSize`/`SetMinSize` en el constructor del panel: el tamaño lo
> gobiernan `wxAuiPaneInfo::BestSize` y `MinSize` (`WD-L04`). Esos valores se
> pasan por `FromDIP` al construir el `wxAuiPaneInfo` (los números de la tabla
> son DIP, no píxeles físicos).
> No se agregan píxeles crudos nuevos: los únicos números son las columnas y
> los gaps de palette documentados arriba.

---

## 6. Tema y tipografía

| Uso | Rol / fuente | Valor |
|---|---|---|
| Fondo del panel | `Theme::Role::Surface` | — |
| Fondo de tabla | `Theme::Role::Background` | — |
| Header de tabla | `Theme::Role::RaisedSurface` | — |
| Selección de fila | `Theme::Role::Accent` + `Theme::Role::TextOnAccent` | — |
| Hover de fila | `Theme::Role::CardBaseHover` | — |
| Zebra de filas | `Theme::Role::Surface` / `Theme::Role::CardBase` | — |
| Texto principal de tabla | `Theme::Role::Text` | NVG 12 px |
| Texto secundario de tabla | `Theme::Role::TextSubtle` | NVG 10 px |
| Icono de tabla | `Theme::Role::Accent`; `TextOnAccent` si seleccionado | 14 px |
| Estado `Now` | texto de tabla; selección accent | — |
| Estado `Done` | `Theme::Role::TextSubtle` (texto de tabla secundario) | — |
| Estado `Redo` | `Theme::Role::TextSubtle` | — |
| Búsqueda / choice / botones | fuente del sistema `Theme::GetFont(9,false)` | — |
| Status | `Theme::Role::TextSubtle` | 9 pt |
| Trim / redo descartado | `Theme::Role::Warning` | 9 pt |
| Destructivo (Clear History) | `Theme::Role::Error` en el icono/tooltip | — |

**Iconos por tipo de acción** (`IMAGE_MANAGER`, 14 px en tabla):

| `ActionIdentifier` | Label de filtro | Icono |
|---|---|---|
| `ACTION_DRAW` | `Draw` | `ICON_PAINTBRUSH` |
| `ACTION_MOVE` | `Move` | `ICON_ARROWS_UP_DOWN_LEFT_RIGHT` |
| `ACTION_SELECT` | `Select` | `ICON_SQUARE` |
| `ACTION_DELETE_TILES` | `Delete` | `ICON_TRASH` |
| `ACTION_CUT_TILES` | `Cut` | `ICON_SCISSORS` |
| `ACTION_PASTE_TILES` | `Paste` | `ICON_PASTE` |
| `ACTION_RANDOMIZE` | `Randomize` | `ICON_SHUFFLE` |
| `ACTION_BORDERIZE` | `Borderize` | `ICON_BORDER_ALL` |
| `ACTION_SWITCHDOOR` | `Door` | `ICON_DOOR_OPEN` |
| `ACTION_ROTATE_ITEM` | `Rotate` | `ICON_ROTATE` |
| `ACTION_REPLACE_ITEMS` | `Replace` | `ICON_RIGHT_LEFT` |
| `ACTION_CHANGE_PROPERTIES` | `Properties` | `ICON_SLIDERS` |
| `ACTION_LUA_SCRIPT` | `Script` | `ICON_CODE` |
| `ACTION_REMOTE` | — | No aparece en el historial local |
| Fila `Session start` | — | `ICON_FLAG` |

No se agregan roles nuevos a `Theme`. No hay `wxColour(...)` ni
`nvgRGBA(...)` en el panel. Si `IMAGE_MANAGER` no resuelve un icono, la celda
queda vacía; el label sigue visible.

---

## 7. Estados

| Estado | Disparador | UI | Texto / color | Botones |
|---|---|---|---|---|
| `NoMap` | `g_gui.GetCurrentEditor() == nullptr` | Tabla vacía | `No map open.` / `TextSubtle` | Todos disabled |
| `Empty` | editor, `size == 0` | Tabla vacía | `No actions yet. Draw on the map to start the history.` | Undo/Redo/Jump/Clear disabled |
| `Ready` | `size > 0`, `0 < current < size` | Filas + fila actual `Now` | `Step C of N.` | Undo/Redo/Jump/Clear enabled |
| `AtStart` | `size > 0`, `current == 0` | Fila start `Now`; acciones `Redo` | `Step 0 of N. Nothing to undo.` | Undo disabled; Redo/Jump/Clear enabled |
| `AtEnd` | `size > 0`, `current == size` | Acción N `Now`; start/acciones previas `Done` | `Step N of N. Nothing to redo.` | Redo disabled; Undo/Jump/Clear enabled |
| `Filtered` | filtro/tipo no matchea ninguna fila | Tabla vacía | `N actions (0 shown).` | Clear enabled; Jump to Current limpia el filtro |
| `CurrentHidden` | el filtro oculta la fila `current` pero muestra otras | Filas sin selección actual | `Current step C is hidden by the filter.` | Jump to Current limpia el filtro |
| `Live` | `editor->live_manager.IsLive()` | Filas; click/Enter no saltan | `Live session: history jump and clear are disabled.` | Undo/Redo enabled (comportamiento existente); Jump to Current enabled (solo vista); Clear disabled |
| `Busy` | `editor->selection.isBusy()` | Filas; acciones de mapa bloqueadas | `Busy: selection in progress. History jump is disabled.` | Undo/Redo/Clear disabled; Jump to Current enabled (solo vista) |
| `Trimmed` | `snapshot.dropped_front > 0` | Modificador; no reemplaza el estado base | `N older actions dropped by the undo limit.` / `Warning` | Sin cambio |
| `RedoDiscarded` | `snapshot.dropped_redo > 0` | Modificador | `M redo actions discarded.` / `Warning` | Sin cambio |
| `NoLimit` | `UNDO_SIZE == 0` o `UNDO_MEM_SIZE == 0` | Igual que `Empty`/`Ready` | `Undo history is disabled by the current limit.` | Clear disabled si no hay filas |

- `NoMap`, `Empty`, `Filtered`, `AtStart` y `AtEnd` tienen textos distintos
  (`WD-U03`). `AtEnd` es el estado “Nothing to redo”.
- `Live`, `Busy`, `Trimmed` y `RedoDiscarded` son **modificadores**, no
  reemplazan el estado base. El status compone `estado base + razón`
  (por ejemplo `No actions yet. Live session: history jump and clear are
  disabled.`).
- `Busy` se evalúa con `selection.isBusy()`; las barras de progreso de carga
  son app-modales y ya bloquean la interacción, por lo que no se agrega un
  estado `Loading` separado.
- `Live` no deshabilita `Undo`/`Redo` de un paso: el editor ya los permite y
  el panel no cambia esa semántica. Solo bloquea el jump multi-paso y el
  clear.
- `Jump to Current` es **solo vista**: limpia filtros si hace falta, selecciona
  la fila actual y hace `EnsureVisible`. No modifica el mapa, por eso sigue
  habilitado en `Live`/`Busy`.
- El estado de límite se muestra siempre en el tooltip del status y, si hay
  trim o redo descartado, en la línea `Warning`.

---

## 8. Acciones

| Acción | Label | Icono | Shortcut | Enabled cuando | Confirmación | Undo |
|---|---|---|---|---|---|---|
| Undo | `Undo` | `ICON_UNDO` | `Ctrl+Z` | `current > 0` y no `Busy` | no | N/A: navega el historial existente |
| Redo | `Redo` | `ICON_REDO` | `Ctrl+Y`, `Ctrl+Shift+Z` | `current < size` y no `Busy` | no | N/A: navega el historial existente |
| Jump to Current | `Jump to Current` | `ICON_LOCATION_ARROW` | — | `size > 0` | no | N/A: solo vista (limpia filtro y hace scroll) |
| Clear History | `Clear History` | `ICON_TRASH` | — | `size > 0`, no `Live`, no `Busy` | sí, con conteo y aviso de revert | Sí: primero hace undo de todos los pasos retenidos (`jumpTo(0)`) y después limpia; el clear en sí no se puede deshacer y no recupera pasos ya dropeados por el límite |
| Jump to step (fila) | — | — | click, doble click, `Enter` | fila válida, no `Live`, no `Busy` | no | N/A: `N` undo/redo; se puede volver con el jump inverso |
| Jump to step (contexto) | `Jump to This Step` | — | — | fila válida, no `Live`, no `Busy` | no | N/A |
| Undo (contexto) | `Undo` | `ICON_UNDO` | — | `current > 0`, no `Busy` | no | N/A |
| Redo (contexto) | `Redo` | `ICON_REDO` | — | `current < size`, no `Busy` | no | N/A |
| Clear (contexto) | `Clear History...` | `ICON_TRASH` | — | `size > 0`, no `Live`, no `Busy` | sí, con conteo y aviso de revert | Sí: revierte los pasos retenidos y después limpia; el clear no es undoable |
| Record/Stop | — | — | — | Fase 2 | — | — |

- `Undo`/`Redo` llaman a `GUI::DoUndo()`/`GUI::DoRedo()` para conservar
  status, minimapa, paletas de zonas/houses y menubar.
- `Jump to step` llama a `EditorManager::DoJumpToHistory(target)`, que hace
  `N` undo o `N` redo en una sola operación y actualiza la UI una vez.
- `Clear History` llama a `EditorManager::ClearHistory()`: primero revierte
  todos los pasos retenidos con `jumpTo(0)` y recién después limpia la cola.
  El mapa vuelve al inicio de lo retenido; el clear en sí no se puede deshacer
  y no recupera los pasos que ya fueron dropeados por `UNDO_SIZE`/
  `UNDO_MEM_SIZE`. El mensaje de confirmación incluye el conteo, el aviso de
  revert y, si hubo trim, cuántos pasos viejos no se pueden recuperar.
- Ninguna acción del panel crea un `Action` nuevo. `WD-D01` se cumple porque
  no hay escrituras directas al mapa: todo pasa por el `ActionQueue`.
- El menú contextual replica las acciones de los botones (`WD-I03`); no tiene
  acciones destructivas exclusivas.

---

## 9. Mapa de entrada

| Entrada | Contexto | Acción | Excepción |
|---|---|---|---|
| `Esc` | panel, foco fuera del search | Oculta el pane AUI | Si el search tiene foco/texto, `PaletteSearchCtrl` limpia primero |
| `Enter` | tabla o panel | Jump a la fila seleccionada | Si el foco está en search/choice/botón, no robar |
| `Ctrl+Z` | panel, foco fuera de text controls | `DoUndo()` | En search, deja el undo de texto |
| `Ctrl+Y` / `Ctrl+Shift+Z` | panel, foco fuera de text controls | `DoRedo()` | idem |
| `↑` / `↓` / `Home` / `End` / `PageUp` / `PageDown` | tabla | Mueve la selección, **no** salta | Evita undo/redo accidental por teclado |
| Click izquierdo | fila | Selecciona + salta a ese paso | En `Live`/`Busy` solo selecciona |
| Doble click | fila | Selecciona + salta (idempotente) | En `Live`/`Busy` solo selecciona |
| Click derecho | fila | Selecciona + menú contextual | — |
| Rueda | tabla | Scroll virtual | — |
| Drag & drop | — | No aplica | — |

- El click se implementa con `wxEVT_LEFT_UP` + `GetRowAtY(y)` para no saltar
  en cada `wxEVT_LEFT_DOWN` ni al ordenar el header. Las flechas usan
  `SetSelection()` sin jump; `Enter`/doble click usan `SetOnActivate`.
- El foco en `wxSearchCtrl`, `wxTextCtrl`, `wxChoice` o `wxButton` conserva su
  comportamiento nativo (`WD-I01`).
- `Esc` en search limpia el filtro; un segundo `Esc` con foco en la tabla
  oculta el pane.
- No se interceptan teclas globales cuando el pane no tiene foco.

---

## 10. Persistencia y ciclo de vida

| Dato | Dónde | Cuándo se guarda | Cuándo se restaura | Validación |
|---|---|---|---|---|
| Visibilidad del pane | `Config::ACTION_HISTORY_VISIBLE` (`int`, default `0`) | `LayoutManager::SavePerspective()` al cerrar la app | `LayoutManager::LoadPerspective()` | `0/1`; si el pane está flotando fuera de pantalla, `Dock()` |
| Layout del pane | `Config::ACTION_HISTORY_LAYOUT` (`string`, default `""`) | `SavePerspective()` | `LoadPerspective()` con `LoadPaneInfo` | Si está vacío, `Right().Layer(1).Position(2).BestSize(360,540).MinSize(300,380)` |
| Filtro de tipo | `Config::ACTION_HISTORY_FILTER_TYPE` (`int`, default `-1` = All) | `OnFilterChanged`, `OnClose` del pane y `SavePerspective` | Constructor / `LoadPerspective` | Debe ser `-1` o un `ActionIdentifier` conocido; si no, `-1` |
| Texto de búsqueda | `Config::ACTION_HISTORY_FILTER_TEXT` (`string`, default `""`) | `Enter` en search, focus lost y `SavePerspective` | Constructor | Máximo 128 chars; recortar |
| Selección de fila | No se persiste | — | Al abrir se selecciona la fila `current` | La identidad es el índice actual, no un label |

**Ownership:**

- Tipo: **panel dockable** (`wxPanel` + `wxAuiPaneInfo`), no modal/modeless.
- Owner: `MainFrame` / `wxAuiManager`. El panel se destruye con la app.
- `Forget*Dialog()`: no aplica (no es `wxDialog`). `WD-S06`/`WD-LC02` no
  aplican.
- `DetachEditor()`: no hay un `Editor*` almacenado. El panel consulta
  `g_gui.GetCurrentEditor()` en cada refresh.
- Observer de editor: `MapTabbook::onEditorChanged(Editor*)` se setea en el
  constructor del panel y se limpia en `Detach()` (llamado desde el destructor
  y desde `MainFrame::OnExit` antes de destruir el AUI manager). Se invoca en
  `OnNotebookPageChanged`, `AddTab(select)` y `DeleteTab`.
- Observer de historial: `ActionQueue::onHistoryChange` se setea en el queue
  del editor activo. El lambda captura `this`, un `std::shared_ptr<bool>
  alive_` y el `ActionQueue*`; antes de tocar `this` verifica `*alive_` y que
  el queue siga siendo el del editor actual. Al destruir el panel,
  `*alive_ = false`; los callbacks viejos quedan inertes. No hay
  use-after-free al cerrar una pestaña.
- `WD-LC01` se cumple con el flag `alive_` + chequeo de editor actual.
- No se usa `delete window`; el pane lo destruye wxWidgets (`WD-LC05`).
- Al cerrar la última pestaña, `MapTabbook` notifica `nullptr`; el panel pasa
  a `NoMap` sin crash.

---

## 11. Inventario de reutilización

| Necesidad | Candidato | Path | API | Decisión | Justificación |
|---|---|---|---|---|---|
| Tabla virtualizada | `NanoVGTableCtrl` | `source/util/nanovg_table_ctrl.h` | `SetColumns`, `SetRows`, `SetRowHeight`, `SetOnActivate`, `SetOnContextMenu`, `SelectById`, `EnsureVisible` | **Reusar** | Scroll virtual, selección, iconos, doble clic, header fijo |
| Búsqueda | `PaletteSearchCtrl` | `source/palette/controls/palette_search_ctrl.h` | `SetDescriptiveText`, `wxEVT_TEXT` | **Reusar** | Clear/Escape estándar y protección de aceleradores |
| Filtro por tipo | `wxChoice` nativo | wxWidgets | `Append`, `SetSelection`, `wxEVT_CHOICE` | **Reusar** | No existe un control de filtro por categoría; el Spawn Validator usa radios nativos. No es un control custom |
| Acciones 2×2 | `wxButton` + `wxGridSizer(2,2,4,4)` | wxWidgets | — | **Reusar** | Anatomía C (`TownPalettePanel`) |
| Iconos | `IMAGE_MANAGER` | `source/util/image_manager.h` | `GetBitmap(ICON_*, 16)` | **Reusar** | `WD-T05` |
| Tema | `Theme` | `source/ui/theme.h` | `Get`, `GetFont`, `Grid` | **Reusar** | `WD-T01`, `WD-T02` |
| Pane dockable | `wxAuiManager` + `wxPanel` | `source/ui/main_frame.cpp`, `source/ui/tile_properties/` | `AddPane`, `GetPane`, `SavePaneInfo` | **Reusar** | Patrón existente de `TileProperties`/`ScriptManager` |
| Datos de historial | `ActionQueue` | `source/editor/action_queue.h/.cpp` | Nueva `getHistorySnapshot()` + `onHistoryChange` | **Extender** | No exponer `actions` (protected); snapshot por valor |
| Jump multi-paso | `ActionQueue` / `EditorManager` | `source/editor/action_queue.*`, `source/editor/managers/editor_manager.*` | Nuevos `jumpTo()` / `DoJumpToHistory()` | **Extender** | Reusar `BatchAction::undo/redo` y las side effects de `DoUndo/DoRedo` |
| Menú | `MainMenuBar` + `data/menubar.xml` | `source/ui/main_menubar.*`, `source/ui/menubar/` | `WIN_ACTION_HISTORY`, `OnActionHistoryWindow` | **Extender** | Cadena de menú existente |
| Hit-test externo de tabla | `NanoVGTableCtrl` | `source/util/nanovg_table_ctrl.*` | Nuevos `GetHeaderHeight()`, `GetRowAtY()` | **Extender** | El panel necesita saber si el click cayó en una fila; duplicar 24 px violaría `WD-C06` |
| Tarjeta | `CardPanel` | `source/ui/replace_tool/card_panel.h` | — | **No usar** | Patrón C no usa tarjetas; se reserva para Fase 2 (B) |
| Toolbar de grid | `TilesetGridToolbar` | `source/palette/controls/tileset_grid_toolbar.h` | — | **No usar** | No hay sort/labels/size; el filtro por tipo es un `wxChoice` |
| Celda de tile | `rme::ui::grid` | `source/util/grid_cell_renderer.h` | — | **No usar** | Es una tabla de texto/iconos, no un grid de sprites |

**No se crea ningún control nuevo.** Las dos extensiones de
`NanoVGTableCtrl` son accessors de solo lectura; no cambian el render ni la
API existente (`WD-C07`).

---

## 12. Datos y undo

| Operación | Datos que lee | Datos que escribe | Acción / undo | Contiguo (DOD) |
|---|---|---|---|---|
| Refresh | `ActionQueue` | `std::vector<HistoryEntry>` + `TableRow`s | No aplica | Sí; `HistoryEntry` en vector contiguo |
| Undo | `ActionQueue.current` | `current--`, mapa vía `BatchAction::undo()` | `DoUndo()`; el inverso es Redo | Sí (cola existente) |
| Redo | `ActionQueue.current` | `current++`, mapa vía `BatchAction::redo()` | `DoRedo()`; el inverso es Undo | Sí |
| Jump | `current` + target | `current = target`, mapa vía N `undo/redo` | `jumpTo()`; el inverso es jump al índice anterior | Sí |
| Clear History | `ActionQueue` | `jumpTo(0)` (revierte el mapa) + `actions.clear()`, `current=0`, contadores/memoria a 0 | `ClearHistory()`; revierte y después limpia, así que **ni el revert ni el clear** son undoables | Sí |
| Filtro/search | snapshot cacheado | UI only | No aplica | Sí |

**Modelo (`ActionQueue`):**

```cpp
struct HistoryEntry {
    size_t index;              // 0-based action index
    ActionIdentifier type;
    std::string label;         // getActionName(index)
    std::string type_name;     // getActionTypeName(type)
    int64_t timestamp;         // epoch seconds; 0 = unknown
    size_t action_count;       // BatchAction::size()
    size_t memory_size;        // BatchAction::memsize()
};

struct HistorySnapshot {
    std::vector<HistoryEntry> entries; // contiguous
    size_t current;                    // 0..entries.size()
    size_t memory_size;
    size_t dropped_front;              // trim por UNDO_SIZE/UNDO_MEM_SIZE
    size_t dropped_redo;               // rama futura descartada al agregar
    size_t max_actions;                // UNDO_SIZE
    size_t max_memory_bytes;           // UNDO_MEM_SIZE * 1 MiB
};

[[nodiscard]] HistorySnapshot getHistorySnapshot() const;
bool jumpTo(size_t target);
std::function<void()> onHistoryChange;
```

**Invariantes:**

- `0 <= current <= actions.size()` en todo momento.
- `current` es la cantidad de acciones aplicadas, no el índice de la última
  fila. `current == 0` es “antes de la primera acción”.
- `getHistorySnapshot()` es un value object; no expone `BatchAction*` ni
  `actions`. El panel no puede mutar la cola por accidente.
- `jumpTo(target)` clampea `target` a `[0, size]`; si `target == current`,
  devuelve `false` sin notificar.
- `jumpTo` itera `BatchAction::undo/redo` directamente para hacer **una sola**
  notificación (`editor.notifyStateChange()`, `notifyHistoryChange()`,
  `g_luaScripts.emit("actionChange")`) en lugar de `N`.
- `jumpTo` rechaza `editor.live_manager.IsLive()` y
  `editor.selection.isBusy()`. El panel además deshabilita la interacción.
- `onHistoryChange` se dispara en `addBatch` (acción local agregada/mergeada),
  `undo`, `redo`, `clear` y `jumpTo`. No se dispara para `ACTION_REMOTE` (no
  entra al historial local) ni para batches vacíos.
- No hay timers ni polling. El panel se refresca por callback y por
  `wxEVT_SHOW`; si un callback llega mientras `selection.isBusy()` es true,
  se programa **un** `CallAfter` para reevaluar después del `finish()`.
- `clear()` debe resetear `memory_size`, `dropped_front` y `dropped_redo`
  (hoy `memory_size` queda stale; se corrige en este PR).
- `getActionTypeName()` centraliza el switch que hoy vive dentro de
  `getActionName()`. `getActionName()` sigue devolviendo el label custom si
  existe.
- La tabla es virtualizada en paint; el snapshot se reconstruye una vez por
  cambio de historial/filtro. `N` está acotado por `UNDO_SIZE` (default 400)
  y `UNDO_MEM_SIZE` (default 40 MB). No se agrega un timer de refresh.
- El panel usa `id = full_row_index + 1` (start = 1, acción `i` = `i+2`) y
  `SelectById(current + 1)`. No usa índices de fila filtrada como identidad
  (`WD-U06`).

**Undo:**

- Jump no crea una acción; es navegación. El usuario puede volver con el jump
  inverso o con Undo/Redo.
- Clear History revierte los pasos retenidos (`jumpTo(0)`) y después limpia
  la cola. Es una operación **no undoable** porque el clear borra la evidencia
  para deshacer; se documenta como excepción explícita y se confirma con
  conteo + aviso de revert + aviso de trim.
- `WD-D01` se cumple: no hay una segunda vía de mutación del mapa.

---

## 13. Riesgos

| Riesgo | Probabilidad | Impacto | Mitigación |
|---|---|---|---|
| Jump de cientos de pasos bloquea la UI | media | alto | `jumpTo` hace una sola notificación; `wxBusyCursor` + status; documentar que es síncrono. Si aparece en QA, chunked jump en Fase 2 |
| Jump en live difunde N undo/redo a los peers | baja | alto | `jumpTo` rechaza `IsLive()`; el panel deshabilita click/Enter/Clear y explica por qué |
| Clear History revierte el mapa y el usuario no puede deshacerlo | media | alto | Confirmación con conteo + aviso “revierte al inicio de lo retenido” + aviso de pasos dropeados; el botón se deshabilita en live/busy |
| `ActionQueue` cambia mientras el panel pinta | baja | alto | Todo en UI thread; snapshot por valor; no se guardan punteros a `actions` |
| Pestaña cerrada deja un `Editor*` colgando | baja | alto | El panel no guarda `Editor*`; `alive_` + chequeo de queue actual + `MapTabbook::onEditorChanged` |
| El historial se recorta y la selección apunta a otra fila | media | medio | `SelectById(current+1)`; `CurrentHidden` + Jump to Current limpia filtro |
| `clear()` deja `memory_size` stale | alta (bug actual) | medio | Resetear `memory_size`/contadores en `clear()`; test manual de “clear + draw” |
| Labels largos se cortan en panel angosto | media | bajo | 2 líneas, labels canónicos cortos, scissor del control; no se duplica ellipsis |
| `GROUP_ACTIONS` mergea acciones y el usuario espera más filas | media | bajo | Cada fila es un `BatchAction` real (la unidad de undo); documentarlo en el status/tooltip |
| Pane flotante queda fuera de pantalla | baja | medio | `LoadPaneInfo` + validación de `wxDisplay` + `Dock()` como Minimap |
| Playbook sin trackear | alta | medio | Versionarlo antes del merge; el spec lo declara |
| Scope creep de grabación | media | alto | Anexo A solamente; no se implementa en este PR |

---

## 14. Criterios de aceptación

| # | Criterio | Regla | Cómo se verifica |
|---|---|---|---|
| 1 | El módulo sigue el Patrón C y declara la variante de pane AUI dedicado | `WD-S01`, `WD-S02`, `WD-S04` | Spec §2 + árbol §4 |
| 2 | No se crea un control nuevo; tabla/search/theme/iconos se reutilizan | `WD-P04`, `WD-C01`, `WD-C02`, `WD-C06`, `WD-C07` | Inventario §11 + diff |
| 3 | Pane 360×540 default, 300×380 mínimo, 5/5/4/5 gaps, fila 36, header 24 | `WD-L01`, `WD-L02`, `WD-L03`, `WD-L04`, `WD-L06` | Constructor + `wxAuiPaneInfo` + `SetRowHeight` |
| 4 | La tabla es virtualizada y la fila actual queda marcada (`Now` + selección) | `WD-C02`, `WD-U06` | `NanoVGTableCtrl` + `SelectById` + QA |
| 5 | Click/Enter/doble click saltan con N undo/redo; no crean acciones | `WD-D01`, `WD-U04` | `jumpTo` + QA |
| 6 | Undo/Redo/Jump/Clear reflejan `canUndo`/`canRedo`/live/busy; Clear revierte los pasos retenidos antes de limpiar | `WD-U04`, `WD-U05`, `WD-U02` | `UpdateButtons` + `ClearHistory` + QA |
| 7 | `NoMap`/`Empty`/`Ready`/`AtStart`/`AtEnd`/`Filtered`/`Live`/`Busy` tienen textos distintos | `WD-U03`, `WD-U07`, `WD-U08` | `RefreshStatus` + QA |
| 8 | Trim por `UNDO_SIZE`/`UNDO_MEM_SIZE` y redo descartado son visibles | `WD-U07` | `dropped_front`/`dropped_redo` + QA |
| 9 | Atajos `Ctrl+Z`, `Ctrl+Y`, `Ctrl+Shift+Z`, `Esc`, `Enter` respetan el foco | `WD-I01`, `WD-I02` | `OnCharHook` + QA |
| 10 | El menú contextual replica las acciones de los botones | `WD-I03` | Menú vs botones |
| 11 | No hay colores/fuentes hardcodeadas; iconos 16/14 por `IMAGE_MANAGER` | `WD-T01`, `WD-T02`, `WD-T05`, `WD-T06` | Grep + diff |
| 12 | Persistencia de visibilidad/layout/filtros y restauración segura | `WD-LC03` | `LayoutManager` + QA |
| 13 | Cerrar/cambiar pestaña con el pane abierto no crashea ni deja punteros | `WD-LC01`, `WD-LC05` | `alive_` + QA |
| 14 | Refresco por observer/callback, sin timers ni polling | `WD-D04` | `onHistoryChange` + grep de timers |
| 15 | Build limpio y sin warnings nuevos | `WD-Q01` | `ninja-dev` |
| 16 | Dark/light, 100/150/200 %, teclado y contexto verificados | `WD-Q02`, `WD-Q03`, `WD-Q06` | Matriz §15 |

---

## 15. Plan de QA

| Check | Método | Resultado esperado |
|---|---|---|
| Dark | Tema dark | Search, tabla, status y botones legibles |
| Light | Tema light | Idem; sin fondos negros residuales |
| 100/150/200 % | Escalar display | Columnas y labels sin cortes; botones 2×2 completos |
| Tamaño mínimo | Achicar el pane a 300×380 | Nada se corta; tabla scrollea; labels de 2 líneas |
| No map | Cerrar todas las pestañas | `No map open.`; todo disabled |
| Empty | Mapa nuevo sin acciones | `No actions yet...`; botones disabled |
| Ready | Dibujar 3 acciones | `Step 3 of 3`; fila actual `Now`; acciones previas `Done` |
| AtStart | Undo hasta 0 | Fila start `Now`; `Nothing to undo`; Redo enabled |
| AtEnd | Redo hasta N | Última fila `Now`; `Nothing to redo`; Undo enabled |
| Jump atrás | Click en una fila anterior | `N` undo; mapa vuelve exacto; fila `Now` se mueve |
| Jump adelante | Click en una fila futura | `N` redo; mapa avanza exacto |
| Click vs flechas | Click en fila; luego `↑/↓` | Click salta; flechas solo seleccionan; `Enter` salta |
| Doble click | Doble click en fila | Salta una vez (idempotente) |
| Context menu | Click derecho en fila | Jump/Undo/Redo/Clear; mismas condiciones que botones |
| Filter label | Buscar “Draw” | Solo draws; status `N actions (M shown)` |
| Filter type | Elegir `Delete` | Solo deletes; `current` puede quedar oculto |
| Filtered 0 | Buscar texto inexistente | `N actions (0 shown)`; Jump to Current limpia filtro |
| Current hidden | Filtrar una categoría sin la fila actual | `Current step C is hidden...`; Jump to Current limpia y selecciona |
| Trim | `UNDO_SIZE=5`, agregar 10 | `5` filas retenidas; `5 older actions dropped...`; jump funciona |
| Redo discard | Undo 3, dibujar 1 | `3 redo actions discarded.`; historial nuevo consistente |
| Clear cancel | Clear → No | Historial intacto; mapa intacto |
| Clear confirm | Clear → Yes | Historial vacío; mapa revertido al inicio de lo retenido; Undo/Redo disabled; status avisa si hubo trim |
| Clear con trim | `UNDO_SIZE=1`, agregar 3, Clear → Yes | Revierte el único paso retenido; avisa que los otros 2 no se pueden recuperar |
| Live | Iniciar live, abrir historial | `Live session...`; jump/clear disabled; Undo/Redo de un paso funciona |
| Busy | Iniciar selección larga | `Busy...`; acciones de mapa disabled; al terminar se rehabilita |
| Undo after jump | Jump y luego `Ctrl+Z` | El mapa vuelve al estado anterior del jump |
| Pane close/reopen | Cerrar con [×], reabrir desde Window | Layout/filtros restaurados; sin crash |
| Tab switch | Dos mapas abiertos, alternar | El historial sigue al editor activo |
| Tab close | Cerrar pestaña con pane abierto | `No map open` o el siguiente mapa; sin crash |
| Map tab close + live | Cerrar pestaña live con pane abierto | Sin crash; sin callbacks al editor destruido |
| Build | `ninja-dev` | `rme.exe` linkea; 0 errores nuevos |
| Grep | Colores/fuentes/métricas | Sin `wxColour(`/`nvgRGBA(`/`SetFont(wxFont` nuevos |
| Recording | Fase 2 | N/A en este PR |

> En fase `DESIGN` esta matriz no se ejecuta. En implementación, cada fila se
> marca `PASS`/`FAIL`/`NA`/`NOT RUN` con evidencia. `NOT RUN` no es `PASS`.

---

## 16. Plan de implementación

| Orden | Archivo | Cambio | Commit |
|---|---|---|---|
| 1 | `source/editor/action.h` | `BatchAction::getTimestamp()` público y const | `feat(editor): expose batch timestamp` |
| 2 | `source/editor/action_queue.h/.cpp` | `HistoryEntry`, `HistorySnapshot`, `getHistorySnapshot()`, `jumpTo()`, `onHistoryChange`, `getActionTypeName()`, contadores de trim/redo, `canUndo/canRedo` const, reset de `memory_size` en `clear()` | `feat(editor): add action history snapshot and jump` |
| 3 | `source/editor/managers/editor_manager.h/.cpp`, `source/ui/gui.h/.cpp` | `DoJumpToHistory()`, `ClearHistory()` y forwarders | `feat(editor): add history jump and clear commands` |
| 4 | `source/editor/editor_tabs.h/.cpp` | `onEditorChanged(Editor*)` en `MapTabbook`; notificar en page changed/add/delete | `feat(ui): notify active editor changes` |
| 5 | `source/util/nanovg_table_ctrl.h/.cpp` | `GetHeaderHeight()`, `GetRowAtY(int)` de solo lectura | `refactor(ui): expose table hit-test accessors` |
| 6 | `source/ui/action_history/action_history_panel.h/.cpp` | Panel C: search, choice, tabla, status, 2×2, observer, filtros, estados | `feat(ui): add Action History dock panel` |
| 7 | `source/ui/main_frame.cpp`, `source/ui/gui.h/.cpp`, `source/ui/managers/layout_manager.cpp`, `source/app/settings.h/.cpp` | Crear pane, puntero `action_history_panel`, `Detach()` en `OnExit`, persistir visibilidad/layout/filtros | `feat(ui): wire Action History pane and persistence` |
| 8 | `data/menubar.xml`, `source/ui/main_menubar.h/.cpp`, `source/ui/menubar/menubar_action_manager.cpp` | `Window → Action History` | `feat(ui): add Action History menu action` |
| 9 | `source/CMakeLists.txt` | Registrar `.h/.cpp` nuevos | `build: register action history panel` |
| 10 | Build + QA | `ninja-dev` + matriz §15 | `test(ui): verify action history` |

**Rama:** `feature/ui-action-history` desde `master` @ `848dc5d7`.
**Commits:** atómicos, en inglés, `Refs WD-###` cuando corresponda.
**No:** grabar sesiones, tocar `live_action.*`, cambiar la semántica de
`Action`/`Change`, crear un control nuevo, duplicar métricas de tabla, usar
`wxListCtrl`.

**Dependencia documental:** versionar
`docs/ui/window-design-playbook.md` (hoy untracked) antes del merge. El spec
puede mergearse en el mismo PR que el playbook o después de un PR previo.

---

## 17. Aprobación

- [x] Patrón justificado.
- [x] Árbol de widgets completo.
- [x] Medidas exactas (sin placeholders).
- [x] Estados y acciones completos.
- [x] Inventario de reutilización completo.
- [x] Riesgos y mitigaciones.
- [x] Criterios de aceptación con `WD-###`.
- [x] Plan de QA.
- [x] Plan de implementación.

**Estado:** `approved`.
**Aprobado por:** usuario — `19/10/2026` (Fase 1 + opción B en dos PRs, local primero).
**Notas:** la Fase 2 B se especifica en el Anexo D y se implementa en una rama/PR
separado (`feature/ui-action-history-recorder`). No se mezcla con la Fase 1.

---

## Anexo A — Grabación de sesión (Fase 2, no implementar en este PR)

> Este anexo compara las tres interpretaciones pedidas y recomienda **una**
> para la segunda fase. No es alcance del PR de historial + jump.

### A.1 Comparación

| Opción | Qué guarda | ¿Reproduce el mapa? | Peso | Costo | Riesgo | Alcance |
|---|---|---|---|---|---|---|
| **A. Log de metadatos** | Índice, tipo, label, timestamp, cantidad de acciones, memoria, bounds/posiciones tocadas | **No** | Muy bajo (KB) | S (1–2 días) | Bajo | Reporte/analítica de sesión; no playback |
| **B. Log de acciones serializadas** | `BatchAction` → `Action` → `Change` serializados (tiles, house exits, waypoints, town temples) + identidad del mapa + pre-state hash | **Sí**, sobre el mismo mapa base | Medio (proporcional a ediciones; cap 256 MB) | L (2–4 semanas) | Alto (formato, compatibilidad, divergencia) | Playback undoable por paso; recomendado |
| **C. Snapshot completo** | Mapa completo + cámara + selección + historial + estado de UI | **Sí**, estado exacto | Alto (100s de MB) | XL (4+ semanas) | Alto (disco, versiones, privacidad) | Backup/snapshot de proyecto, no “session recorder” |

### A.2 Recomendación

**Aprobado: B, en un PR separado de Fase 2.** Es la única opción que
reproduce las ediciones con un peso proporcional a lo editado. A no puede
reproducir; C es un snapshot de mapa, no una sesión incremental, y duplica la
infraestructura de guardado/backup. El usuario aprobó B en dos PRs con pruebas
locales antes de publicar (Anexo D).

**Fase 1 (PR 1):** historial + jump + clear + filtros + persistencia. Sin
grabación. **Fase 2 (PR 2):** recorder B según Anexo D. No mezclar ambos
alcances en el mismo PR.

### A.3 Definición de B (Fase 2)

| Campo | Decisión |
|---|---|
| **Formato** | Binario versionado, little-endian. Header: magic `RMESESS\0`, `uint16 version=1`, `uint16 header_size`, `uint32 flags`, `uint64 created_unix`, `uint64 identity_hash`, metadata del mapa (path UTF-8, OTBM/client/OTB versions, width/height), CRC. Steps: `step_index`, `action_type`, `timestamp`, `label`, `change_count`, changes (`change_type`, posición, house/town/waypoint data), `uint64 pre_state_hash` **por step** (hash agregado de los tiles viejos del step, no por change), `blob_uncompressed_size`, `compression`, `blob_len`, blob mini-OTBM con los tiles nuevos. Footer: `step_count`, `total_changes`, `bytes`, `crc32`, magic final. Compresión zlib (`compress2`/`uncompress`). |
| **Carpeta** | `FileSystem::GetLocalDataDirectory() + "sessions" + separator` (datos de usuario, no junto al mapa). El usuario puede cambiarla en Preferencias en una fase posterior. |
| **Extensión** | `.rmsession` |
| **Compatibilidad** | `version=1`; rechazar versiones futuras con mensaje claro. Cambios desconocidos = abortar. El replay exige que la identidad del mapa coincida (path, versiones OTBM/client/OTB, dimensiones, hash base). |
| **Tamaño máximo** | Default `256 MB` y `1,000,000` steps (configurables). Al llegar al cap: auto-stop, finalizar footer, conservar archivo válido y avisar. |
| **Mapa cambiado** | **Bloquear replay** si cambia la identidad base. Además, antes de aplicar cada change, comparar el `pre_state_hash` del tile/entidad; si no coincide, abortar en el primer paso divergente con `"Map diverged at step N"` y dejar los pasos ya aplicados undoables. No aplicar a ciegas por posición. |
| **Playback undoable** | **Sí.** Cada step grabado se reconstruye como un `BatchAction` y se aplica con `editor->addBatch(..., 0)` (sin merge). El replay entra al historial; el usuario puede deshacer paso a paso. No hay modo “read-only” en v1. |
| **Live/busy** | Replay deshabilitado si `IsLive()` o `selection.isBusy()`. La grabación se detiene si el mapa se cierra. |
| **Grouping** | Para que los límites de paso sean deterministas, la grabación desactiva `GROUP_ACTIONS` mientras está activa y restaura el valor anterior al detener. Documentarlo en el status del recorder. |
| **Hook** | `ActionQueue` expone un observer de solo lectura para el recorder (por ejemplo `onActionRecorded(const BatchAction&)`), sin abrir `actions`. El serializador vive en un módulo nuevo (`source/session/`), no en la UI. |
| **UI** | `SessionRecorderWindow` **Patrón B** modeless, con `CardPanel` “SESSION”: Record/Stop, Play/Pause/Step, file picker, elapsed time, step count, progress bar y status. Se abre desde `Action History → Record...` o `Window`. La paleta de historial no crece con transporte. |
| **Costo/riesgo** | Costo L: formato + serializer/deserializer de `Change`/`Tile` + replay builder + hashes + progreso/cancel + tests. Riesgo alto: compatibilidad de tiles/atributos, archivos parciales, memoria de undo, divergencia. Requiere su propio design spec y QA matrix. |

### A.4 Por qué no A o C

- **A** es barato pero no cumple “reproducir la sesión”; sirve como reporte.
  Podría incluirse como header/metadata dentro de B sin costo extra.
- **C** reproduce el estado exacto, pero es un backup/snapshot de mapa:
  archivos enormes, versionado OTBM, carga de mapa completa y ninguna
  granularidad de playback. No es el formato correcto para “grabar una
  sesión de trabajo”.

---

## Anexo B — Semántica de índices y filas

| Concepto | Valor |
|---|---|
| `current` | Cantidad de acciones aplicadas; `0..N` |
| Fila `Session start` | Índice de fila `0`; target `0`; `Now` si `current == 0` |
| Acción `i` (0-based) | Índice de fila `i+1`; target `i+1`; `Now` si `i+1 == current` |
| Estado `Done` | `fila < current` |
| Estado `Now` | `fila == current` |
| Estado `Redo` | `fila > current` |
| `TableRow.id` | `fila + 1` (nunca `0`, para que `SelectById` funcione) |
| Click/doble click/Enter | `target = fila` |
| `#` mostrado | `fila` (`0` en start, `1..N` en acciones) |
| Lua `getHistory` | Muestra `index = i+1` (1-based) |
| Lua `goToHistory(target)` | `target` es la cantidad de acciones aplicadas, igual que `current`; `0` = antes de la primera |
| UI target | Mismo contrato que Lua: `target = fila` |

Ejemplo con `N = 4`, `current = 2`:

```
fila 0  Session start   Done   target 0
fila 1  Draw            Done   target 1
fila 2  Draw            Now    target 2   ← current
fila 3  Delete          Redo   target 3
fila 4  Paste           Redo   target 4
```

Click en `fila 4` → target `4` → 2 redo. Click en `fila 0` → target `0` →
2 undo. La fila `Now` se mueve con `current`; la selección de tabla se
restaura por `id`.

---

## Anexo C — Decisiones explícitas

1. **Click salta, flechas no.** El requisito dice “click, doble click o
   Enter”. Para evitar que `↑/↓` disparen undo/redo en cada repetición, las
   flechas solo mueven la selección; `Enter`/doble click confirman. El click
   izquierdo salta en `LEFT_UP`.
2. **`Jump to Current` es solo vista.** Limpia filtros si la fila actual está
   oculta, la selecciona y hace scroll. No cambia el mapa, por eso funciona
   en live/busy.
3. **La fila `Session start` es sintética.** Solo aparece si `size > 0`; es la
   forma de saltar a `current = 0` sin un botón extra.
4. **`Clear History` revierte y después limpia.** Hace `jumpTo(0)` para
   devolver el mapa al inicio de lo retenido y recién entonces borra la pila.
   Ni el revert ni el clear son undoables; se confirman con conteo, aviso de
   revert y aviso de pasos dropeados por el límite.
5. **El panel no guarda `Editor*`.** Consulta el editor activo y usa un flag
   `alive_` para invalidar callbacks viejos. Es la defensa contra el cierre de
   pestaña.
6. **El panel es un pane AUI, no una página de palette.** Evita duplicación y
   no roba el brush activo.
7. **La grabación es Fase 2.** No se implementa `Record/Stop` en este PR.

---

## Anexo D — SessionRecorderWindow (Fase 2 B, aprobado)

> Diseño completo del recorder para el PR 2. No se implementa junto con la
> Fase 1. Patrón **B** (ventana modeless con tarjetas), como aprobó el usuario.

### D.1 Objetivo y no-objetivos

- **Objetivo:** grabar la sesión de edición a `.rmsession`, listar los pasos
  grabados y reproducirlos sobre el mismo mapa base, de forma undoable.
- **No-objetivos:** editar el archivo a mano, reproducir en vivo, reproducir
  sobre un mapa distinto, grabar cámara/selección por paso (se guardan como
  metadata de sesión, no como replay de cámara).

### D.2 Anatomía

```
┌──────────────────────────────────────────────────────────────────┐
│ Session Recorder                                          [×]    │
├──────────────────────────────────────────────────────────────────┤
│ ┌──────────────────────────────────────────────────────────────┐ │
│ │ SESSION                                                      │ │
│ │ File: [C:\...\sessions\map-20261019.rmsession] [Browse...]  │ │
│ │ [● Record] [▶ Play] [⏸ Pause] [■ Stop]                      │ │
│ │ State: Idle. No file loaded.                                │ │
│ │ [████████████░░░░░░░░░░░░░░]  Step 42 / 100                  │ │
│ └──────────────────────────────────────────────────────────────┘ │
│ ┌──────────────────────────────────────────────────────────────┐ │
│ │ RECORDED STEPS                                               │ │
│ │ ┌──────────────────────────────────────────────────────────┐ │ │
│ │ │ Step  Type      Label             Time    Chg   Size     │ │ │
│ │ │ 1     Draw      Draw              14:32   14    1.2 KB   │ │ │
│ │ │ ...                                                      │ │ │
│ │ └──────────────────────────────────────────────────────────┘ │ │
│ └──────────────────────────────────────────────────────────────┘ │
│                                            [Close]               │
└──────────────────────────────────────────────────────────────────┘
```

### D.3 Árbol de widgets y medidas

| # | Widget | Clase | Parent | Sizer | Proportion | Border | Notas |
|---|---|---|---|---|---|---|---|
| 1 | Ventana | `wxDialog` modeless | `MapWindow` | `wxBoxSizer(VERTICAL)` | — | — | 760×560 DIP, mínimo 600×420, `Surface` |
| 2 | Card SESSION | `CardPanel` | 1 | `wxBoxSizer(VERTICAL)` | 0 | `wxEXPAND\|wxALL, 4` | Header 40; contenido `Grid(2)=8` |
| 3 | File row | `wxBoxSizer(HORIZONTAL)` | 2 | — | 0 | `wxEXPAND` | label 9 pt + `wxTextCtrl` read-only + `Browse...` |
| 4 | Transport | `wxGridSizer(2,2,6,6)` | 2 | — | 0 | `wxEXPAND\|wxTOP, 8` | Record/Play/Pause/Stop, botones 32 px |
| 5 | State | `wxStaticText` | 2 | — | 0 | `wxEXPAND\|wxTOP, 8` | `TextSubtle`, 9 pt |
| 6 | Progress | `wxGauge` | 2 | — | 0 | `wxEXPAND\|wxTOP, 8` | alto 12 DIP, rango 0..steps |
| 7 | Card STEPS | `CardPanel` | 1 | `wxBoxSizer(VERTICAL)` | 1 | `wxEXPAND\|wxLEFT\|wxRIGHT\|wxBOTTOM, 4` | Header 40 |
| 8 | Steps table | `NanoVGTableCtrl` | 7 | — | 1 | `wxEXPAND\|wxALL, 8` | fila 34, header 24 |
| 9 | Footer | `wxBoxSizer(HORIZONTAL)` | 1 | — | 0 | `wxEXPAND\|wxALL, 8` | `AddStretchSpacer(1)` + Close 32 px |

Columnas de la tabla de pasos: `Step` 40 derecha, `Type` 90 izquierda,
`Label` 0 flex, `Time` 60 centro, `Changes` 60 derecha, `Size` 70 derecha.
Todas no sortables (el orden es el de grabación).

### D.4 Estados

| Estado | Disparador | UI | Texto | Botones |
|---|---|---|---|---|
| `Idle` | ventana abierta, sin archivo | tabla vacía | `Idle. No file loaded.` | Record enabled; Play/Pause/Stop disabled |
| `Recording` | Record | tabla crece en vivo | `Recording... N steps, X MB.` | Record = Stop; Play/Pause/Stop disabled |
| `Recorded` | Stop | tabla con N pasos | `Recorded N steps (X MB). Ready to replay.` | Play enabled; Record enabled (nuevo file) |
| `Playing` | Play | progreso avanza | `Playing step K of N...` | Pause/Stop enabled; Record disabled |
| `Paused` | Pause | progreso congelado | `Paused at step K of N.` | Play/Stop enabled |
| `Error` | fallo de I/O o formato | diálogo + status | `Error: <detalle>.` | Record/Play disabled |
| `MapMismatch` | hash base distinto | status `Warning` | `Map changed since recording; replay blocked.` | Play disabled |
| `CapReached` | 256 MB o 1M steps | status `Warning` | `Recording stopped: size cap reached.` | Record enabled |

### D.5 Acciones

| Acción | Label | Icono | Shortcut | Enabled cuando | Confirmación | Undo |
|---|---|---|---|---|---|---|
| Browse | `Browse...` | `ICON_FOLDER_OPEN` | `Ctrl+Shift+B` | Idle/Recorded | overwrite si existe | N/A |
| Record | `Record` | `ICON_RECORD_VINYL` | `Ctrl+R` | Idle/Recorded, no live | no | N/A (no toca el mapa) |
| Stop record | `Stop` | `ICON_STOP` | `Ctrl+R` | Recording | sí, finalizar | N/A |
| Play | `Play` | `ICON_PLAY` | `Enter` | Recorded, mapa coincide, no live | sí, si steps > 500 | Sí, un batch por paso |
| Pause | `Pause` | `ICON_PAUSE` | `Space` | Playing | no | N/A |
| Stop playback | `Stop` | `ICON_STOP` | `Esc` | Playing/Paused | no | Los pasos aplicados quedan undoables |
| Close | `Close` / `Stop and Close` | `ICON_XMARK` | `Esc` | siempre | si Recording: Yes = stop+close, No = minimizar y seguir grabando, Cancel = no cerrar | N/A |
| Minimize | `Minimize` | `ICON_WINDOW_MINIMIZE` | — | siempre | no | N/A; la grabación continúa minimizada |

`Play` agrega cada paso con `editor->addBatch(..., 0)`; `stacking_delay = 0`
para que no se mergeen. El replay se deshabilita en live/busy.
Si el mapa está al final de la sesión grabada, `Play` ofrece rebobinar al
índice inicial; si el mapa cambió respecto de ese índice, explica que debe
volver al estado inicial antes de reproducir. El mensaje de divergencia
(`Map diverged at step N`) incluye esa misma instrucción.

### D.6 Entrada

| Entrada | Acción | Excepción |
|---|---|---|
| `Ctrl+R` | Toggle Record/Stop | si el foco está en un text control, no robar |
| `Enter` | Play | si el foco está en un text control, no robar |
| `Space` | Pause/Resume | idem |
| `Esc` | Stop playback / Close | si Recording, pedir confirmación |
| `Ctrl+Shift+B` | Browse | — |

### D.7 Persistencia y ciclo de vida

| Dato | Dónde | Cuándo | Validación |
|---|---|---|---|
| Tamaño | `Config::SESSION_RECORDER_WINDOW_WIDTH/HEIGHT` | `OnClose` si no maximizada | mínimo 600×400 |
| Última carpeta | `Config::SESSION_LAST_DIRECTORY` | Browse/close | existe |
| Formato | `Config::SESSION_FORMAT_VERSION` | al grabar | `1` |

- Modeless owned by `MapWindow`: `ShowSessionRecorderDialog()` +
  `ForgetSessionRecorderDialog()` antes de `Destroy()` (`WD-S06`, `WD-LC02`).
- `DetachEditor()` en destructor y al cerrar pestaña (`WD-LC01`).
- El recorder no guarda `Editor*` fuera del ciclo de vida del tab.
- Posición default: esquina inferior derecha del área del mapa, con margen 24
  DIP, para no tapar el centro. El usuario puede arrastrarlo o minimizarlo.
- `wxMINIMIZE_BOX` + botón `Minimize`: minimizar **no** detiene la grabación;
  el usuario puede dibujar y restaurar la ventana desde la barra de tareas.
- Cerrar mientras graba ofrece `Yes = stop+close`, `No = minimize and keep
  recording`, `Cancel = keep open`; el [×] y el botón Close comparten el flujo.
- Si el mapa está al final de la sesión grabada, `Play` ofrece rebobinar al
  índice inicial antes de reproducir; si no, explica el requisito de estado.

### D.8 Plan de implementación (PR 2, rama `feature/ui-action-history-recorder`)

| Orden | Archivo | Cambio | Commit |
|---|---|---|---|
| 1 | `source/session/session_format.h/.cpp` | Header/footer, magic, versión, CRC | `feat(session): add rmsession format header` |
| 2 | `source/session/session_writer.h/.cpp` | Serializer de `BatchAction`/`Action`/`Change` + gzip | `feat(session): serialize recorded batches` |
| 3 | `source/session/session_reader.h/.cpp` | Parser versionado + validación de identidad/pre-state | `feat(session): read and validate rmsession` |
| 4 | `source/session/session_replay.h/.cpp` | Reconstrucción de `BatchAction` + `editor->addBatch` | `feat(session): replay recorded sessions` |
| 5 | `source/editor/action_queue.*` | Hook `onActionRecorded(const BatchAction&)` | `feat(editor): add recording hook` |
| 6 | `source/ui/action_history/session_recorder_window.h/.cpp` | Ventana B + transporte + tabla | `feat(ui): add Session Recorder window` |
| 7 | `source/ui/map_window.*`, `source/ui/menubar/*`, `data/menubar.xml` | Ownership, menú `Window → Session Recorder` | `feat(ui): wire Session Recorder` |
| 8 | `source/app/settings.*`, `source/CMakeLists.txt` | Config y fuentes | `build: register session recorder` |
| 9 | Build + QA del Anexo D | `ninja-dev` + matriz | `test(session): verify recorder and replay` |

> El PR 2 no se mezcla con el PR 1. Ambos viven en ramas separadas; el PR 2
> sale de `feature/ui-action-history` una vez que el PR 1 está verificado
> localmente.

### D.9 Estado de implementación local (19/10/2026)

- Compila y linkea limpio en `build-vs2022` (`rme.exe`, EXIT 0).
- La ventana `Session Recorder` abre, muestra `SESSION`/`RECORDED STEPS`,
  crea el archivo `.rmsession` al pulsar Record, lo finaliza con Stop y
  habilita Play.
- **Pendiente de QA manual end-to-end:** registrar una acción de mapa y
  reproducirla. El harness de mouse no logró dibujar sobre el mapa con la
  ventana del recorder abierta (la ventana está centrada y las coordenadas
  del click no llegaron al canvas); no se pudo confirmar la grabación de un
  step real.
- **Observación:** en una interacción con el mapa mientras el recorder estaba
  abierto, el proceso desapareció sin stack/log. No se reprodujo de forma
  determinista. Investigar antes de mergear.
- El formato implementado usa un `pre_state_hash` **por step** (agregado de
  tiles viejos), no por change; el Anexo A.3 ya refleja esa decisión.
