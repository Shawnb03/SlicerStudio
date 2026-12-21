# SlicerStudio

SlicerStudio is a desktop 3D printing slicer for **Windows 11 (64-bit)**, written in **C#**
(.NET 10) with the **Avalonia** UI framework. It has the layout and workflow of Simplify3D 6.0
(model list top left, process list bottom left, right-side toolbar, model settings panel,
preview with layer and speed sliders) and adds:

- **Z-axis contouring**: layer heights that change with Z (automatic from the model slope, or
  a manual `(Z, layer height)` profile, with smoothing).
- **Tree supports**: organic support branches (tree organic and tree slim), next to grid
  and snug supports.
- **Process scripts**: start, layer change, retraction, tool change, process change, end and
  post-processing command.
- **Duet 3 6HC connection**: test the connection, upload G-code, start the print and read
  the print status over the RepRapFirmware HTTP API.
- **Fast preview**: completed layers are cached as geometry, so layer changes and
  Play/Pause stay responsive on large prints.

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
| Slicing engine (`SlicerStudio.Core`) | **Done** | C#, no UI dependency. **244 automated checks pass** on Linux and on Windows CI (.NET SDK 10). |
| GUI (`SlicerStudio.App`) | **Done (subset)** | Avalonia 11 window. GUI self-test passes on Linux (offscreen render) and on Windows CI: **21 checks, RESULT: PASS**. |
| Windows 11 x64 exe, portable zip, installer | **Done** | GitHub Actions "Windows x64 Build" passed on `windows-latest` (run 50748966697, 2026-12-21) and uploaded the `SlicerStudio-windows-x64` artifact. |
| Print on a real printer | **Unverified** | Defaults match the owner's printer: Duet 3 6HC in SBC mode, 0.4 mm nozzle, bed 370 x 250 x 270 mm, G-code flavour Duet RRF 3. The Duet dialog was not tested with a real board. |
| Real OrcaSlicer engine | **Not usable here** | The real engine cannot be built in this environment: [docs/orca-engine-notes.md](docs/orca-engine-notes.md). SlicerStudio uses its own C# engine. |
| Feature coverage vs. PrusaSlicer / Simplify3D 6.0 / OrcaSlicer | **Partial** | Honest list: [docs/feature-comparison.md](docs/feature-comparison.md). |

---

## 2. Requirements and build

**To run the published app (Windows 11 x64):** nothing else. The win-x64 build is
self-contained and includes the .NET runtime.

**To build from source:**

- Windows 11 x64, or Linux/macOS for development
- [.NET SDK 10](https://dotnet.microsoft.com/download/dotnet/10.0) (`winget install Microsoft.DotNet.SDK.10`, x64)
- Internet access for the first NuGet restore (Avalonia 11.3.24, Clipper2 2.0.0)
- Optional: [Inno Setup 6](https://jrsoftware.org/isdl.php) for the installer
- No Visual Studio, C++ compiler, Qt or CMake is needed.

`global.json` asks for SDK `10.0.100` with `rollForward: latestFeature`, so any 10.0.x SDK
works and older SDKs are rejected with a clear message. If `dotnet --list-sdks` shows only
older SDKs, install SDK 10 x64 and open a new terminal.

### Windows (PowerShell)

```powershell
# 1. Build, test, publish a self-contained win-x64 folder
.\scripts\build-windows.ps1

# 2. Same, plus dist\SlicerStudio-0.2.0-win64-portable.zip and the installer
.\scripts\build-windows.ps1 -Package

# Run the published app
.\dist\SlicerStudio-win64-portable\SlicerStudio.exe
```

The script checks for .NET SDK 10, restores and builds `SlicerStudio.sln` in Release, runs
the core checks, publishes `SlicerStudio.exe` (win-x64, self-contained), checks the PE header
for x64, runs the `--slice` smoke test and the GUI `--self-test`, and with `-Package` zips
the portable folder and compiles `installer\SlicerStudio.iss` (if Inno Setup 6 is found).

### Manual commands (Windows, Linux or macOS)

```bash
dotnet build SlicerStudio.sln -c Release
dotnet run --project tests/SlicerStudio.Core.Tests -c Release      # core checks: "244 checks, 0 failures"
dotnet run --project src/SlicerStudio.App -c Release               # start the GUI

# Publish for Windows 11 x64 (works from any OS with the .NET SDK)
dotnet publish src/SlicerStudio.App/SlicerStudio.App.csproj -c Release -r win-x64 --self-contained true -o dist/SlicerStudio-win64-portable
```

### GitHub Actions

`.github/workflows/windows.yml` runs on `windows-latest`: setup .NET 10 (x64), check that a
10.x SDK is active, cache NuGet, restore, build, core checks, self-contained win-x64 publish,
PE header check, headless `--slice` smoke test, GUI `--self-test` (must print `RESULT: PASS`),
portable zip, Inno Setup installer (installed with Chocolatey if missing), and upload of the
artifact **`SlicerStudio-windows-x64`**. The artifact holds
`SlicerStudio-0.2.0-win64-portable.zip`, the installer `SlicerStudio-0.2.0-win64-setup.exe`,
the smoke G-code, the self-test report and the four self-test PNGs.

**Verified on Windows:** run [50748966697](https://github.com/Shawnb03/SlicerStudio/actions/runs/50748966697)
(commit `a6d80f70`, 2026-12-21) passed all steps: build, `244 checks, 0 failures`, win-x64
publish, PE x64 check, `--slice` smoke test, GUI self-test `RESULT: PASS`, portable zip
(48,118,055 bytes), installer (35,058,113 bytes) and artifact upload
(`SlicerStudio-windows-x64`, 83,526,099 bytes).

---

## 3. Using SlicerStudio

### Prepare mode

- **Import** (`Ctrl+I`): binary/ASCII STL, OBJ, 3MF (geometry). With the setting *Repair
  mesh on import* the mesh is welded, flipped normals are fixed and holes are filled on load.
- **Models** list (top left): visibility checkbox, `[process]` assignment, `*` = per-object
  overrides, `+N mod` = modifier volumes. Right-click for Assign Process, Object Settings,
  Cut, Repair Mesh, Add Settings Modifier, Add Support Blocker Volume, Add Support Enforcer
  Volume, Remove Modifiers, Move to Next Plate, Duplicate, Delete.
- **Plate bar** (below the Models list): `<` `>` switch the active plate, `+` adds a plate,
  `-` removes the last plate. Each plate is sliced separately (`Slice` slices the active plate).
- **Processes** list (bottom left): starter profiles *Balanced 0.20 mm*, *Fine Detail
  0.12 mm*, *Strong Tree Supports 0.24 mm*. Buttons: Add / Duplicate / Remove / **Edit
  Process...** / Z-Contour.... Double-click a process or right-click it to edit it.
- **Right toolbar**: Import, Select, Move, Scale, Rotate, Mirror X, Cut, Place on Bed,
  Measure, Slice, Preview, **Export** (the Export button is below Preview).
- **Model Settings panel**: Position/Rotation/Scale X/Y/Z, lock aspect ratio, bounding size
  and triangle count, Place on Bed, Center on Bed, Reset Transform, Cut, Mirror X/Y/Z,
  Measure, Object Settings.
- **Viewport**: left-drag orbits, middle-drag or Shift+drag pans, wheel zooms, click
  selects, Move tool drags the model on the bed, Home resets the view.

### Slicing and editing features

| Feature | Where | Notes |
| --- | --- | --- |
| Overhang heatmap | View > Overhang Heatmap (or `--heatmap` with `--screenshot`) | Faces flatter than the overhang angle turn orange/red (redder = flatter). |
| Paint support enforcer / blocker | Tools > Paint Support Enforcer / Blocker, then click or drag on the model | Enforcer: extra support column under the stroke. Blocker: removes supports under the stroke. `Esc` stops. |
| Paint seam | Tools > Paint Seam, then click on the model | Outer wall seams move to the painted points. Tools > Clear Paint removes all paint of the selected model. |
| Settings modifier | Mesh or Models context menu > Add Settings Modifier... | Pick an STL/OBJ/3MF volume. Settings checked in the editor apply only inside that volume. |
| Support blocker / enforcer volume | Mesh or Models context menu | Uses a mesh volume as footprint. Remove with Remove Modifiers. |
| Repair mesh | Mesh menu / context menu > Repair Mesh, or *Repair mesh on import* | Welds close vertices, drops degenerate triangles, makes winding consistent, flips negative-volume parts, fills holes with a triangulated cap. |
| Seam control | Quality group: Seam position (Nearest, Aligned, Rear, Random) | Painted seam points override the setting. |
| Ironing, fuzzy skin, scarf joints, gap fill, variable-width walls | Quality group | Reduced but real implementations; see limits in `docs/feature-comparison.md`. |
| Support interface layers / roof | Support group: interface layers and density | Top N support layers that shrink relative to the layer above are printed denser. |
| Support types | Support group: Grid, Snug, Tree organic, Tree slim | Snug = solid columns with small XY gap; tree slim = thinner tips/branches and more lean. |
| Infill patterns | Infill group: Rectilinear, Grid, Triangles, Concentric, Gyroid, Cubic, 3D honeycomb, Lightning, Adaptive cubic | Approximations for the newer patterns; see `docs/feature-comparison.md`. |
| Multi-plate projects | Plate bar, Models > Move to Next Plate | Saved in the project file with each model's plate. |

### Slice, Preview and Export

- **Slice** (`F6`) slices the active plate's visible models with their own effective settings
  (per-object overrides, Z ranges, modifiers, paint). Multi-model slicing runs in parallel
  on worker threads pinned to CPU cores other than logical core 0, which stays with Windows.
- **Preview** (`F5`) switches between Prepare and Preview.
- Preview panel: **Play/Pause**, **Layer** slider, **Speed** slider (moves per tick), **Show
  model** checkbox, statistics (time, filament, layers, moves) and 12 legend types: Travel,
  Skirt, Brim, Outer wall, Inner wall, Solid, Infill, Bridge, Support, Support iface, Gap
  fill, Ironing.
- **Export** (`Ctrl+E`): the Export button below Preview in the right toolbar, or
  File > Export G-code.... It slices if needed and writes the G-code file. If the process has
  a post-processing command, it runs after the file is saved.

### Settings

Process Settings has **8 setting groups and 70 settings**: Printer, Quality, Infill, Support,
Speed, **Cooling**, Temperature, Retraction. The process editor has **3 tabs**:

- **Settings**: the 8 setting groups listed above.
- **Variable Settings**: Z-range overrides inside `[zMin, zMax]`. A `layerHeight` override
  inside a Z range changes the layer spacing in that band (the layer grid is computed from
  the per-Z effective settings). This also works for per-object overrides and Settings
  modifiers.
- **Scripts**: the seven script boxes (see below).

The process editor also has quick **Layer height** and **First layer height** inputs next to
the process name. They stay in sync with the Quality group. See
`src/SlicerStudio.Core/Settings.Defs.cs` for key names, ranges and defaults.

**Printer defaults** (Printer group): bed 370 x 250 x 270 mm, nozzle 0.4 mm, filament 1.75 mm,
G-code flavour **Duet RRF 3** (RepRapFirmware 3 on the Duet 3 6HC in SBC mode). Other
flavours: **Marlin 2, Klipper, Smoothieware, Repetier, OctoPrint**. The flavour changes the
fan command (`M106 P0 S0..1.0` for Duet RRF 3, `M106 S0..255` for Marlin/Klipper/Repetier/
OctoPrint, `M106 S0..1.0` for Smoothieware) and the header comment.

**Cooling (including fan off):** the **Cooling** group has *Fan speed*, *Fan off for first
layers* and *Part cooling fan* (**Off** / **On**). When *Part cooling fan* is **Off**, the
G-code never sends `M106`; it sends only `M107` (fan off).

- **Printer & Filament Settings** (Tools menu): edit profile name, printer name, bed X/Y/Z,
  nozzle, G-code flavour, filament name, diameter, density, nozzle and bed temperatures.
  **Save Profile** writes JSON to `%APPDATA%\SlicerStudio\profiles` (on Linux/macOS:
  `~/.config/SlicerStudio/profiles`), **Load** lists and applies saved profiles, **OK**
  applies the profile to the active process.
- **Z-Contour dialog**: automatic mode or manual `(Z, layer height)` profile.
- **Object Settings** (per model): override any of **42 keys** for that model only.

### Scripts tab

The **Scripts** tab of the process editor has seven text boxes. Leave a box empty to use the
built-in script.

| Script | When it runs |
| --- | --- |
| Starting script | Once at the start. Replaces the built-in start block. |
| Tool change script | Once after the start script (initial tool selection, tool 0). |
| Layer change script | At every layer change, after the `;LAYER` tag and temperatures. |
| Retraction script | After every retract move (negative extrusion). |
| Process change script | On the first layer above every Z-range start (Variable Settings). |
| Ending script | Once at the end. Replaces the built-in end block. |
| Post-processing command | External command that runs after Export G-code saves the file. `{file}` is the quoted G-code path; without `{file}`, the path is added as the last argument. Runs through `cmd /c` on Windows and `/bin/sh -c` on Linux, and waits up to 60 s. |

Script tokens: `{nozzleTemp}`, `{nozzleTempFirstLayer}`, `{bedTemp}`,
`{bedTempFirstLayer}`, `{fanSpeed}`, `{layerHeight}`, `{model}`, `{layer}`, `{z}`, and
`{file}` for post-processing. Scripts are saved in project files.

### Duet 3 6HC connection

Open **File > Send G-code to Duet 3 6HC...** or **Tools > Duet 3 6HC (SBC) Connection...**.
The dialog uses the RepRapFirmware HTTP API, the same API that Duet Web Control and the SBC
use (`/rr_connect`, `/rr_gcode`, `/rr_reply`, `/rr_upload`, `/rr_model`).

- Enter the Duet host name or IP address (for example `192.168.1.50` or `duet.local`). The
  dialog saves the host in `duet.json` in the profile folder. The password is optional and is
  not saved.
- **Test Connection** connects (`/rr_connect`) and sends `M115`.
- **Upload G-code** slices the active plate when needed, writes a temporary G-code file and
  uploads it to `0:/gcodes`.
- **Upload & Print** uploads the file and starts it with `M32`.
- **Print Status** reads `state.status` from the object model.

### Undo / redo and keyboard shortcuts

`Edit > Undo` / `Redo` keep up to 60 deep snapshots of the session: models and transforms,
processes and settings, overrides, Z ranges, plates, modifiers, paint strokes.

| Keys | Action |
| --- | --- |
| `Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z` | Undo / Redo / Redo |
| `Ctrl+N` / `Ctrl+O` / `Ctrl+S` / `Ctrl+Shift+S` | New / Open / Save / Save As project |
| `Ctrl+I` | Import model |
| `Ctrl+E` | Export G-code |
| `Ctrl+D` | Duplicate model |
| `Ctrl+T` / `Ctrl+R` | Place on bed / Center and arrange |
| `Ctrl+K` / `Ctrl+M` | Cut / Measure |
| `Ctrl+P` / `Ctrl+Shift+P` | Object settings / Process settings |
| `F6` / `F5` | Slice / toggle Preview |
| `Home` / `Delete` / `Esc` | Reset view / Delete model / Cancel the active tool |

### Files

- G-code export: plain `.gcode`, flavour-specific fan command and header; absolute XYZ,
  relative E (`M83`), `M104/M109/M140/M190`, `G28`, `;LAYER:n` and `;TYPE:...` markers,
  start/end sequences, optional scripts and post-processing command.
- Project files: JSON `.slicerstudio` with objects, transforms, processes, overrides,
  Z-range variable settings, process scripts, plate count and active plate, modifier
  volumes, support paint and seam paint; modified meshes and modifier meshes are stored
  as STL in `<project>_assets`.

---

## 4. Command line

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
```

`--self-test` loads the model, slices with the options, checks layer count and G-code
markers, renders the window to PNG, saves and reopens a project, slices and exports again,
opens the preview at layer 1, renders a second PNG, tests undo and redo, renders the
overhang heatmap and layout view, saves and reloads a printer profile, writes `PASS/FAIL`
lines plus `RESULT: PASS|FAIL`, and returns exit code 0 only on PASS.

---

## 5. Project layout

```
SlicerStudio.sln
Directory.Build.props            shared version 0.2.0, authors, nullable
global.json                      selects .NET SDK 10.0.100 (rollForward latestFeature)
src/SlicerStudio.Core/           slicing engine (no UI, net10.0)
  Geometry.cs                    Vec2/Vec3, Aabb, Mat4, math helpers
  Polygons.cs                    Path2/Paths2, Clipper2 offset/boolean/clip/stitch, simplify
  Mesh.cs                        Mesh, Triangle, RayMesh, transform, SliceAtZ, plane Cut with cap
  MeshIo.cs                      STL (binary/ASCII), OBJ, 3MF (ZIP + XML), STL write
  MeshRepair.cs                  weld, drop degenerate, winding BFS, flip negative parts, fill holes
  Settings.cs                    settings storage, 8 groups, 42 override keys, SettingsDelta,
                                 Process, starter processes, Z-range overrides
  Settings.Defs.cs               70 setting definitions
  Settings.Process.cs            ProcessScripts (start, layerChange, retraction, toolChange,
                                 processChange, end, postProcess)
  CpuAffinity.cs                 reserves logical core 0 for Windows; pins slicing workers to other cores
  DuetClient.cs                  RepRapFirmware HTTP API client (connect, send, upload, print, status)
  Arranger.cs                    shelf nester with 0/90/180/270 rotation
  Supports.cs                    grid, snug, tree organic, tree slim; blocker/enforcer volumes;
                                 painted support regions; support interface roofs
  Slicer.cs                      layer grid from per-Z settings, zone splitting, perimeters with
                                 seam control, variable-width thin loop, solid top/bottom,
                                 9 infill patterns, gap fill, ironing, fuzzy skin, scarf flow,
                                 supports + interface, skirt/brim, retraction, ordering
  GCode.cs                       6 G-code flavours (Duet RRF 3 default), fan on/off, scripts,
                                 post-process tokens
  Scene.cs                       Rgb, SceneObject (plate, modifiers, support/seam paint, clone)
  Profiles.cs                    PrinterProfile, ProfileStore (JSON, DefaultDirectory)
  WorkSession.cs                 session state: models, processes, parallel multi-model slice
                                 merge, plates, modifiers, paint, repair, arrange, profile apply
  WorkSession.Gcode.cs           G-code build/export and post-processing command
  WorkSession.Project.cs         project JSON save/open (incl. scripts), Snapshot/Restore
src/SlicerStudio.App/            desktop app (net10.0, Avalonia 11.3.24, assembly SlicerStudio)
  Program.cs                     CLI parsing, GUI start, core reserve
  Program.Headless.cs            headless slice, offscreen self-test/screenshot
  App.cs                         application, dark theme resources, startup
  Icons.cs                       vector toolbar icons (incl. export, duet, edit)
  Viewport.cs                    viewport control: camera, picking, preview cache, tools
  Viewport.Render.cs             software 3D renderer: bed, meshes, cached layer geometry, HUD
  Viewport.Input.cs              mouse and key input
  SettingsView.cs                auto-generated settings groups, override editor, quick get/set
  Dialogs.cs                     info/confirm, Override, Z-Range dialogs
  Dialogs.ProcessSettings.cs     Process Settings: name, quick layer heights, Settings/Variable
                                 Settings/Scripts tabs
  Dialogs.ZContour.cs            Z-Profile Row, Z-Contour and Cut dialogs
  DuetWindow.cs                  Duet 3 6HC (SBC) dialog: test, upload, upload and print, status
  PrinterProfileWindow.cs        printer & filament settings editor with save/load profiles
  Layouts.cs                     layout comparison view (Simplify3D 6.0, PrusaSlicer, OrcaSlicer, SlicerStudio)
  MainWindow.cs                  window layout, menus, toolbar (incl. Export), panels, preview,
  MainWindow.Part2.cs, .Part2b.cs, .Part2c.cs, .Part3.cs, .Part4.cs, .Part5.cs, .Part5b.cs
                                 slicing worker, undo/redo, process editing, paint/modifier/repair,
                                 Duet hooks, self-test API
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
- Layer grid: the slicer walks Z from 0 to the top using the **effective** `firstLayerHeight`
  and `layerHeight` at each Z, taken from the base settings overlaid by Z-range overrides and
  any Settings modifier volume (plus per-object overrides supplied by the session).
- Supports: **grid** = overhang footprint minus grown model outline; **snug** = solid columns
  with XY gap x0.4; **tree organic / slim** = contact tips, downward growth, leaning and
  merging; **interface** = the top N support layers of areas that shrink compared to the
  layer above are printed at the interface density.
- Statistics: per-feature time/filament; time = move time + retraction time + 0.25 s per
  layer (no heating or acceleration).

---

## 6. Tests and what is verified

| Check | Result | Covers |
| --- | --- | --- |
| `dotnet run --project tests/SlicerStudio.Core.Tests -c Release` | **Pass: 244 checks, 0 failures** (Linux and Windows CI) | engine: slicing, supports, infill, modifiers, paint, repair, Z ranges, scripts, G-code flavours, profiles, snapshots and more |
| `--slice examples/table_overhang.stl --supports tree --z-contour auto --infill 20` | **Pass** (Linux and Windows CI) | 63 layers, 15431 moves, 15m 51s, 1.65 m / 4.91 g |
| `--self-test` (offscreen GUI) | **Pass: 21 checks, RESULT: PASS** (Linux and Windows CI) | load, slice, export, project save/open, preview, undo/redo, heatmap, layouts, profile |
| Windows CI workflow (`windows-latest`), run 50748966697 | **Pass** (Windows, 2026-12-21) | build, 244 core checks, win-x64 publish, PE x64 check, `--slice`, GUI self-test, portable zip, Inno Setup installer, artifact upload |

Not covered: interactive mouse/keyboard use of the dialogs on a Windows desktop, real
printers, and a real Duet 3 6HC connection.

---

## 7. Known limitations (honest list)

Full list with status for each feature: [docs/feature-comparison.md](docs/feature-comparison.md).

1. **Not built with OrcaSlicer.** The C# engine is compact, and several features are
   approximations: gyroid / 3D honeycomb / cubic / lightning / adaptive cubic infill,
   variable-width walls (not Arachne), gap fill, scarf joints, fuzzy skin, snug and slim tree
   supports, ironing, modifier Settings volumes (zone based, no re-slicing at a different
   layer height), and the overhang heatmap (no click-to-add support).
2. **Supports** are simpler than PrusaSlicer/OrcaSlicer organic supports. Support interface
   roofs use a shrinking-footprint heuristic.
3. **Missing features** of the reference slicers: Arachne-grade walls, multi-extruder, prime
   tower, pressure advance / input shaping, calibration generators, place-on-face, per-layer
   variable-height editing in the preview, per-feature overrides, text embossing, free-form
   cut plane, connectors (dowels), machine simulation, fan/gusset supports, 16-tool support,
   `.gcode.3mf` export, mesh reduction, Orca/Bambu/Prusa profile import, multi-material
   painting, SLA mode.
4. **Different layer heights on different models in one job** share one preview layer index.
5. **Windows build** is verified by CI (run 50748966697). Interactive desktop use on
   Windows 11 was not tried by hand.
6. **Duet output** uses generic RRF 3 commands only. The Duet dialog uploads G-code over the
   HTTP API and starts it with `M32`, but it does not call board macros or set pressure
   advance. The Duet `config.g` must already define the axes, heaters and fan. The dialog was
   not tested with a real Duet 3 6HC.
7. **Interactive GUI use** was only checked by the offscreen self-test on Linux and Windows
   CI, not by a person clicking through every dialog.

---

## 8. Licence and notices

SlicerStudio is free software under the **GNU Affero General Public License v3.0 or later**
(`LICENSE`). If you distribute a modified version or run it as a network service, you must
offer the corresponding source under the same licence. Third-party components and their
licences are listed in `NOTICE.md`. Simplify3D, PrusaSlicer and OrcaSlicer names are used
only for comparison; no code or assets from them are included.
