# SlicerStudio

SlicerStudio is a desktop 3D printing slicer for **Windows 11 (64-bit)**, written in **C#**
(.NET 10) with the **Avalonia** UI framework. It has the layout and workflow of Simplify3D 6.0
(model list top left, process list bottom left, right-side toolbar, model settings panel,
preview with layer and speed sliders) and adds:

- **Z-axis contouring** — layer heights that change with Z (automatic from the model slope, or
  a manual `(Z, layer height)` profile, with smoothing).
- **Tree supports** — organic support branches (tree organic and tree slim), next to grid
  and snug supports.

SlicerStudio is an independent implementation. It contains no code or assets from Simplify3D,
PrusaSlicer, OrcaSlicer or Bambu Studio. Licence: **AGPL-3.0-or-later** (see `LICENSE`,
`NOTICE.md`).

![Prepare mode](docs/images/screenshot-prepare.png)

![Overhang heatmap](docs/images/screenshot-heatmap.png)

![Preview with tree supports](docs/images/screenshot-preview-tree-supports.png)

![Layout comparison view](docs/images/screenshot-layouts.png)

---

## 1. Status at a glance

| Item | Status | Notes |
| --- | --- | --- |
| Slicing engine (`SlicerStudio.Core`) | **Done** | C#, no UI dependency. **244 automated checks pass** on Linux (.NET SDK 10). |
| GUI (`SlicerStudio.App`) | **Done (subset)** | Avalonia 11 window. GUI self-test passes on Linux in offscreen render mode: **21 checks, RESULT: PASS**. |
| Windows 11 x64 exe, portable zip, installer | **Unverified** | Build script, CI workflow and Inno Setup script exist and were hardened. They were not run on Windows yet. |
| Print on a real printer | **Unverified** | Defaults are set for the owner's printer: Duet 3 6HC in SBC mode, 0.4 mm nozzle, bed 370 x 250 x 270 mm, G-code flavour Duet RRF 3. No real printer was available. |
| Real OrcaSlicer engine | **Not usable here** | Clone, build docs and CMake configure were tried concretely. Blockers and missing packages: [docs/orca-engine-notes.md](docs/orca-engine-notes.md). SlicerStudio uses its own C# engine. |
| Feature coverage vs. PrusaSlicer / Simplify3D 6.0 / OrcaSlicer | **Partial** | Honest list: [docs/feature-comparison.md](docs/feature-comparison.md). |

**What a real Orca engine would add** (short version; details in
[docs/orca-engine-notes.md](docs/orca-engine-notes.md)): the Arachne variable-width wall
generator, mature gap fill and thin-wall handling, more robust polygon and mesh handling,
real organic supports with interface layers, the full infill library, multi-extruder support,
pressure advance / input shaping, calibration generators, profile libraries and faster
multi-threaded slicing. SlicerStudio implements reduced versions of several of these in C#;
see `docs/feature-comparison.md`.

---

## 2. Requirements

**To run the published app (Windows 11 x64):** nothing else. The win-x64 build is
self-contained and includes the .NET runtime.

**To build from source:**

- Windows 11 x64, or Linux/macOS for development
- [.NET SDK 10](https://dotnet.microsoft.com/download/dotnet/10.0) (`winget install Microsoft.DotNet.SDK.10`)
- Internet access for the first NuGet restore (Avalonia 11.3.24, Clipper2 2.0.0)
- Optional: [Inno Setup 6](https://jrsoftware.org/isdl.php) for the installer
- No Visual Studio, C++ compiler, Qt or CMake is needed.

`global.json` asks for SDK `10.0.100` with `rollForward: latestFeature`, so any 10.0.x SDK
works and older SDKs are rejected with a clear message.

### .NET SDK install problems (quick fixes)

| Message / symptom | Cause | Fix |
| --- | --- | --- |
| `dotnet : The term 'dotnet' is not recognized` | SDK missing, or PATH not updated in the open terminal | Install the **x64** SDK 10 (`winget install Microsoft.DotNet.SDK.10`), then open a **new** terminal. |
| `dotnet --list-sdks` shows 8.x / 9.x only | An older SDK is installed | Install SDK 10. If `setup-dotnet` failed in CI, run the official script: `iwr https://dot.net/v1/dotnet-install.ps1 -OutFile dotnet-install.ps1; ./dotnet-install.ps1 -Channel 10.0 -Architecture x64`. |
| `NETSDK1045: The current .NET SDK does not support targeting .NET 10.0` | The active SDK is older than 10 | Same as above. Check which SDK wins: `dotnet --list-sdks` and `dotnet --version`. |
| `global.json` error: "A compatible .NET SDK was not found" | Only an older SDK, or a 10.x preview with `allowPrerelease: false` | Install a non-preview 10.0.x SDK. Do not lower `global.json`. |
| `dotnet` works in one shell but not another | x86 (32-bit) SDK installed when x64 is needed, or two installs in `PATH` | Run `where.exe dotnet`; install the x64 SDK from the link above. |
| Restore fails on NuGet (`NU1301`, `NU1101`, proxy errors) | No network, proxy, or a stale cache | Check network/proxy, then `dotnet nuget locals all --clear` and retry. The build needs only NuGet.org. |
| Build fails on Windows with a long-path error | Path longer than 260 characters | Enable long paths (`git config --system core.longpaths true`) or clone into a short folder such as `C:\\src\\SlicerStudio`. |
| Antivirus or SmartScreen blocks the first run | Unsigned local build | Allow it, or use `dotnet run --project src/SlicerStudio.App -c Release` instead. |
| Linux/macOS: `cannot find libSkiaSharp` or missing fonts in `--self-test` | Native Skia dependencies not present | Install the .NET 10 SDK; for offscreen tests make sure `libfontconfig1` and a font package are installed. |

---

## 3. Build and run

### Windows (PowerShell)

```powershell
# 1. Build, test, publish a self-contained win-x64 folder
.\scripts\build-windows.ps1

# 2. Same, plus dist\SlicerStudio-0.2.0-win64-portable.zip and the installer
.\scripts\build-windows.ps1 -Package

# Run the published app
.\dist\SlicerStudio-win64-portable\SlicerStudio.exe
```

The script checks for .NET SDK 10 (with install hints, see the table above), restores and
builds `SlicerStudio.sln` in Release, runs the core checks, publishes `SlicerStudio.exe`
(win-x64, self-contained), checks the PE header for x64, runs the `--slice` smoke test and
the GUI `--self-test`, and with `-Package` zips the portable folder and compiles
`installer\SlicerStudio.iss` (if Inno Setup 6 is found).

### Manual commands (Windows, Linux or macOS)

```bash
dotnet build SlicerStudio.sln -c Release
dotnet run --project tests/SlicerStudio.Core.Tests -c Release      # core checks: "244 checks, 0 failures"
dotnet run --project src/SlicerStudio.App -c Release               # start the GUI

# Publish for Windows 11 x64 (works from any OS with the .NET SDK)
dotnet publish src/SlicerStudio.App/SlicerStudio.App.csproj -c Release -r win-x64 --self-contained true -o dist/SlicerStudio-win64-portable
```

### GitHub Actions

`.github/workflows/windows.yml` runs on `windows-latest`:
setup .NET 10 (x64), show `dotnet --info`, **check that a 10.x SDK is active** (fails with
explicit install hints otherwise), cache NuGet, restore, build, core checks, self-contained
win-x64 publish, PE header check (`PE\0\0`, machine `0x8664`, magic `0x20B`), headless
`--slice` smoke test, GUI `--self-test` (must print `RESULT: PASS`, no `FAIL` line, and write
all four PNGs), portable zip, Inno Setup installer (installed with Chocolatey if missing; skipped with a
warning if it cannot be installed), and upload of the artifact **`SlicerStudio-windows-x64`**.
That artifact holds `SlicerStudio-0.2.0-win64-portable.zip` (self-contained win-x64 app:
unzip and run `SlicerStudio.exe`), the installer `SlicerStudio-0.2.0-win64-setup.exe` when it
was built, the smoke G-code, the self-test report and the four self-test PNGs. The workflow
needs only the .NET SDK 10; there is no Qt, Python or C++ step.

**Not yet run on Windows.** The workflow YAML was parsed with PyYAML and the step list was
reviewed only.

---

## 4. Using SlicerStudio

### Prepare mode

- **Import** (`Ctrl+I`) or drop files: binary/ASCII STL, OBJ, 3MF (geometry). With the
  setting *Repair mesh on import* the mesh is welded, flipped normals are fixed and holes
  are filled on load.
- **Models** list (top left): visibility checkbox, `[process]` assignment, `*` = per-object
  overrides, `+N mod` = modifier volumes. Right-click for Assign Process, Object Settings,
  Cut, Repair Mesh, Add Settings Modifier, Add Support Blocker Volume, Add Support Enforcer
  Volume, Remove Modifiers, Move to Next Plate, Duplicate, Delete.
- **Plate bar** (below the Models list): `<` `>` switch the active plate, `+` adds a plate,
  `-` removes the last plate. New models go to the active plate. Each plate is arranged and
  sliced separately (`Slice` slices the active plate).
- **Processes** list (bottom left): starter profiles *Balanced 0.20 mm*, *Fine Detail
  0.12 mm*, *Strong Tree Supports 0.24 mm*. Add / Duplicate / Remove / Edit Settings /
  Z-Contour.
- **Right toolbar**: Import, Select, Move, Scale, Rotate, Mirror X, Cut, Place on Bed,
  Measure, Slice, Preview.
- **Model Settings panel**: Position/Rotation/Scale X/Y/Z, lock aspect ratio, exact bounding
  size and triangle count, Place on Bed, Center on Bed, Reset Transform, Cut, Mirror X/Y/Z,
  Measure, Object Settings.
- **Viewport**: left-drag orbits, middle-drag or Shift+drag pans, wheel zooms, click
  selects, Move tool drags the model on the bed, Home resets the view. Columns of the bed
  grid are 10 mm; the bed outline and X/Y/Z axes are drawn.

### New slicing features (Tools, Mesh and View menus)

| Feature | Where | Notes |
| --- | --- | --- |
| Overhang heatmap | View > Overhang Heatmap (or `--heatmap` with `--screenshot`) | Faces flatter than the overhang angle turn orange/red (redder = flatter). |
| Paint support enforcer / blocker | Tools > Paint Support Enforcer / Blocker, then click or drag on the model | Enforcer: an extra support column under the stroke. Blocker: removes supports under the stroke. `Esc` stops. |
| Paint seam | Tools > Paint Seam, then click on the model | Outer wall seams move to the painted points. Tools > Clear Paint removes all paint of the selected model. |
| Settings modifier | Mesh or Models context menu > Add Settings Modifier... | Pick an STL/OBJ/3MF volume. Its position is relative to the model. Settings checked in the editor apply only inside that volume (e.g. `infillDensity = 100` for a solid insert). |
| Support blocker / enforcer volume | Mesh or Models context menu | Same idea, using a mesh volume as footprint. Remove with Remove Modifiers. |
| Repair mesh | Mesh menu / context menu > Repair Mesh, or *Repair mesh on import* | Welds close vertices (0.001 mm), drops degenerate triangles, makes winding consistent, flips negative-volume parts, fills holes with a triangulated cap. |
| Seam control | Quality tab: Seam position (Nearest, Aligned, Rear, Random) | Painted seam points override the setting. |
| Ironing, fuzzy skin, scarf joints, gap fill, variable-width walls | Quality tab | Reduced but real implementations; see limits in `docs/feature-comparison.md`. |
| Support interface layers / roof | Support tab: interface layers and density | Top N support layers that shrink relative to the layer above are printed denser. |
| Support types | Support tab: Grid, Snug, Tree organic, Tree slim | Snug = solid columns with small XY gap; tree slim = thinner tips/branches and more lean. |
| Infill patterns | Infill tab: Rectilinear, Grid, Triangles, Concentric, Gyroid, Cubic, 3D honeycomb, Lightning, Adaptive cubic | Approximations for the newer patterns; see `docs/feature-comparison.md`. |
| Multi-plate projects | Plate bar, Models > Move to Next Plate | Saved in the project file with each model's plate. |
| Overhang heatmap, plates, paint, modifiers | all saved in `.slicerstudio` projects | Modifier meshes are stored as STL in `<project>_assets`. |

### Slice and Preview

- **Slice** (`F6`) slices the active plate's visible models with their own effective settings
  (per-object overrides, Z ranges, modifiers, paint) and makes a toolpath preview.
  **Preview** (`F5`) switches between Prepare and Preview.
- Preview panel: **Play/Pause**, **Layer** slider, **Speed** slider (moves per tick), **Show
  model** checkbox, statistics (time, filament, layers, moves) and 12 legend types: Travel,
  Skirt, Brim, Outer wall, Inner wall, Solid, Infill, Bridge, Support, Support iface, Gap
  fill, Ironing.

### Settings

Process Settings has 7 tabs and **69 settings**: Printer, Quality, Infill, Support, Speed,
Temperature, Retraction. See `src/SlicerStudio.Core/Settings.cs` for key names, ranges and
defaults.

**Printer defaults** (Printer tab): bed 370 x 250 x 270 mm, nozzle 0.4 mm, filament 1.75 mm,
G-code flavour **Duet RRF 3** (RepRapFirmware 3 on the Duet 3 6HC in SBC mode). Other
flavours: **Marlin 2, Klipper, Smoothieware, Repetier, OctoPrint**. The flavour changes the
fan command (`M106 P0 S0..1.0` for Duet RRF 3, `M106 S0..255` for Marlin/Klipper/Repetier/
OctoPrint, `M106 S0..1.0` for Smoothieware) and the header comment. All other commands
(`G21`, `G90`, `M83`, `G28`, `M104/M109`, `M140/M190`, `G92 E0`, `M107`, `M84`) are the same
in all flavours. SlicerStudio does not upload files to the Duet; use Duet Web Control or your
SBC print host.

- **Printer & Filament Settings** (Tools menu): edit profile name, printer name, bed X/Y/Z,
  nozzle, G-code flavour, filament name, diameter, density, nozzle and bed temperatures.
  **Save Profile** writes JSON to `%APPDATA%\\SlicerStudio\\profiles` (on Linux/macOS:
  `~/.config/SlicerStudio/profiles` or the home folder), **Load** lists and applies saved
  profiles, **OK** applies the profile to the active process. The built-in default profile
  *Duet 3 6HC - 0.4 PLA* is created on first open.
- **Per-process**: layer heights, perimeters, top/bottom layers, infill, speeds,
  temperatures, retraction, skirt/brim, supports, bed size, filament, seam position,
  ironing, fuzzy skin, scarf joints, gap fill, variable-width walls, support interface.
- **Z-Contour dialog** (process): automatic mode or manual `(Z, layer height)` profile.
- **Object Settings** (per model): override any of **42 keys** for that model only.
- **Variable Settings** tab (process): override keys inside a Z range `[zMin, zMax]`. A
  `layerHeight` override inside a Z range now **changes the layer spacing** in that band
  (the layer grid is computed from the per-Z effective settings). This also works for
  per-object overrides and Settings modifiers.

### Undo / redo and keyboard shortcuts

`Edit > Undo` / `Redo` keep up to 60 deep snapshots of the session: models and transforms,
processes and settings, overrides, Z ranges, plates, modifiers, paint strokes. The
following actions create an undo point: import, delete, duplicate, transform edits, move
drag (on release), place/centre/arrange, mirror, reset, cut, repair, per-object settings,
process add/duplicate/remove/edit, Z-contour edit, modifier add/remove, paint strokes,
plate add/remove/move, printer profile apply.

| Keys | Action |
| --- | --- |
| `Ctrl+Z` | Undo |
| `Ctrl+Y` / `Ctrl+Shift+Z` | Redo |
| `Ctrl+N` / `Ctrl+O` / `Ctrl+S` / `Ctrl+Shift+S` | New / Open / Save / Save As project |
| `Ctrl+I` | Import model |
| `Ctrl+E` | Export G-code |
| `Ctrl+D` | Duplicate model |
| `Ctrl+T` | Place on bed |
| `Ctrl+R` | Center and arrange (nesting) |
| `Ctrl+K` | Cut |
| `Ctrl+M` | Measure |
| `Ctrl+P` / `Ctrl+Shift+P` | Object settings / Process settings |
| `F6` / `F5` | Slice / toggle Preview |
| `Home` | Reset view |
| `Delete` | Delete model |
| `Esc` | Cancel the active viewport tool |

### Arrange (nesting)

`Center and Arrange` (`Ctrl+R`) first places all visible models of the active plate on the
bed. One model is centred. Two or more models use `Arranger.cs`: a shelf nester that tries
four Z rotations (0/90/180/270 degrees) for each model, picks the best packing order (largest
footprint first, with a pass for the rotation that fits best), keeps a gap of 5 mm and
reports how many models were placed; models that do not fit stay on the bed with a warning
in the status bar.

### Files

- G-code export: plain `.gcode`, flavour-specific fan command and header; absolute XYZ,
  relative E (`M83`), `M104/M109/M140/M190`, `G28`, `;LAYER:n` and `;TYPE:...` markers,
  start/end sequences.
- Project files: JSON `.slicerstudio` with objects, transforms, processes, overrides,
  Z-range variable settings, plate count and active plate, modifier volumes, support paint
  and seam paint; modified meshes and modifier meshes are stored as STL in
  `<project>_assets`.

---

## 5. Command line

```
SlicerStudio.exe [model.stl|obj|3mf] [options]

  --slice                       Slice without a window and write G-code (use -o for the file)
  -o, --output <file>           G-code output file for --slice
  --layer-height <mm>           Layer height (first layer = max(layer height, 0.2) unless given)
  --first-layer-height <mm>     First layer height
  --infill <percent>            Infill density
  --pattern <name>              rectilinear | grid | triangles | concentric | gyroid | cubic | honeycomb | lightning | adaptive
  --supports <type>             none | grid | snug | tree (organic) | slim
  --z-contour <mode>            auto | manual | off
  --bed <WxDxH>                 Bed size in mm (default 370x250x270, Duet 3 6HC printer)
  --nozzle <mm>                 Nozzle diameter (default 0.4)
  --flavor <name>               duet (RRF 3, default) | marlin | klipper | smoothie | repetier | octoprint
  --profile <file.json>         Load a printer/filament profile
  --repair                      Repair the mesh (weld, fix normals, fill holes) before slicing
  --heatmap                     With --screenshot: show the overhang heatmap in Prepare mode
  --preview                     Open the window directly in preview mode
  --preview-layer <n>           Layer index to show in preview (default: top layer)
  --screenshot <file.png>       Save a window screenshot and exit (offscreen render)
  --self-test <report.txt>      Automated GUI workflow test (offscreen render)
  -h, --help / -v, --version    Help / version
```

Examples:

```bash
SlicerStudio --slice examples/table_overhang.stl -o table.gcode --supports tree --z-contour auto --infill 20
SlicerStudio --slice examples/table_overhang.stl -o table.gcode --pattern gyroid --supports snug --flavor klipper
SlicerStudio --slice broken.stl -o fixed.gcode --repair
SlicerStudio examples/table_overhang.stl --supports tree --z-contour auto --infill 20 --self-test build/smoke/selftest-report.txt
SlicerStudio examples/sphere.stl --screenshot docs/images/screenshot-prepare.png
SlicerStudio examples/sphere.stl --heatmap --screenshot docs/images/screenshot-heatmap.png
```

`--self-test` loads the model, slices with the options, checks layer count and G-code
markers (`;LAYER:0`, `;TYPE:`, `G28`, `M84`, `;TYPE:Support`), renders the window to PNG,
saves a project, reopens it, slices again, exports G-code again, opens the preview at layer
1, renders a second PNG, tests undo and redo through the window API, renders the overhang
heatmap, renders the layout comparison window, saves and reloads a printer profile, writes
`PASS/FAIL` lines plus `RESULT: PASS|FAIL`, and returns exit code 0 only on PASS.
`--self-test`, `--screenshot` and `--slice` do not need a display server or a window: the
first two use Avalonia's headless platform with a real Skia renderer.

Last verified output on Linux:

```
SlicerStudio 0.2.0 self-test
model: examples/table_overhang.stl
PASS  load model
PASS  slice (supports/z-contour options from command line)
  summary: layers=63 moves=15431 time=15m 51s filament_mm=1646.9 filament_g=4.91
PASS  layer count > 5 (63)
PASS  export G-code
PASS  G-code file has content (484152 bytes)
PASS  G-code has layer/type markers and start/end code
PASS  G-code contains support moves
PASS  window renders to PNG (267883 bytes)
PASS  save project
PASS  project file written
PASS  open project
PASS  slice after reopening project
PASS  export G-code after reopening project
PASS  second G-code file has content
PASS  preview renders to PNG (277909 bytes)
PASS  undo restores the previous state
PASS  redo re-applies the change
PASS  overhang heatmap renders to PNG (274458 bytes)
PASS  layout comparison window renders to PNG (213987 bytes)
PASS  printer profile saves
PASS  printer profile loads the saved values
RESULT: PASS
```

---

## 6. Project layout

```
SlicerStudio.sln
Directory.Build.props            shared version 0.2.0, authors, nullable
global.json                      selects .NET SDK 10.0.100 (rollForward latestFeature)
src/SlicerStudio.Core/           slicing engine (no UI, net10.0)
  Geometry.cs                    Vec2/Vec3, Aabb, Mat4 (incl. InvertAffine), math helpers
  Polygons.cs                    Path2/Paths2, Clipper2 offset/boolean/clip/stitch, simplify, OffsetOpen
  Mesh.cs                        Mesh, Triangle, RayMesh, transform, watertight, signed volume,
                                 SliceAtZ, plane Cut with watertight cap (Clipper2 triangulate)
  MeshIo.cs                      STL (binary/ASCII), OBJ, 3MF (ZIP + XML), STL write
  MeshRepair.cs                  weld, drop degenerate, winding BFS, flip negative parts, fill holes
  Settings.cs                    69 setting definitions, 12 feature types, 42 override keys,
                                 Settings, SettingsDelta, Process, starter processes, Z-range overrides
  Arranger.cs                    shelf nester with 0/90/180/270 rotation
  Supports.cs                    grid, snug, tree organic, tree slim; blocker/enforcer volumes;
                                 painted support regions; support interface roofs
  Slicer.cs                      layer grid from per-Z settings (Z ranges, modifiers), zone splitting,
                                 perimeters with seam control, variable-width thin loop, solid
                                 top/bottom, 9 infill patterns, gap fill, ironing, fuzzy skin,
                                 scarf flow, supports + interface, skirt/brim, retraction, ordering
  GCode.cs                       6 G-code flavours (Duet RRF 3 default, Marlin 2, Klipper,
                                 Smoothieware, Repetier, OctoPrint)
  Scene.cs                       Rgb, SceneObject (plate, modifiers, support/seam paint, clone)
  Profiles.cs                    PrinterProfile, ProfileStore (JSON, DefaultDirectory)
  WorkSession.cs                 session state: models, processes, multi-model slice merge,
                                 plates, modifiers, paint, repair, arrange, profile apply,
                                 G-code build/export, project JSON, Snapshot/Restore
src/SlicerStudio.App/            desktop app (net10.0, Avalonia 11.3.24, assembly SlicerStudio)
  Program.cs                     CLI parsing, headless slice, offscreen self-test/screenshot, GUI start
  App.cs                         application, dark theme resources, startup
  Icons.cs                       vector toolbar icons
  Viewport.cs                    custom control: software 3D renderer (bed, meshes, toolpaths),
                                 orbit/pan/zoom, picking, move tool, measure, selection box, HUD,
                                 overhang heatmap, paint tools (support enforcer/blocker, seam)
  SettingsView.cs                auto-generated settings tabs, override editor, override keys
  Dialogs.cs                     info/confirm, Override, Z-Range, Process Settings, Z-Profile Row,
                                 Z-Contour, Cut dialogs
  PrinterProfileWindow.cs        printer & filament settings editor with save/load profiles
  Layouts.cs                     layout comparison view (Simplify3D 6.0, PrusaSlicer, OrcaSlicer, SlicerStudio)
  MainWindow.cs                  menus, toolbars, dock panels, plate bar, preview panel, status bar,
                                 undo/redo, paint/modifier/repair actions, scriptable API for self-test
tests/SlicerStudio.Core.Tests/   console test program (244 checks) for the engine
examples/                        cube.stl, cube.obj, sphere.stl, table_overhang.stl (overhang table)
resources/                       slicerstudio.ico, generate_icon.py
installer/SlicerStudio.iss       Inno Setup 6 installer (0.2.0)
scripts/build-windows.ps1        Windows build/test/publish/package script (.NET SDK only)
.github/workflows/windows.yml    Windows x64 CI (self-test on runner, artifacts)
docs/feature-comparison.md       feature status for every requested feature, limits, test coverage
docs/orca-engine-notes.md        concrete OrcaSlicer engine attempt, blockers, missing dependencies
docs/images/                     screenshots rendered offscreen on Linux
```

### Engine design notes

- Mesh slicing uses the even-odd rule on per-triangle Z-plane intersection, then stitches
  segments into closed loops. Plane cut caps with `Clipper.Triangulate`. Mesh repair fills
  holes with an offset-in/offset-out outline and a `Clipper.Triangulate` cap.
- Polygon operations go through Clipper2 with 4 decimal places and 0.01 mm arc tolerance.
- Layer grid: the slicer walks Z from 0 to the top using the **effective** `firstLayerHeight`
  and `layerHeight` at each Z, taken from the base settings overlaid by Z-range overrides and
  any Settings modifier volume that covers Z at the model centre (plus per-object overrides
  supplied by the session). So `layerHeight` in a Z band really changes layer spacing.
- Modifiers: a Settings modifier splits the layer outline into zones (inside/outside the
  modifier footprint). Each zone is printed with its own settings; support blocker/enforcer
  volumes and paint strokes only affect support generation.
- Supports: **grid** = overhang footprint minus grown model outline, outline + sparse hatch;
  **snug** = solid columns with XY gap x0.4; **tree organic / slim** = contact tips,
  downward growth, leaning and merging, concentric rings; **interface** = the top N support
  layers of each area whose footprint shrinks compared to the layer above are printed at the
  interface density (and tagged `SupportInterface`).
- Overhang heatmap: Prepare-mode shading from each triangle's upward normal, orange for
  slopes near the threshold, red for flat undersides; faces above the threshold stay normal.
- Statistics: per-feature time/filament; time = move time + retraction time + 0.25 s per
  layer (no heating or acceleration).

---

## 7. Tests and what is verified

| Check | Result | Covers |
| --- | --- | --- |
| `dotnet run --project tests/SlicerStudio.Core.Tests -c Release` | **Pass — 244 checks, 0 failures** (Linux, .NET SDK 10) | Previous 120 checks plus: seam positions and paint override; ironing, fuzzy skin, scarf, gap fill, variable-width walls; all 9 infill patterns and 4 support types; support interface layers; modifier volumes (settings zone, blocker, enforcer) and paint regions; mesh repair (hole fill, flipped normals); Z-range `layerHeight` changes layer spacing; arranger nesting and multi-plate projects; 6 G-code flavours; printer profiles and snapshots |
| `--slice examples/table_overhang.stl --supports tree --z-contour auto --infill 20` | **Pass** (Linux) | 63 layers, 15431 moves, 15m 51s, 1.65 m / 4.91 g |
| `--self-test` (offscreen GUI) | **Pass — 21 checks, RESULT: PASS** (Linux) | Output in section 5 |
| `--screenshot` (offscreen GUI) | **Pass** (Linux) | `docs/images/*.png`, 1500x950; heatmap and layout view rendered |
| Core checks on Windows, CI workflow, PowerShell script, installer, portable zip | **Not run** | Needs Windows 11 + .NET SDK 10 (CI `windows-latest`) |

Not covered: interactive mouse/keyboard use of the new dialogs (Printer & Filament Settings,
modifier picker, paint strokes with a real pointer) — their data paths are covered by core
checks and the self-test, but the dialogs were not clicked through by a person or a UI
driver; real Windows desktop use; real printers.

---

## 8. Known limitations (honest list)

Full list with status for each feature: [docs/feature-comparison.md](docs/feature-comparison.md).
The most important gaps:

1. **Not built with OrcaSlicer.** The real engine cannot be built in this environment (see
   [docs/orca-engine-notes.md](docs/orca-engine-notes.md)). The C# engine is compact, and
   several new features are approximations:
   - gyroid / 3D honeycomb: wavy / zigzag line patterns per layer, not true 3D infill;
   - cubic: one line direction per layer, alternating 90 degrees between layers;
   - lightning: very sparse single lines, not a connected lightning tree;
   - adaptive cubic: cubic with a denser border band (3 mm), not adaptive cell size;
   - variable-width walls: an extra thin loop with a measured width where fixed perimeters
     stop early, not Arachne;
   - gap fill: fills slivers between solid infill lines and the boundary, not every gap;
   - scarf joints: tapered extrusion flow at the outer seam, no real Z slope;
   - fuzzy skin: offsets outer wall points along the normal, no random direction;
   - snug supports: solid columns with XY gap x0.4;
   - tree slim: thinner tip/branch radius caps and 1.2x lean, not Orca's slim tree;
   - ironing: one extra pass over top solid areas with low flow, no ironing pattern choice;
   - modifier Settings volumes apply to the zone of the layer inside the modifier footprint;
     the model is not re-sliced with a different layer height inside the volume;
   - overhang heatmap: no local-minima markers or click-to-add support.
2. **Supports** are still simpler than PrusaSlicer/OrcaSlicer organic supports. Support
   interface roofs are detected by a shrinking footprint heuristic.
3. **Missing features** of the reference slicers: Arachne-grade walls, multi-extruder, prime
   tower, pressure advance / input shaping, calibration generators, place-on-face, per-layer
   variable-height editing in the preview, per-feature overrides, text embossing, free-form
   cut plane, connectors (dowels), network printing, machine simulation, fan/gusset supports,
   16-tool support, `.gcode.3mf` export, mesh reduction, Orca/Bambu/Prusa profile import,
   multi-material painting, SLA mode.
4. **Different layer heights on different models in one job** share one preview layer index.
5. **Windows build and CI** are unverified until first run. The GUI was compiled and rendered
   offscreen on Linux, not on Windows 11.
6. **Duet output** uses generic RRF 3 commands only. It does not call board macros, set
   pressure advance or upload the file to the SBC. The Duet `config.g` must already define
   the axes, heaters and fan, which is normal for Duet boards.
7. **Interactive GUI use** was not exercised with a real pointer or on Windows; only the
   offscreen self-test and screenshots.

---

## 9. Licence and notices

SlicerStudio is free software under the **GNU Affero General Public License v3.0 or later**
(`LICENSE`). If you distribute a modified version or run it as a network service, you must
offer the corresponding source under the same licence. Third-party components and their
licences are listed in `NOTICE.md`. Simplify3D, PrusaSlicer and OrcaSlicer names are used
only for comparison; no code or assets from them are included.
