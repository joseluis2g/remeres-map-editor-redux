# UI QA — Action History (Fase 1)

| Campo | Valor |
|---|---|
| **Ventana / módulo** | Action History (panel AUI) |
| **Archivos** | `source/ui/action_history/action_history_panel.*`, `source/editor/action_queue.*`, `source/editor/managers/editor_manager.*`, `source/editor/editor_tabs.*`, `source/util/nanovg_table_ctrl.h` |
| **Patrón** | `C` (panel dockable dedicado) |
| **Baseline** | `master` @ `848dc5d7` |
| **Playbook** | `docs/ui/window-design-playbook.md` v`1.0` |
| **Modo** | `QA` |
| **Veredicto** | `PASS WITH ISSUES` |
| **Build** | `build-vs2022`, config `RelWithDebInfo`, target `rme` |
| **Evidencia local** | `C:\Users\user\AppData\Local\Temp\opencode\rme-*.png` (capturas del harness) |

---

## 1. Resumen ejecutivo

Se verificó el panel con el mapa `blue_valley.otbm` y el cliente `Project-Ravoc-main/client/data/things/1530` en una sesión gráfica real. El panel renderiza, sigue el editor activo, lista el historial real, marca la fila actual, refleja trim/redo descartado, salta con undo/redo y Clear History ahora revierte los pasos retenidos antes de limpiar. El build linkea limpio.

**Queda un issue mayor:** en una corrida se observó que el proceso desapareció después de abrir/cambiar a `newheaven-tracked.otbm`; no se pudo reproducir en la corrida limpia de `blue_valley.otbm` y no hay stack. Queda como blocker de merge hasta reproducirlo o descartarlo. Además, varias filas de QA (dark/light, 150/200 %, mínimo, teclado, contexto, live/busy) quedaron `NOT RUN`.

**Blockers:** 1 · **Major:** 0 · **Minor:** 1 (warning C4099, ya corregido)

---

## 2. Hallazgos

### Blockers

| # | Regla | Ubicación | Hallazgo | Fix mínimo |
|---|---|---|---|---|
| 1 | `WD-LC01`, `WD-Q04` | `source/ui/action_history/action_history_panel.cpp`, `source/editor/editor_tabs.cpp` (sospecha) | En una corrida, al abrir/cambiar a `newheaven-tracked.otbm` el proceso desapareció. No se reprodujo en la corrida limpia de `blue_valley.otbm`; no hay stack ni dump. | Reproducir con el mismo mapa y capturar stack/dump; verificar `onEditorChanged`/`onHistoryChange` y el cierre de pestaña. No mergear hasta descartarlo. |

### Minor

| # | Regla | Ubicación | Hallazgo | Fix mínimo |
|---|---|---|---|---|
| 1 | `WD-Q01` | `source/ui/action_history/action_history_panel.h` | `TableRow` estaba forward-declarado como `class` y el tipo real es `struct` (warning C4099). | Ya corregido a `struct TableRow;`; build sin el warning. |

---

## 3. Verificación regla por regla

### Proceso

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-P01` | PASS | Playbook y AGENTS leídos; spec §1–§17 |
| `WD-P02` | PASS | `git branch --show-current` = `feature/ui-action-history` |
| `WD-P03` | PASS | Spec aprobado (`docs/ui/designs/action-history.md`, estado `approved`) |
| `WD-P04` | PASS | Inventario §11 del spec |
| `WD-P05` | PASS | Este reporte |
| `WD-P06` | NA | El playbook no se modificó en este PR |

### Shell y patrón

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-S01` | PASS | Patrón C, variante de pane AUI dedicado justificada en spec §2 |
| `WD-S02` | PASS | `wxPanel`, `wxButton`, `wxChoice`, `wxStaticText`, `PaletteSearchCtrl` |
| `WD-S03` | PASS | Sin headers falsos ni `wxStaticLine` |
| `WD-S04` | PASS | NanoVG solo en `NanoVGTableCtrl`; controles nativos en el shell |
| `WD-S05` | NA | No hay canvas custom propio |
| `WD-S06` | NA | No es un `wxDialog` modeless |
| `WD-S07` | PASS | Sin `wxSplitterWindow` |

### Layout

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-L01` | PASS | 5 px de palette, gap 4 en 2×2, 5 entre bloques |
| `WD-L02` | PASS | `Theme::Grid`/`FromDIP` en el pane; `SetRowHeight(36)` |
| `WD-L03` | PASS | Tabla `proportion 1`; resto `0` |
| `WD-L04` | PASS | `BestSize`/`MinSize` en `wxAuiPaneInfo`, no en el constructor |
| `WD-L05` | NA | No hay footer de acción primaria |
| `WD-L06` | PASS | Fila 36 DIP; header 24 DIP |
| `WD-L07` | PASS | 4 columnas; panel de 360 DIP |
| `WD-L08` | PASS | `wxGridSizer(2,2,4,4)` |
| `WD-L09` | NOT RUN | No se achicó el pane al mínimo 300×380 en la sesión gráfica |

### Tema y tipografía

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-T01` | PASS | Sin `wxColour(`/`nvgRGBA(` nuevos; grep §7 |
| `WD-T02` | PASS | `Theme::GetFont(9,false)`; tabla usa 12/10 internos |
| `WD-T03` | PASS | Accent/TextOnAccent en tabla; Warning en trim; Error en Clear |
| `WD-T04` | PASS | `TextSubtle` en status/limit; `TextOnAccent` en selección |
| `WD-T05` | PASS | Iconos 16 px en botones, 14 px en tabla |
| `WD-T06` | NA | No hay botones icon-only sin label |

### Componentes

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-C01` | PASS | `PaletteSearchCtrl` |
| `WD-C02` | PASS | `NanoVGTableCtrl` con scroll virtual |
| `WD-C03` | NA | No hay sort/labels/size; el filtro de tipo es `wxChoice` nativo |
| `WD-C04` | NA | No es un grid de tiles |
| `WD-C05` | NA | Patrón C no usa `CardPanel` |
| `WD-C06` | PASS | Header 24/index 40/icon 24/state 52 viven en el panel; el header 24 lo expone el control |
| `WD-C07` | NA | No se creó un control nuevo; solo 2 accessors de lectura en el control compartido |
| `WD-C08` | NA | No edita creature/spawn/house/item |

### Estado y feedback

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-U01` | PASS | No hay auto-scan ni polling; refresh por callbacks |
| `WD-U02` | PASS | Clear History con conteo + confirmación + revert; el clear no es undoable |
| `WD-U03` | PASS | Empty/AtStart/AtEnd/Filtered/NoMap/Live/Busy con textos distintos |
| `WD-U04` | PASS | Undo/Redo/Jump/Clear se deshabilitan según `current/size/live/busy` |
| `WD-U05` | PASS | Trim y redo descartado visibles en `Warning` |
| `WD-U06` | PASS | `id = fila + 1`; `SelectById(current + 1)`; filtro por enum |
| `WD-U07` | PASS | Status `Step C of N`, `M shown`, `Nothing to redo/undo` |
| `WD-U08` | PASS | `No actions yet.` visible |
| `WD-U09` | NA | No hay ejecución masiva previa |

### Entrada

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-I01` | NOT RUN | Esc/Enter no se probaron con teclado real; implementados en `OnCharHook` |
| `WD-I02` | NOT RUN | Ctrl+Z/Y/Shift+Z no se probaron con foco en el panel |
| `WD-I03` | NOT RUN | Menú contextual no se abrió en la sesión |
| `WD-I04` | NA | Sin drag & drop |
| `WD-I05` | NOT RUN | Hover/cursor no se verificaron visualmente |

### Ciclo de vida

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-LC01` | FAIL | Crash observado una vez al cambiar a `newheaven-tracked.otbm`; no reproducido en `blue_valley` |
| `WD-LC02` | NA | No es modeless |
| `WD-LC03` | PASS | Pane visible restaurado desde `action_history_visible`; layout/filtros persistidos en config |
| `WD-LC04` | NA | No es modal |
| `WD-LC05` | PASS | Sin `delete window`; grep §7 |

### Datos y undo

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-D01` | PASS | No hay escrituras directas al mapa; undo/redo/jump/clear usan `ActionQueue` |
| `WD-D02` | PASS | `HistorySnapshot` con `std::vector<HistoryEntry>` |
| `WD-D03` | PASS | IDs estables de fila; filtro por `ActionIdentifier` |
| `WD-D04` | PASS | Sin lógica de negocio en paint; tabla compartida |

### QA

| Regla | Estado | Evidencia |
|---|---|---|
| `WD-Q01` | PASS | `rme.vcxproj -> ...\RelWithDebInfo\rme.exe`; EXIT 0; sin warnings tras C4099 |
| `WD-Q02` | NOT RUN | Solo tema del sistema y 100 % |
| `WD-Q03` | NOT RUN | Teclado/contexto no probados |
| `WD-Q04` | FAIL | Cambio de pestaña observado; cierre de pestaña no probado y crash sin reproducir |
| `WD-Q05` | PASS | grep de colores/fuentes/métricas §7 |
| `WD-Q06` | PASS | Este reporte |

---

## 4. Matriz de QA manual

| Check | Resultado | Evidencia |
|---|---|---|
| Build limpio | PASS | `cmake --build build-vs2022 --config RelWithDebInfo --target rme` → link OK, EXIT 0 |
| Pane visible por config | PASS | `rme-clear-1.png`: Action History a la derecha |
| Empty state | PASS | `rme-clear-1.png`: `No actions yet.` + botones disabled |
| Lista con acciones | PASS | `rme-clear-2.png`: Session start + Draw rows |
| Fila actual marcada | PASS | `rme-clear-2.png`: Draw `Now` seleccionada en accent |
| Estados Done/Now/Redo | PASS | `rme-jump-2.png`: fila 0 `Now`; filas 1–4 `Redo` |
| Status Step C of N | PASS | `rme-clear-2.png`: `Step 2 of 2. Nothing to redo.` |
| Status Nothing to undo | PASS | `rme-jump-2.png`: `Step 0 of 4. Nothing to undo.` |
| Trim por UNDO_MEM_SIZE | PASS | `rme-clear-1.png`: `13 older actions dropped by the undo limit.` |
| Redo descartado | PASS | `rme-history-11.png`: `7 redo actions discarded.` |
| Jump a paso anterior | PASS | `rme-jump-2.png`: click en Session start → current 0; mapa revierte |
| Jump a paso futuro | PASS | `rme-history-11.png`: filas futuras visibles; Redo habilitado |
| Undo/Redo buttons | PASS | `rme-history-12.png`: status `Redo action`, estado actualizado |
| Clear History revierte + limpia | PASS | `rme-clear-2.png` (2 Draw + bricks) → `rme-clear-3.png` (`No actions yet`, bricks revertidos, status `reverted 2 of 2 retained step(s)`) |
| Clear History cancel | NOT RUN | No se probó “No” |
| Clear con trim | NOT RUN | No se probó con `UNDO_SIZE`/memoria chicos |
| Editor/tab change | PASS | `rme-jump-3.png`: pestaña `newheaven-tracked.otbm`, panel `No actions yet` |
| Map tab close | NOT RUN | No se cerró la pestaña; el crash observado ocurrió en un cambio de pestaña |
| Search por label | NOT RUN | No se automatizó el tipeo en `PaletteSearchCtrl` |
| Filtro por tipo | NOT RUN | No se abrió el `wxChoice` |
| Current hidden por filtro | NOT RUN | Depende del filtro |
| Context menu | NOT RUN | No se abrió |
| Teclado Esc/Enter/Ctrl+Z/Y | NOT RUN | No se probó con foco real |
| Dark / Light | NOT RUN | Solo tema del sistema |
| 100 / 150 / 200 % | NOT RUN | Solo 100 % |
| Tamaño mínimo 300×380 | NOT RUN | No se arrastró el pane al mínimo |
| Live | NOT RUN | No se inició sesión live |
| Busy (selection) | NOT RUN | No se forzó una sesión de selección larga |
| Pane close/reopen | NOT RUN | No se usó el [×] ni el menú Window |
| `newheaven-tracked` crash | FAIL | Proceso desapareció una vez; no reproducido; sin stack |

---

## 5. No verificado

| Qué | Por qué | Cómo verificarlo |
|---|---|---|
| Dark/light | No se cambió el tema | Preferences → Theme → Dark/Light, abrir panel |
| 150/200 % | No se cambió el escalado | Escalar display y repetir; verificar labels/2×2 |
| Tamaño mínimo | No se arrastró el splitter AUI | Achicar el pane a 300×380; nada se corta |
| Teclado | No se enviaron teclas reales al panel | Foco en tabla: ↑/↓, Enter, Ctrl+Z/Y, Esc; foco en search: Esc limpia |
| Context menu | No se abrió | Click derecho en fila; Jump/Undo/Redo/Clear |
| Search/tipo | No se tipeó/seleccionó | Buscar “Draw”, elegir “Delete”, verificar `M shown` |
| Live | No se inició live | Host/Join, abrir panel; jump/clear disabled, Undo/Redo de un paso |
| Busy | No se forzó | Iniciar selección larga; panel `Busy`, acciones disabled |
| Pane close/reopen | No se usó el [×] | Cerrar pane, reabrir desde Window → Action History, verificar layout |
| Map tab close | No se cerró | Cerrar pestaña con panel abierto; verificar `No map open` / siguiente mapa |
| Crash de `newheaven-tracked` | Sin stack | Reproducir con ese mapa y capturar dump/stack; revisar `onEditorChanged` y cierre |

---

## 6. Veredicto y próximos pasos

- **Veredicto:** `PASS WITH ISSUES`.
- **Bloquea merge:** **sí**, hasta reproducir/descartar el crash de cambio de pestaña y completar dark/light, 150/200 %, teclado, contexto y cierre de pestaña.
- **Fix inmediato:** investigar el crash de `newheaven-tracked.otbm`; no se encontró un defecto determinista en el flujo limpio de `blue_valley.otbm`.
- **Deuda aceptada:** search/filtro, live/busy y mínimo quedan como QA manual pendiente.
- **Reglas waiveadas:** ninguna.

---

## 7. Evidencia de comandos

```powershell
git branch --show-current
# feature/ui-action-history

git log --oneline -6
# 4c67ff38 fix(ui): declare TableRow as struct for forward declaration
# 737aee11 feat(ui): wire Action History pane and menu
# a0d42aa2 feat(ui): add Action History dock panel
# c7a666fb feat(ui): add editor change and table hit-test hooks
# 52a3c0a0 feat(editor): add action history snapshot and jump

cmake --preset vs2022-vcpkg -DVCPKG_INSTALLED_DIR=... -DVCPKG_MANIFEST_INSTALL=OFF
cmake --build build-vs2022 --config RelWithDebInfo --target rme
# rme.vcxproj -> ...\build-vs2022\RelWithDebInfo\rme.exe
# EXIT:0

git diff -U0 master...HEAD -- source/ui source/palette |
  Select-String -Pattern 'wxColour\(|nvgRGBA\(|SetFont\(|FromDIP\(|SetSize\(|SetMinSize\('
# Solo SetFont(Theme::GetFont(...)) y FromDIP en BestSize/MinSize
```

Capturas locales relevantes:

- `C:\Users\user\AppData\Local\Temp\opencode\rme-clear-1.png` — empty state + trim.
- `C:\Users\user\AppData\Local\Temp\opencode\rme-clear-2.png` — 2 Draw actions, current `Now`.
- `C:\Users\user\AppData\Local\Temp\opencode\rme-clear-3.png` — Clear History revertido + historial vacío.
- `C:\Users\user\AppData\Local\Temp\opencode\rme-jump-2.png` — jump a Session start, `Step 0 of 4`.
- `C:\Users\user\AppData\Local\Temp\opencode\rme-jump-3.png` — cambio de editor/pestaña.

---

## 8. Checklist de cierre

- [x] Todos los `WD-###` aplicables tienen estado.
- [x] Cada `FAIL` tiene archivo/área y fix mínimo.
- [x] Cada `PASS` tiene evidencia.
- [x] Los `NOT RUN` están justificados.
- [x] El veredicto coincide con los blockers.
- [x] Las reglas waiveadas están registradas (ninguna).
