# SlicerStudio

SlicerStudio is a desktop 3D printing slicer for **Windows 11 (64-bit)**, written in **C++20**
with the **Qt 6 Widgets** UI toolkit. The 3D viewport is drawn by its own **OpenGL 2.0**
engine (GLSL 1.20 shaders, VBOs, FBO offscreen rendering, no fixed-function pipeline). It
has the layout and workflow of Simplify3D 6.0 (model list top left, process list bottom
left, right-side toolbar, model settings panel, preview with layer and speed sliders) and
adds:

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
- **OpenGL 2.0 viewport**: bed, models, overhang heatmap, preview toolpaths, painted
  support/seam regions, modifier volumes, selection outline and HUD overlay are rendered
  with a minimal GL 2.0 API table loaded at run time (`src/app/GL2Api.*`,
  `src/app/ViewportGL.*`). On desktop platforms the viewport hosts a `QOpenGLWidget`; with
  no display (`--screenshot`, `--self-test`) it renders the same scene through an offscreen
  GL 2.0 context (Qt offscreen surface on Windows, EGL surfaceless on Linux) into an FBO.

SlicerStudio is an independent implementation. It contains no code or assets from Simplify3D,
PrusaSlicer, OrcaSlicer or Bambu Studio. Licence: **AGPL-3.0-or-later** (see `LICENSE`,
`NOTICE.md`).

![Prepare mode](docs/images/screenshot-prepare.png)

![Overhang heatmap](docs/images/screenshot-heatmap.png)

![Preview with tree supports](docs/images/screenshot-preview-tree-supports.png)

![Layout comparison view](docs/images/screenshot-layouts.png)

The screenshots in `docs/images/` were refreshed by CI from the Windows build (real Qt 6
window, OpenGL 2.0 offscreen render with the software GL fallback).

---

## 1. Status at a glance

| Item | Status | Notes |
| --- | --- | --- |
| Slicing engine (`src/core`, static library `slicerstudio_core`) | **Done** | C++20, no UI dependency. **244 automated checks pass** on Linux (g++ 13, CMake/Ninja). |
| GUI (`src/app`) | **Done (subset)** | Qt 6 Widgets window. GUI self-test passes on Linux (offscreen Qt platform + EGL surfaceless GL 2.0 render on Mesa llvmpipe): **21 checks, RESULT: PASS**. |
| OpenGL 2.0 viewport engine | **Done (Linux and Windows CI verified)** | GLSL 1.20 shaders, VBO batches, FBO + `glReadPixels` offscreen render; screenshots show bed, model, toolpaths, heatmap and HUD. Linux uses an EGL surfaceless context; Windows CI uses a Qt offscreen context with `QT_OPENGL=software`. The real `QOpenGLWidget` path on a desktop display is **unverified**. |
| Windows 11 x64 exe, portable zip, installer | **Done** | Windows CI run [50792428972](https://github.com/Shawnb03/SlicerStudio/actions/runs/50792428972) passed with Qt 6.8.3 (MSVC 2022 64-bit kit) and uploaded the `SlicerStudio-windows-x64` artifact (91,765,380 bytes). It holds the portable zip, the Inno Setup installer (41,052,771 bytes), the smoke G-code, the self-test report and four PNGs. |
| Print on a real printer | **Unverified** | Defaults match the owner's printer: Duet 3 6HC in SBC mode, 0.4 mm nozzle, bed 370 x 250 x 270 mm, G-code flavour Duet RRF 3. The Duet dialog was not tested with a real board. |
| Real OrcaSlicer engine | **Not usable here** | See [docs/orca-engine-notes.md](docs/orca-engine-notes.md). SlicerStudio uses its own C++ engine. |
| Feature coverage vs. PrusaSlicer / Simplify3D 6.0 / OrcaSlicer | **Partial** | Honest list: [docs/feature-comparison.md](docs/feature-comparison.md). |

---

## 2. Requirements and build

**To build from source:**

- C++20 compiler: MSVC 2022 (Windows 11 x64) or g++ 13 / clang (Linux, development)
- [CMake](https://cmake.org/download/) 3.20 or newer and Ninja (or Visual Studio)
- [Qt 6](https://www.qt.io/download-qt-installer) with the modules **Core, Gui, Widgets,
  OpenGL, OpenGLWidgets** (tested with Qt 6.4/6.5 headers; any Qt 6.x works)
- Optional: [Inno Setup 6](https://jrsoftware.org/isdl.php) for the installer
- Third-party libraries are vendored in `third_party/` (Clipper2 2.0.1, nlohmann/json
  3.11.3, miniz 11.0.2, tinyxml2 10.0.0, cpp-httplib 0.18.7). No network download is
  needed for the build.
- OpenGL 2.0 driver at run time. Qt's `opengl32sw.dll` (Mesa llvmpipe, deployed by
  `windeployqt`) gives a software GL fallback on Windows machines without a GPU driver;
  set `QT_OPENGL=software` to force it.

If Qt 6 is not found, CMake prints `Qt6 not found: building the CLI only (no desktop GUI).`
and builds `SlicerStudio` with the command-line options only (`--slice`, `--version`).

### Windows (PowerShell)

```powershell
# 1. Build, test, assemble dist\SlicerStudio-win64-portable (run in a Qt-enabled shell or set QT_ROOT_DIR)
.\scripts\build-windows.ps1

# 2. Same, plus dist\SlicerStudio-0.2.0-win64-portable.zip and the installer
.\scripts\build-windows.ps1 -Package

# Run the app
.\dist\SlicerStudio-win64-portable\SlicerStudio.exe
```

The script checks CMake, Ninja and Qt 6 (`-DCMAKE_PREFIX_PATH=$env:QT_ROOT_DIR`), configures
and builds Release, runs `SlicerStudioCoreTests.exe`, copies `SlicerStudio.exe` into the
portable folder, runs `windeployqt` to add the Qt DLLs and plugins, checks the PE header
for x64, runs the `--slice` smoke test and the `--self-test`, and with `-Package` zips the
portable folder and compiles `installer\SlicerStudio.iss`.

### Manual commands (Windows, Linux or macOS)

```bash
cmake -S . -B build-cpp -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/gcc_64
cmake --build build-cpp --parallel

./build-cpp/SlicerStudioCoreTests        # core checks: "244 checks, 0 failures"
./build-cpp/SlicerStudio                 # start the GUI (needs a display)
./build-cpp/SlicerStudio --slice examples/table_overhang.stl -o table.gcode --supports tree --z-contour auto
```

### GitHub Actions

`.github/workflows/windows.yml` runs on `windows-latest`: checks out the source, sets up
MSVC x64 and Qt 6 (6.8.3, MSVC 2022 64-bit kit), configures with CMake + Ninja, builds
Release, runs the core checks, deploys with `windeployqt` into
`dist/SlicerStudio-win64-portable`, checks the PE x64 header, runs the headless `--slice`
smoke test and the GUI `--self-test` (with `QT_OPENGL=software`; must print
`RESULT: PASS`, no `FAIL`), builds the portable zip, installs Inno Setup 6 (Chocolatey if
missing) and builds the installer, refreshes the documentation screenshots, and uploads
the artifact **`SlicerStudio-windows-x64`**.

**Verified on Windows:** run [50792428972](https://github.com/Shawnb03/SlicerStudio/actions/runs/50792428972)
(commit `a9a132ac`, 2026-12-21) passed all steps: build, core tests, `windeployqt`, PE x64
check, `--slice` smoke test, GUI self-test `RESULT: PASS` (21 checks), portable zip
(50,931,092 bytes), Inno Setup installer (41,052,771 bytes) and artifact upload
(`SlicerStudio-windows-x64`, 91,765,380 bytes). The optional screenshot step then committed
the refreshed Windows screenshots (`f6674257`).

---

## 3. Using SlicerStudio

### Prepare mode

- **Import** (`Ctrl+I`): binary/ASCII STL, OBJ, 3MF (geometry). With the setting *Repair
  mesh on import* the mesh is welded, flipped normals are fixed and holes are filled on load.
  Models are stored with an absolute path so saved projects reopen from any folder.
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
- **Viewport**: drawn with OpenGL 2.0. Left-drag orbits, middle-drag or Shift+drag pans,
  wheel zooms, click selects, Move tool drags the model on the bed, Home resets the view.

### Slicing and editing features

| Feature | Where | Notes |
| --- | --- | --- |
| Overhang heatmap | View > Overhang Heatmap (or `--heatmap` with `--screenshot`) | Faces flatter than the overhang angle turn orange/red (redder = flatter). |
| Add / remove support (paint) | Tools > Add Support (Paint) / Remove Support (Paint), or the Add Support / Remove Support buttons in the right toolbar, then click or drag on the model or build plate | A ring shows the brush size at the cursor: green for Add Support, red for Remove Support. Placed supports get a pin marker (green `+` for added support, red `X` for removed support) above the painted spot. Add Support adds a support column from the bed up to the surface you paint, or up to the overhang above when painted on the build plate. It also works when automatic supports are off. Remove Support deletes supports under the stroke. The brush width box sits below the buttons. `Esc` stops. |
| Paint seam | Tools > Paint Seam, then click on the model | Outer wall seams move to the painted points. Tools > Clear Paint removes all paint of the selected model. |
| Settings modifier | Mesh or Models context menu > Add Settings Modifier... | Pick an STL/OBJ/3MF volume. Settings checked in the editor apply only inside that volume. |
| Support blocker / enforcer volume | Mesh or Models context menu | Uses a mesh volume as footprint. Remove with Remove Modifiers. |
| Repair mesh | Mesh menu / context menu > Repair Mesh, or *Repair mesh on import* | Welds close vertices, drops degenerate triangles, makes winding consistent, flips negative-volume parts, fills holes with a triangulated cap. |
| Seam control | Quality group: Seam position (Nearest, Aligned, Rear, Random) | Painted seam points override the setting. |
| Ironing, fuzzy skin, scarf joints, gap fill, variable-width walls | Quality group | Reduced but real implementations; see limits in `docs/feature-comparison.md`. |
| Support interface layers / roof | Support group: interface layers and density | Top N support layers that shrink relative to the layer above are printed denser. |
| Bridge over air | Speed group: Bridge speed, Bridge flow | Straight outer-wall spans over air (between two supported parts) and the layer area above air are printed at bridge speed and bridge flow, tagged Bridge (blue in the preview, `;TYPE:Bridge` in G-code), like PrusaSlicer. |
| Support types | Support group: Grid, Snug, Tree organic, Tree slim | Snug = solid columns with small XY gap; tree slim = thinner tips/branches and more lean. |
| Infill patterns | Infill group: Rectilinear, Grid, Triangles, Concentric, Gyroid, Cubic, 3D honeycomb, Lightning, Adaptive cubic | Approximations for the newer patterns; see `docs/feature-comparison.md`. |
| Multi-plate projects | Plate bar, Models > Move to Next Plate | Saved in the project file with each model's plate. |

### Slice, Preview and Export

- **Slice** (`F6`) slices the active plate's visible models with their own effective settings
  (per-object overrides, Z ranges, modifiers, paint). Multi-model slicing runs in parallel
  on worker threads pinned to CPU cores other than logical core 0.
- **Preview** (`F5`) switches between Prepare and Preview.
- Preview panel: **Play/Pause**, **Layer** slider, **Speed** slider (moves per tick), **Show
  model** checkbox, statistics (time, filament, layers, moves) and 12 legend types: Travel,
  Skirt, Brim, Outer wall, Inner wall, Solid, Infill, Bridge, Support, Support iface, Gap
  fill, Ironing.
- **Export** (`Ctrl+E`): the Export button below Preview in the right toolbar, or
  File > Export G-code.... It slices if needed and writes the G-code file. If the process has
  a post-processing command, it runs after the file is saved.

### Settings

Process Settings has **8 setting groups and 73 settings**: Printer, Quality, Infill, Support,
Speed, **Cooling**, Temperature, Retraction. The process editor has **3 tabs**:

- **Settings**: the 8 setting groups listed above.
- **Variable Settings**: Z-range overrides inside `[zMin, zMax]`. A `layerHeight` override
  inside a Z range changes the layer spacing in that band (the layer grid is computed from
  the per-Z effective settings). This also works for per-object overrides and Settings
  modifiers.
- **Scripts**: the seven script boxes (see below).

The process editor also has quick **Layer height** and **First layer height** inputs next to
the process name. They stay in sync with the Quality group. See `src/core/SettingsDefs.cpp`
for key names, ranges and defaults.

**Slicing engine** (per process): the process editor has an **Engine** choice next to the
process name, and Printer group has **Slicing engine**: **Built-in** (the SlicerStudio engine,
default) or **PrusaSlicer**. PrusaSlicer runs `prusa-slicer-console.exe` with an INI file built
from the process settings and parses its G-code back for the preview. SlicerStudio looks for
the tool at the path in the `SLICERSTUDIO_PRUSA_CONSOLE` environment variable, then in the
`prusa` folder next to the exe. Build the tool with `scripts/build-prusaslicer.ps1`
(pinned tag `version_2.9.8`). CLI: `--engine builtin|prusa`.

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
- **Configuration file**: SlicerStudio saves its configuration (all processes and the active
  process) to `%APPDATA%\SlicerStudio\config.json` (on Linux/macOS:
  `~/.config/SlicerStudio/config.json`). It loads this file at start and saves it again
  after process changes and on exit. The installer and the uninstaller do not touch this
  folder, so the configuration stays when you install a newer version or reinstall.
  **Tools > Save Configuration File...** and **Load Configuration File...** copy the
  configuration to or from any file. The `SLICERSTUDIO_CONFIG` environment variable
  overrides the configuration file path. Printer profiles stay in the `profiles` folder next
  to it.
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
SlicerStudio [model.stl|obj|3mf] [options]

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
  --screenshot <file.png>       Save a window screenshot and exit (offscreen GL 2.0 render)
  --self-test <report.txt>      Automated GUI workflow test (offscreen GL 2.0 render)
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
markers, renders the window to PNG through the OpenGL 2.0 engine, saves and reopens a
project, slices and exports again, opens the preview at layer 1, renders a second PNG,
tests undo and redo, renders the overhang heatmap and layout view, saves and reloads a
printer profile, writes `PASS/FAIL` lines plus `RESULT: PASS|FAIL`, and returns exit code 0
only on PASS.

On Linux with no `DISPLAY`, `--screenshot` and `--self-test` set `QT_QPA_PLATFORM=offscreen`
and render the viewport through an EGL surfaceless GL 2.0 context (Mesa llvmpipe works). On
Windows they use the normal window platform and a Qt offscreen GL context; if the GL 2.0
context cannot be created, the screenshots still contain the UI and the self-test reports
the functional checks, but the 3D viewport area is empty.

---

## 5. Project layout

```
CMakeLists.txt                   C++20 build: clipper2/miniz/tinyxml2 libs, slicerstudio_core, tests, app
src/core/                        slicing engine (static library, no UI)
  Geometry.hpp                   Vec2/Vec3, Aabb, Mat4, math helpers
  Polygons.hpp/.cpp              Path2/Paths2, Clipper2 offset/boolean/clip/stitch, simplify
  Mesh.hpp/.cpp                  Mesh, Triangle, RayMesh, transform, SliceAtZ, plane Cut with cap
  MeshIo.hpp/.cpp                STL (binary/ASCII), OBJ, 3MF (miniz + tinyxml2), STL write
  MeshRepair.cpp                 weld, drop degenerate, winding BFS, flip negative parts, fill holes
  Settings.hpp/.cpp              settings storage, groups, override keys, SettingsDelta, Process
  SettingsDefs.cpp               70 setting definitions
  Scene.hpp/.cpp                 Rgb, SceneObject (plate, modifiers, support/seam paint, clone)
  Supports.cpp                   grid, snug, tree organic, tree slim; blocker/enforcer volumes;
                                 painted support regions; support interface roofs
  Slicer.hpp/.cpp                layer grid from per-Z settings, zone splitting, perimeters with
                                 seam control, variable-width thin loop, solid top/bottom,
                                 9 infill patterns, gap fill, ironing, fuzzy skin, scarf flow,
                                 supports + interface, skirt/brim, retraction, ordering
  GCode.hpp/.cpp                 G-code flavours (Duet RRF 3 default), fan on/off, scripts, tokens
  CpuAffinity.hpp/.cpp           reserves logical core 0 for Windows; pins slicing workers to other cores
  DuetClient.hpp/.cpp            RepRapFirmware HTTP API client (connect, send, upload, print, status)
  Profiles.hpp/.cpp              PrinterProfile, ProfileStore (JSON, DefaultDirectory)
  Arranger.hpp/.cpp              shelf nester with 0/90/180/270 rotation
  WorkSession.hpp/.cpp           session state: models, processes, parallel multi-model slice
                                 merge, plates, modifiers, paint, repair, arrange, profile apply
  WorkSession.Project.cpp        project JSON save/open, snapshot/restore, G-code export
src/app/                         desktop app (Qt 6 Widgets + OpenGL 2.0 viewport)
  main.cpp                       CLI parsing, headless slice, Qt GUI start, --screenshot, --self-test
  GL2Api.hpp/.cpp                OpenGL 2.0 function table loaded at run time (no link-time GL calls)
  ViewportGL.hpp/.cpp            OpenGL 2.0 viewport: GLSL 1.20 shaders, VBO batches, camera, picking,
                                 preview cache, tools, HUD overlay, QOpenGLWidget host and offscreen
                                 FBO renderer (Qt offscreen / EGL surfaceless)
  MainWindow.hpp/.cpp            window layout, menus, toolbar (incl. Export), panels, preview,
                                 slicing worker thread, undo/redo, process editing, dialogs, projects,
                                 export, Duet hooks, capturePng, self-test API
  AppStyle.hpp/.cpp              dark theme, panels, buttons, icons style
  Icons.hpp/.cpp                 painted toolbar icons
  SettingsView.hpp/.cpp          setting groups, override editor, quick get/set
  Dialogs.hpp/.cpp               info/confirm, Override, Z-Range, Process Settings, Z-Contour, Cut
  DuetWindow.hpp/.cpp            Duet 3 6HC (SBC) dialog
  PrinterProfileWindow.hpp/.cpp  printer & filament settings editor with save/load profiles
  Layouts.hpp/.cpp               layout comparison view (Simplify3D 6.0, PrusaSlicer, OrcaSlicer, SlicerStudio)
tests/core_tests/main.cpp        console test program (244 checks) for the engine
third_party/                     clipper2 2.0.1, nlohmann/json 3.11.3, miniz 11.0.2, tinyxml2 10.0.0,
                                 cpp-httplib 0.18.7 (vendored, licence texts in NOTICE.md)
examples/                        cube.stl, cube.obj, sphere.stl, table_overhang.stl
resources/                       slicerstudio.ico, generate_icon.py
installer/SlicerStudio.iss       Inno Setup 6 installer (0.2.0)
scripts/build-windows.ps1        Windows build/test/deploy/package script (CMake + Qt 6 + windeployqt)
.github/workflows/windows.yml    Windows x64 CI (self-test on runner, artifacts)
docs/feature-comparison.md       feature status for every requested feature, limits, test coverage
docs/orca-engine-notes.md        OrcaSlicer engine attempt, blockers, missing dependencies
docs/images/                     screenshots (refreshed by CI from the Windows build, OpenGL 2.0 engine)
```

### OpenGL 2.0 viewport engine notes

- Shaders: `#version 120`; vertex shader transforms position/normal with one MVP uniform and
  the model matrix passed as uniforms; fragment shader computes simple directional lighting
  and per-vertex colour. No fixed-function matrix stack or immediate mode.
- Geometry is rebuilt into interleaved VBO batches (position, normal, colour) per frame batch
  set: bed grid, plate border, objects, selection/bounds dashes, preview toolpaths, painted
  regions, modifiers and lines. Dashes use the same world-per-pixel scale as the original
  renderer.
- Picking and tools use CPU ray/mesh math from `src/core`; the GL engine only draws.
- Offscreen rendering (`Viewport::renderOffscreenGL`): creates an FBO texture + depth
  renderbuffer, draws the scene with the same batches and shaders, reads pixels with
  `glReadPixels`, flips the image and lets `MainWindow::capturePng` paint the HUD overlay on
  top. `--screenshot` and `--self-test` therefore use the real OpenGL 2.0 code path.

### Engine design notes

- Mesh slicing uses the even-odd rule on per-triangle Z-plane intersection, then stitches
  segments into closed loops. Plane cut caps with Clipper2 triangulation. Mesh repair fills
  holes with an offset-in/offset-out outline and a Clipper2 cap.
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
| `./build-cpp/SlicerStudioCoreTests` | **Pass: 244 checks, 0 failures** (Linux, g++ 13.3, CMake/Ninja) | engine: slicing, supports, infill, modifiers, paint, repair, Z ranges, scripts, G-code flavours, profiles, snapshots and more |
| `--slice examples/table_overhang.stl --supports tree --z-contour auto --infill 20` | **Pass** (Linux) | 63 layers, 15431 moves, 1.65 m / 4.91 g |
| `--self-test` (offscreen GUI + GL 2.0 render) | **Pass: 21 checks, RESULT: PASS** (Linux, Qt 6 offscreen platform, EGL surfaceless, Mesa llvmpipe GL 4.5 compatibility context, GLSL 1.20 shaders) | load, slice, export, project save/open, preview, undo/redo, heatmap, layouts, profile, four PNG screenshots |
| `--heatmap --screenshot` | **Pass** (Linux) | screenshot with GL 2.0 scene |
| Windows CI workflow (`windows-latest`), run 50792428972 | **Pass** (Windows, 2026-12-21) | CMake + Ninja Release build with MSVC and Qt 6.8.3, core tests, `windeployqt`, PE x64 check, `--slice` smoke test, GUI self-test `RESULT: PASS` with `QT_OPENGL=software`, portable zip, Inno Setup installer, artifact upload, refreshed screenshots |

Windows CI checks the artifact itself: the downloaded `selftest-report.txt` says
`RESULT: PASS` (21 checks) and the Windows `selftest.png` shows the Qt window with the
OpenGL 2.0 scene. `scripts/build-windows.ps1` was not run on a Windows machine; the
workflow is the verified Windows build path.

Not covered: interactive mouse/keyboard use of the dialogs on a Windows desktop, the real
`QOpenGLWidget` path on a desktop display (no X server/GPU in this environment), real
printers, and a real Duet 3 6HC connection.

---

## 7. Known limitations (honest list)

Full list with status for each feature: [docs/feature-comparison.md](docs/feature-comparison.md).

1. **Not built with OrcaSlicer.** The C++ engine is compact, and several features are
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
5. **Windows build** for the C++/Qt port passes in Windows CI (run 50792428972).
   Interactive desktop use on Windows 11 was not tried by hand, and
   `scripts/build-windows.ps1` was not run on a Windows machine.
6. **Duet output** uses generic RRF 3 commands only. The Duet dialog uploads G-code over the
   HTTP API and starts it with `M32`, but it does not call board macros or set pressure
   advance. The Duet `config.g` must already define the axes, heaters and fan. The dialog was
   not tested with a real Duet 3 6HC.
7. **Interactive GUI use** was only checked by the offscreen self-test on Linux and Windows
   CI, not by a person clicking through every dialog. The desktop `QOpenGLWidget` path uses
   the same shaders and batch builder as the verified offscreen path, but it was not viewed
   on a display here.

---

## 8. Licence and notices

SlicerStudio is free software under the **GNU Affero General Public License v3.0 or later**
(`LICENSE`). If you distribute a modified version or run it as a network service, you must
offer the corresponding source under the same licence. Third-party components and their
licences are listed in `NOTICE.md`. Simplify3D, PrusaSlicer and OrcaSlicer names are used
only for comparison; no code or assets from them are included.
