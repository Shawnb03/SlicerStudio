# SlicerStudio feature comparison and gap list

This document compares SlicerStudio with the three reference products requested by the owner:
**PrusaSlicer**, **Simplify3D 6.0** and **OrcaSlicer**. It gives a status for **every feature
requested in the work order** (sections 2-6) and for the wider reference feature set
(sections 7-9), and it records the limits and the test coverage.

Status values:

- **Done** — implemented and covered by the automated checks and/or the GUI self-test.
- **Partial** — implemented in a reduced form; the limitation is stated.
- **Missing** — not implemented.
- **Unverified** — code and scripts exist, but the target environment (Windows 11 / real
  printer / interactive desktop) was not available to run them. Verified on Linux only
  where stated.

Evidence of the last run on Linux (C++20, g++ 13.3, CMake/Ninja, Qt 6):

- Core checks: **244 checks, 0 failures** (`./build-cpp/SlicerStudioCoreTests`).
- GUI self-test (offscreen Qt platform, OpenGL 2.0 offscreen render on Mesa llvmpipe): **21 checks, RESULT: PASS**.
- Build: `cmake --build build-cpp` succeeds with the Qt 6 GUI (Core, Gui, Widgets, OpenGL, OpenGLWidgets).

## 1. Foundation decision and the OrcaSlicer attempt

SlicerStudio is a new implementation in **C++20**, not a fork:

- `src/core` (static library `slicerstudio_core`) — slicing engine with no UI dependency
  (Clipper2 2.0.1 for 2D offsets/booleans/triangulation, miniz + TinyXML-2 for 3MF,
  nlohmann/json for projects and profiles, cpp-httplib for the Duet API). Contains
  `WorkSession`, the session layer (models, processes, plates, modifiers, paint,
  snapshot/restore, multi-model slice merge, G-code, project save/open), so the GUI stays
  thin and testable.
- `src/app` — **Qt 6 Widgets** desktop window laid out like Simplify3D. The 3D viewport is
  a custom **OpenGL 2.0** engine (GLSL 1.20 shaders, VBOs, `QOpenGLWidget` on a display,
  offscreen FBO render through Qt/EGL for `--self-test` and `--screenshot`).
- `tests/core_tests` — console test program (244 checks).

**OrcaSlicer engine attempt (area 4).** The real engine was tried concretely: shallow clone of
`SoftFever/OrcaSlicer` (commit `fdafbc2e`, 2026-12-20), read `README.md` / `build_linux.sh` /
`CMakeLists.txt`, and ran CMake configure. It failed at `find_package(DBus REQUIRED)`
(`Could NOT find DBus`), then at `find_package(Boost 1.83.0 REQUIRED ...)`; the container has
no root/sudo (`apt-get` and `sudo` are blocked by `no_new_privileges`), none of the required
development packages are installed (DBus, Boost, Eigen3, TBB, OpenSSL, CURL, Expat, libpng,
OpenGL, GLFW, cereal, NLopt, wxWidgets/GTK3, Python 3.12.13), and 4 cores / 7 GB RAM / 8 GB
free disk cannot build the C++ superbuild. Exact commands, output, dependency list and what a
real Orca engine would add: **[docs/orca-engine-notes.md](orca-engine-notes.md)**. No
OrcaSlicer code was copied. SlicerStudio keeps its own C++ engine; the engine is not faked
and the work did not stall on it.

## 2. Area 1 — slicing depth

| Requested feature | SlicerStudio implementation | Status | Limits / notes |
| --- | --- | --- | --- |
| Modifier meshes for settings | Mesh or Models context menu > Add Settings Modifier...; STL/OBJ/3MF volume, position relative to the model | **Partial** | Splits each layer's outline into zones inside/outside the modifier footprint and prints the inside zone with the overridden settings (e.g. `infillDensity = 100` solid insert). Not a full re-slice: layer height inside a modifier is not changed; meshes in one project are re-loaded for slicing. |
| Per-object modifiers | 62 per-object override keys (`Object Settings...`); stored per model and saved in projects | **Done** | Covers layer heights (incl. layer spacing), perimeters, infill, supports, speeds, seam, ironing, fuzzy skin, scarf, gap fill, walls, interface. |
| Add support (paint) | Tools > Add Support (Paint), right toolbar Add Support button; click/drag on the model surface | **Done** | Brush dabs add a support column from the bed up to the painted surface height (with the support Z gap). Works with all support types and with automatic supports off. The column is clipped to stay outside the model. |
| Remove support (paint) | Tools > Remove Support (Paint), right toolbar Remove Support button | **Done** | Brush dabs subtract support area (circles) on all layers where supports would print. Overrides generated support; does not block supports of other models. |
| Support blocker / enforcer volumes | Add Support Blocker Volume / Add Support Enforcer Volume | **Done (approximation)** | XY footprint of the volume for all layers (blocker) or bed-to-overhang column (enforcer). |
| Seam position: nearest | `seamPosition = Nearest` (default) | **Done** | Starts the outer wall loop at the point nearest to the previous layer's seam. |
| Seam position: aligned | `seamPosition = Aligned` | **Done** | Uses the same angle/position logic across layers (same starting vertex rule for all layers). |
| Seam position: rear | `seamPosition = Rear` | **Done** | Picks the loop point with the largest +Y (back of the bed). |
| Seam position: random | `seamPosition = Random` | **Done** | Picks a pseudo-random loop point per layer. |
| Paint-on seam | Tools > Paint Seam; click on the model | **Done (approximation)** | Painted points are projected to the nearest outer wall vertex per layer (within a radius); painted points override `seamPosition`. Tools > Clear Paint removes all paint of the model. |
| Ironing | `ironingEnabled`, `ironingSpeed`, `ironingFlow` (Quality tab) | **Done (approximation)** | One extra pass over top solid regions at low flow; tagged `Ironing` (legend, G-code `;TYPE:Ironing`). No ironing pattern choice, no inset. |
| Fuzzy skin | `fuzzySkin`, `fuzzySkinThickness`, `fuzzySkinPointDist` | **Done (approximation)** | Outer wall polyline points are moved in/out along the local normal with a deterministic pseudo-random offset, resampled at the point distance. |
| Scarf joints | `scarfJoint`, `scarfJointLength` | **Done (approximation)** | Tapered extrusion flow over the last `scarfJointLength` mm before the outer seam. No vertical Z ramp; only the flow is tapered. |
| Gap fill | `gapFill` (Quality tab) | **Done (approximation)** | Fills thin slivers left between solid infill lines and the region boundary with single-width lines; tagged `GapFill`. Does not fill every gap between perimeters. |
| Variable-width walls | `variableWidthWalls` (Quality tab) | **Done (approximation)** | Where the fixed-width perimeters stop leaving a thin remainder, adds one extra thin loop with the measured width; tagged as outer/inner wall with reduced flow. Not Arachne. |
| Support interface layers / support roofs | `supportInterfaceLayers`, `supportInterfaceDensity` (Support tab) | **Done (heuristic)** | The top N support layers of each support area whose footprint shrinks compared to the layer above are printed at interface density and tagged `SupportInterface` (legend + `;TYPE:SupportInterface`). |
| Infill: gyroid | `infillPattern = Gyroid` | **Partial** | Wavy lines per layer (phase shifts between layers). Not a true 3D gyroid surface. |
| Infill: cubic | `infillPattern = Cubic` | **Partial** | One line direction per layer, alternating 90 degrees between layers. Not true 3D cube infill. |
| Infill: 3D honeycomb | `infillPattern = 3D honeycomb` | **Partial** | Zigzag line pattern per layer with alternating direction. Not a true 3D honeycomb. |
| Infill: lightning | `infillPattern = Lightning` | **Partial** | Very sparse single lines per layer. Not a connected, branched lightning tree. |
| Infill: adaptive cubic | `infillPattern = Adaptive cubic` | **Partial** | Cubic pattern plus a denser border band (3 mm) along the walls. Cell density does not adapt to the local area. |
| Infill: earlier four patterns | Rectilinear, Grid, Triangles, Concentric | **Done** | Unchanged from the previous round. |
| Support type: tree organic | `supportType = Tree organic` (starter process "Strong Tree Supports" uses it) | **Done (approximation)** | Contact tips, downward growth at the branch angle, lean to nearby branches, merge with growing radius, pushed out of the grown model outline. |
| Support type: tree slim | `supportType = Tree slim` | **Done (approximation)** | Tree organic with thinner radius caps on tip and branch and 1.2x lean. Not Orca's Slim tree. |
| Support type: grid | `supportType = Grid` | **Done** | Overhang footprint minus grown model outline, outline + sparse hatch. |
| Support type: snug | `supportType = Snug` | **Done (approximation)** | Solid columns with XY gap x0.4. |
| Overhang heatmap | View > Overhang Heatmap (Prepare mode); `--heatmap` for screenshots | **Done** | Faces flatter than the support threshold are shaded orange to red (redder = flatter). No local-minima markers, no click-to-add support. |
| Multi-plate projects | Plate bar (`<` `>` `+` `-`), Models > Move to Next Plate, `Slice` slices the active plate; saved in project files | **Done** | Each plate has its own arrange/slice; the bed is shared. No object sets or clone instances. |
| Mesh repair for holes | Mesh > Repair Mesh, or *Repair mesh on import*; `--repair` | **Done** | Boundary loops are offset outward/inward and triangulated with Clipper2 to cap holes; drops degenerate triangles; welds at 0.001 mm. |
| Mesh repair for flipped normals | Same | **Done** | BFS winding consistency per connected shell, then flips shells with negative signed volume. |
| Duet RRF 3 as the default G-code flavour | `gcodeFlavor = 0` (default), header `; g-code flavour: Duet RRF 3`, fan `M106 P0 S0.00..1.00` | **Done** | Printer defaults unchanged: Duet 3 6HC SBC, 0.4 mm nozzle, 370 x 250 x 270 mm. |
| Marlin 2 flavour | `gcodeFlavor = 1` | **Done** | Fan `M106 S0..255`. |
| Klipper flavour | `gcodeFlavor = 2` | **Done (base)** | Fan `M106 S0..255`; no pressure advance or input shaping commands. |
| Smoothieware flavour | `gcodeFlavor = 3` | **Done (base)** | Fan `M106 S0.00..1.00`. |
| Repetier flavour | `gcodeFlavor = 4` | **Done (base)** | Fan `M106 S0..255`. |
| OctoPrint flavour | `gcodeFlavor = 5` | **Done (base)** | Fan `M106 S0..255`; no OctoPrint thumbnail or upload. |

## 3. Area 2 — fixed limits

| Limit that was reported | Fix | Status |
| --- | --- | --- |
| `layerHeight` inside a Z-range variable setting must change the layer spacing | `Slicer.ComputeLayers` now walks Z using the **effective** `firstLayerHeight`/`layerHeight` at each Z: base settings overlaid by Z-range overrides (and a Settings modifier volume at the model centre). A `layerHeight` override inside `[zMin, zMax]` changes the real layer grid, layer count and layer-height comments. Covered by `TestZRangeLayerHeight` (more layers, spacing inside the band equals the override, spacing outside unchanged). | **Done** |
| Arrange must do real nesting instead of a simple grid | `Arranger.Arrange` is a shelf nester that tries rotations 0/90/180/270 degrees for every model, sorts by footprint and picks the rotation that fits; `Center and Arrange` (`Ctrl+R`) uses it for the active plate with a 5 mm gap. Covered by `TestArrangeAndPlates` (overlapping bounding boxes check, rotation used, all models inside the bed, multi-plate move/add/remove). | **Done** |

Limits of the nesting: rotation is about Z only (no 3D rotation, no stacking, no
irregular-shape nesting). Models that cannot be placed stay on the bed with a status message.

## 4. Area 3 — GUI

| Requested feature | Implementation | Status | Notes |
| --- | --- | --- | --- |
| Undo / redo | `Edit > Undo` / `Redo`; deep `SessionSnapshot` stack (60 levels); `PushUndo` on every mutating action and on drag start | **Done (logic verified offscreen)** | Self-test drives `MarkUndoPoint`, `Undo`, `Redo` through the window API and checks the restored position. Snapshots cover objects (mesh, transform, overrides, plate, modifiers, paint), processes/settings, active indices and plate state. Undo does not cover camera view, selection or file dialogs. |
| Keyboard shortcuts | `Ctrl+Z`, `Ctrl+Y`, `Ctrl+Shift+Z` plus the existing set (see README section 4) | **Done (logic verified offscreen)** | Key handling compiled; real key presses on Windows were not exercised. |
| Printer and filament settings editor | Tools > Printer & Filament Settings... (`PrinterProfileWindow.cs`): profile name, printer name, bed X/Y/Z, nozzle, G-code flavour (6), filament name, diameter, density, nozzle temp/first layer, bed temp/first layer | **Done (data path verified)** | Dialog layout is compiled; it is not self-tested because it needs an owner window. Its data path is covered by the profile checks. |
| Save and load profiles | **Save Profile** writes JSON via `ProfileStore.Save` to `%APPDATA%\SlicerStudio\profiles`; **Load** combobox lists `ProfileStore.LoadAll`; OK applies via `WorkSession.ApplyPrinterProfile`; `--profile <file.json>` on the CLI | **Done** | Self-test saves and reloads a profile (name, nozzle, bed size). Core checks cover `PrinterProfile`, `ProfileStore`, `ApplyTo`. |
| View comparing the three reference layouts | View > Compare Reference Layouts... (`Layouts.cs`): four schematic columns simplify3D 6.0 / PrusaSlicer / OrcaSlicer / SlicerStudio with panel boxes, feature bullets and a "SlicerStudio" mapping box per column | **Done** | Self-test renders the window offscreen to `selftest-layouts.png`; screenshot in `docs/images/screenshot-layouts.png`. |
| Modifier, repair, paint, heatmap, plates, profile, layout hooks in the menus | Mesh, Tools and Models context menus; plate bar in the left panel; `_viewport.SetObjects` re-pointed after project load/undo/plate change (stale-list bug fixed) | **Done** | New `Viewport` paint tools and heatmap are drawn by the software renderer; a paint stroke or move drag creates one undo step. |

## 5. Area 4 — OrcaSlicer engine

| Item | Result | Status |
| --- | --- | --- |
| Shallow clone of OrcaSlicer | Done (`git clone --depth 1 --filter=blob:none`, commit `fdafbc2e`, then full checkout, 593 MB in `/tmp`) | **Done** |
| Read the build docs | `README.md` points to the wiki; read `build_linux.sh`, `CMakeLists.txt`, `version.inc.cmake` | **Done** |
| Try to configure | `cmake -S . -B /tmp/orca-build -G Ninja ...` fails: first `find_package(DBus REQUIRED)` (`Could NOT find DBus`), then `find_package(Boost 1.83.0 REQUIRED ...)`; `apt-get`/`sudo` blocked (`no_new_privileges`), dev packages missing, resources too small | **Blocked** |
| Write the exact blocker and missing dependencies in `docs/orca-engine-notes.md` | [docs/orca-engine-notes.md](orca-engine-notes.md): commands, output, missing package list, resource limits, integration cost, what would unblock it | **Done** |
| Say in README what a real Orca engine would add | README section 1 and `orca-engine-notes.md` section 3 | **Done** |
| Do not fake it, do not stall other work | No Orca code used; work continued on all other areas | **Done** |

## 6. Area 5 — Windows build

| Requested item | State | Status |
| --- | --- | --- |
| Build script robust without a Windows machine | `scripts/build-windows.ps1`: checks `cmake`, `ninja`, `cl` and Qt 6 (`-QtDir` / `QT_ROOT_DIR` / default `C:\Qt\...`), prints install hints on failure, configures and builds Release with CMake + Ninja, runs `SlicerStudioCoreTests.exe`, copies `SlicerStudio.exe` to `dist\SlicerStudio-win64-portable`, deploys with `windeployqt`, checks PE header x64/PE32+, runs `--slice` smoke test and GUI `--self-test`, optional zip + Inno Setup | **Unverified** (not run on Windows; reviewed and kept to PowerShell 5.1 syntax) |
| GitHub workflow robust | `.github/workflows/windows.yml`: sets up MSVC x64 and Qt 6 (`jurplel/install-qt-action`), configures with CMake + Ninja, builds Release, core tests, `windeployqt` into the portable folder, PE check, smoke test, GUI self-test with `QT_OPENGL=software` that asserts `RESULT: PASS`, no `FAIL`, and all four PNGs, zip, installer, artifact upload incl. screenshots | **Unverified** (not run on GitHub) |
| Windows build toolchain | C++20 with CMake + Ninja + MSVC 2022 + Qt 6 (Core, Gui, Widgets, OpenGL, OpenGLWidgets); third-party libraries are vendored in `third_party/`. The previous .NET/Avalonia sources were replaced by the C++ port. | **Done (Linux verified; Windows unverified)** |
| Run the app self-test on the runner | Workflow step "GUI workflow self-test (offscreen mode)" runs `SlicerStudio.exe examples/table_overhang.stl --supports tree --z-contour auto --self-test build/smoke/selftest-report.txt` and checks the report and PNGs | **Unverified** (written; runner not run) |
| Clear notes for build problems | README section 2 + install hints in `scripts/build-windows.ps1` and the workflow for missing cmake, ninja, MSVC `cl` and Qt 6 (`QT_ROOT_DIR` / `-QtDir`) | **Done** |

## 7. Reference comparison — Simplify3D 6.0 layout and workflow

| Feature (Simplify3D 6.0 reference) | SlicerStudio | Status | Notes |
| --- | --- | --- | --- |
| Virtual build plate in the centre | 3D viewport with 10 mm grid, bed outline, axes, orbit/pan/zoom | Done | Software renderer (`Viewport.cs`), no GPU requirement. |
| Model list at upper left | Models panel: visibility checkbox, `[process]`, `*` overrides, `+N mod` | Done | Context menu includes modifiers, repair, move to plate. |
| Process list at lower left | Processes panel: starter profiles, Add / Duplicate / Remove / Edit / Z-Contour | Done | |
| Right-side toolbar | Import, Select, Move, Scale, Rotate, Mirror X, Cut, Place on Bed, Measure, Slice, Preview | Done | Scale/Rotate focus the numeric fields; no drag gizmos. |
| Model Settings panel | Position/Rotation/Scale, uniform lock, size, triangle count | Done | Exact width/depth/height via scale %; no direct mm size field. |
| Drag models on the bed | Move tool drag on bed (one undo step per drag) | Done | |
| Drop model to table (`Ctrl+T`) | Place on Bed | Done | |
| Place surface on bed (`Ctrl+L`) | — | Missing | No face picking. |
| Center and arrange (`Ctrl+R`) | Center and Arrange with shelf nesting and 0/90/180/270 rotation | Done (Z rotation only) | See area 2. |
| Mirror mesh | Mirror X/Y/Z | Done | |
| Cut | Axis-aligned plane, capped, both parts | Partial | No free-form plane, no connectors. |
| Measurement | Two-point distance, hits model or bed | Partial | No snapping or angle tools. |
| Per-process settings with tabs | 7 tabs, 69 settings | Done | Defaults match the owner's printer. |
| Per-model variable settings | 62 per-object override keys + Z-range variable settings | Done (subset) | No variable-settings wizard with a viewport slider. |
| Process assignment per model | Model list context menu, `[process]` | Done | Processes not colour-coded on the 3D models. |
| Preview: toolpaths by feature type | 12 legend types incl. Support interface, Gap fill, Ironing | Done | |
| Preview: layer and speed sliders | Layer slider, speed slider (moves per tick), Play/Pause | Done | |
| Machine simulation | — | Missing | |
| Support system: tree, fan, gusset, per-region | Tree organic, tree slim, grid, snug + paint + volumes | Partial | No fan/gusset, no support editing in the view (branches/contact points). |
| Overhang heatmap and local-minima analysis | Overhang heatmap | Partial | No local-minima markers or click-to-add support. |
| Network printing | — | Missing | |
| Up to 16 tools, multi-material | — | Missing | Single extruder. |
| `.gcode.3mf` export | — | Missing | Plain `.gcode`. |
| Import of Bambu/Orca/Prusa 3MF projects | Geometry only | Partial | Slicer settings in those projects are ignored. |
| Mesh reduction | — | Missing | |
| Keyboard shortcuts `Q/W/E/R` | Not used | Missing | See README shortcut table. |

## 8. Reference comparison — PrusaSlicer

| Feature | SlicerStudio | Status | Notes |
| --- | --- | --- | --- |
| STL / OBJ / 3MF import | Yes | Done | |
| Multiple models on one bed | Yes | Done | |
| Per-object settings | 42 keys | Done | |
| Height-range modifiers / layer-height ranges | Variable Settings by Z range; layer height in a band changes layer spacing | Done (subset) | No per-layer height editor. |
| Modifier meshes | Settings modifier, support blocker/enforcer volumes | Partial | Volume settings apply to layer zones inside the footprint; no re-slice. |
| Variable layer height with smooth transitions | Z-axis contouring (auto + manual profile), smoothing | Partial | No editor in the preview, per process not per model. |
| Support blockers / enforcers and paint-on supports | Both volumes and painting | Done (approximation) | Dabs/columns as described in area 1. |
| Seam painting / seam position settings | Nearest, Aligned, Rear, Random + paint seam | Done (approximation) | Seam nearest-vertex projection per layer. |
| Cut tool | Axis-aligned plane, capped | Partial | No free-form plane or connectors. |
| Measurement | Two points | Partial | |
| Text embossing | — | Missing | |
| Auto-arrange | Shelf nester with rotation | Done (Z rotation only) | |
| Multiple build plates | Yes | Done | |
| Organic supports | Tree organic / slim | Partial | Simplified branch growth and merging. |
| Scarf seams, fuzzy skin, ironing, gap fill, thin walls | All present | Partial | Reduced implementations; no Arachne. |
| Bridge settings, overhang speed | Bridge detection: straight outer-wall spans over air and the part of the layer above air print as bridge fill at the Bridge speed and Bridge flow (`bridgeSpeed`, `flowBridge`), tagged Bridge | Partial | Whole-loop overhangs and curved overhangs are not bridges; no separate overhang slowdown. |
| Multi-material painting / MMU / tool changer | — | Missing | |
| SLA/resin mode | — | Missing | |

## 9. Reference comparison — OrcaSlicer

| Feature | SlicerStudio | Status | Notes |
| --- | --- | --- | --- |
| Normal and tree supports (Organic, Tree Slim/Strong/Hybrid) | Grid, Snug, Tree organic, Tree slim | Partial | No Strong/Hybrid; no interface on tree branches. |
| Sparse infill patterns | 9 patterns | Partial | Rectilinear/Grid/Triangles/Concentric solid; Gyroid/Cubic/Honeycomb/Lightning/Adaptive approximate. |
| Seam settings, scarf seams | 4 seam modes + paint; scarf flow taper | Partial | No Z slope in scarf. |
| Precise walls / wall generator (Arachne/Classic) | Classic fixed perimeters + variable-width thin loop | Partial | Not Arachne. |
| Per-object settings and part modifiers | Overrides + modifier volumes | Partial | See area 1. |
| Per-feature overrides | Speeds per feature; temperatures per first/later layer | Partial | No per-feature temperature or flow. |
| Pressure/flow advance, input shaping, adaptive pressure advance | — | Missing | Plain relative extrusion G-code. |
| Calibration suite | — | Missing | |
| Sandwich mode, polyholes, bridge/overhang speed controls | — | Missing | |
| Multi-plate projects, clones | Plates | Partial | No instances/clones (Duplicate makes an independent copy). |
| Printer profiles and network printing | Printer/filament profiles (JSON, save/load); 6 G-code flavours | Partial | No preset library, no upload/remote print. |
| 3MF project import/export | Geometry import only | Partial | |
| Multi-extruder printers | — | Missing | |

## 10. Engine details: implemented and limits

| Area | Implemented | Limits / missing |
| --- | --- | --- |
| Language / platform | C++20, `src/core` static library (no UI), Qt 6 Widgets app (`src/app`), CMake + Ninja, vendored third-party libraries | Windows build and CI unverified for the C++ port. |
| Mesh handling | Triangle soup, watertight check, signed volume, ray casting, slicing at Z, plane cut with cap | |
| Mesh repair | Weld 0.001 mm, drop degenerate, BFS winding, flip negative-volume shells, fill holes with triangulated cap | Fails to fix self-intersections and non-manifold edges; holes must be closed boundary loops. |
| Layer grid | Per-Z effective first-layer height and layer height (Z ranges, Settings modifiers, per-object overrides), Z-contour auto/manual, smoothing, trim last layer, bed height clip | Different layer heights on different models in one job share one preview layer index. |
| Perimeters | Clipper2 inward offsets, outer first, seam via `RotateToSeam` (Nearest/Aligned/Rear/Random/painted), variable-width thin loop | No Arachne, no thin-wall gap closing between perimeters. |
| Top/bottom solid | Bottom: N solid layers. Top: exposed parts projected down N layers | Approximation; domes become mostly solid; no top-surface threshold. |
| Sparse infill | 9 patterns, 0-100 %, gap fill for solid lines | Approximations listed in area 1; no anchors to perimeters. |
| Supports | Grid, Snug, Tree organic, Tree slim; blocker/enforcer volumes; painted enforcers/blockers; interface roof layers | Interface detection by shrinking footprint; tree branches are concentric rings without sparse infill. |
| Ironing / fuzzy skin / scarf | See area 1 | See area 1. |
| Retraction | Travel threshold, length, Z hop, speed | No wipe, no firmware retraction. |
| Travel / ordering | Nearest-neighbour ordering of loops/lines per layer | No travel avoidance inside the model. |
| G-code | 6 flavours: Duet RRF 3 (default), Marlin 2, Klipper, Smoothieware, Repetier, OctoPrint: absolute XYZ, relative E (`M83`), `M104/M109/M140/M190`, `G28`, flavour fan command, `;LAYER:n`, `;TYPE:...` (incl. `;TYPE:SupportInterface`, `;TYPE:GapFill`, `;TYPE:Ironing`), end code | Only fan command and header comment differ; generic start/end; no board macros, thumbnails or upload. |
| Time estimate | Per-feature move time + retraction time + 0.25 s per layer | Excludes heating and acceleration. |
| Profiles | `PrinterProfile` (name, printer, bed, nozzle, flavour, filament name/diameter/density, temps), JSON save/load, `ProfileStore` | Single profile per save file; no inheritance chain. |
| Arranger | Shelf nester with 0/90/180/270 Z rotation, 5 mm gap | No 3D rotation or shape nesting. |
| Session layer | `WorkSession`: models, processes, plates, modifiers, paint, repair, arrange, profile apply, multi-model slice merge, G-code, project JSON with STL assets, Snapshot/Restore | No autosave, no recent-files list. |

## 11. GUI details

| Area | Implemented | Limits |
| --- | --- | --- |
| Framework | Qt 6 Widgets (dark style sheet), `SlicerStudio` executable, system UI font | Interactive desktop use not run; `QOpenGLWidget` path unverified on a display. |
| 3D viewport (OpenGL 2.0 engine) | OpenGL 2.0 with GLSL 1.20 shaders and VBO batches: per-vertex-colour lit meshes, 10 mm grid, bed outline, axes, selection box, orbit/pan/zoom, preset views, cached toolpath preview, heatmap, paint dabs, HUD overlay, cursor coordinates; `QOpenGLWidget` on a display, offscreen FBO render (Qt offscreen / EGL surfaceless) for `--screenshot` and `--self-test` | GL 2.0 feature set only (no VAO/texture arrays); very large meshes are slower than with modern GL. |
| Picking / tools | Select, Move drag, Measure, Paint Support Enforcer/Blocker, Paint Seam, `Esc` cancel | No drag handles for rotate/scale. |
| Settings editor | Auto-generated from 69 setting definitions (7 tabs), numeric editors with step/format, tooltips; override editor for 42 keys; Z-range list editor; Z-contour dialog; Cut dialog | No search box, no expert/simple filter, no per-setting reset. |
| New dialogs | Printer & Filament Settings (save/load profiles), layout comparison window (4 columns) | Layout view is schematic, not a live demo; its render is self-tested. Dialog clicks not self-tested. |
| Undo / redo | 60 snapshots, `Edit` menu, `Ctrl+Z`/`Ctrl+Y`/`Ctrl+Shift+Z`, status messages | Not for camera/selection. |
| Project files | JSON `.slicerstudio`: plate count/active plate/plate index, modifiers, support paint, seam paint; STL assets in `<project>_assets` | No autosave or recent-files list. |
| Command line | `--slice`, `--self-test`, `--screenshot`, `--preview`, `--preview-layer`, `--heatmap`, `--repair`, `--profile`, `--flavor` (6 values), `--pattern` (9 values), `--supports` (none/grid/snug/tree/slim), `--z-contour`, `--bed`, `--nozzle`, heights, infill | `--preview` needs a desktop session. |
| Icon / installer | `resources/slicerstudio.ico` set as `ApplicationIcon`, Inno Setup script 0.2.0 | Installer not built here. |

## 12. Test coverage

| Check | What it covers |
| --- | --- |
| `tests/core_tests/main.cpp` (244 checks, console program `SlicerStudioCoreTests`) | Everything from the previous 120 checks (STL/OBJ/3MF loaders, watertightness, volume, transforms/mirror, ray casting, plane cut cap, slicing and stitching, offset areas, cube slice, G-code markers, printer defaults, Duet vs Marlin fans, supports, Z contouring, 4 infill patterns, Z-range override, delta helpers, brim vs skirt, per-model overrides, session round trip) plus: 6 G-code flavours (header + fan commands), 9 infill patterns, 4 support types, support interface layers, seam nearest/aligned/rear/random and painted seam, ironing, fuzzy skin, scarf, gap fill, variable-width walls, modifier Settings zones, support blocker and enforcer volumes, painted support enforcers/blockers, mesh repair (hole fill, flipped normals), Z-range `layerHeight` layer spacing, arranger nesting and multi-plate projects, printer profiles, snapshot/restore. |
| `--slice` CLI smoke test | Headless slicing of `examples/table_overhang.stl` with tree supports and Z-contour; checks `;TYPE:Support`, perimeter, layer markers, start code. |
| `--self-test` GUI workflow (offscreen Qt platform, OpenGL 2.0 offscreen FBO render on Mesa llvmpipe) | 21 checks: load, slice, layer count, G-code export/content/markers/support moves, window PNG, save/reopen project, slice and export again, preview PNG, undo, redo, heatmap PNG, layout window PNG, profile save/load. Last result: `RESULT: PASS`. |
| `--screenshot` | Renders the real window offscreen (1500x950): prepare, heatmap, preview normal, preview tree, layout view. |
| CI extra check (unverified) | PE header of `SlicerStudio.exe`: `PE\0\0`, machine `0x8664`, magic `0x20B`; self-test report `RESULT: PASS`; four PNGs. |
| Not covered | Real Windows desktop interaction (mouse/keyboard with dialogs, paint strokes, drag), Windows publish/installer path, real printer output. |

## 13. Known limitations and what is still missing

1. **Not built with OrcaSlicer** (blocked, see `docs/orca-engine-notes.md`). The C++ engine is
   compact; all new geometry features are reduced implementations as listed in area 1.
2. **Supports** remain simpler than PrusaSlicer/OrcaSlicer organic supports; interface
   roofs use a footprint-shrink heuristic.
3. **Missing reference features:** Arachne walls, multi-extruder, prime tower, pressure
   advance / input shaping, calibration generators, place-on-face, per-layer variable-height
   editor in the preview, per-feature overrides, text embossing, free-form cut plane,
   connectors, network printing, machine simulation, fan/gusset supports, 16-tool support,
   `.gcode.3mf` export, mesh reduction, Orca/Bambu/Prusa profile import, multi-material
   painting, SLA mode, top-surface threshold, overhang slowdown (simple bridge over air is implemented).
4. **Different layer heights on different models in one job** share one preview layer index.
5. **Windows build and CI** are unverified until the first run on Windows/GitHub.
6. **Duet output** uses generic RRF 3 commands only; no macros, pressure advance or upload.
   `config.g` must already define axes, heaters and fan.
7. **Interactive GUI use** was not exercised with a real pointer or on Windows; only the
   offscreen self-test and screenshots.
