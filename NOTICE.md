# NOTICE

SlicerStudio — desktop 3D printing slicer for Windows 11 (64-bit), written in C++20 with Qt 6
and an OpenGL 2.0 viewport engine.
Copyright (C) 2026 Shawn Buie and SlicerStudio contributors.

SlicerStudio is free software: you can redistribute it and/or modify it under the terms of
the GNU Affero General Public License as published by the Free Software Foundation, either
version 3 of the License, or (at your option) any later version. See `LICENSE`.

## Relationship to other slicers

SlicerStudio is an independent implementation. It does **not** contain code or assets from
Simplify3D (proprietary). It is not affiliated with or endorsed by Simplify3D, Prusa Research
(PrusaSlicer) or OrcaSlicer. Feature names and GUI conventions of those products are
mentioned only for comparison (see `docs/feature-comparison.md`).

SlicerStudio does **not** include source code from OrcaSlicer, PrusaSlicer or Bambu Studio.
All slicing code in `src/` was written for this project. If future versions integrate
OrcaSlicer/PrusaSlicer code (AGPL-3.0), their copyright notices and licence files must be
kept and the combined source must stay under AGPL-3.0.

## Third-party components

### Vendored source (in `third_party/`)

| Component | Version | Licence | Notes |
| --- | --- | --- | --- |
| Clipper2 | 2.0.1 | Boost Software License 1.0 | 2D polygon offsetting, boolean operations, triangulation (`third_party/clipper2`) |
| nlohmann/json | 3.11.3 | MIT | JSON parsing for project files and printer profiles (`third_party/nlohmann/json.hpp`) |
| miniz | 11.0.2 | MIT | ZIP reading for 3MF files (`third_party/miniz`) |
| TinyXML-2 | 10.0.0 | zlib licence | XML parsing for 3MF files (`third_party/tinyxml2`) |
| cpp-httplib | 0.18.7 | MIT | HTTP client for the Duet 3 6HC RepRapFirmware API (`third_party/httplib/httplib.h`) |

The licence text of each vendored component is in its source file header and in the
component's `LICENSE` file in `third_party/` (where included).

### Qt 6 (linked at build time, deployed as DLLs)

Qt 6 Core, Gui, Widgets, OpenGL, OpenGLWidgets — **GNU Lesser General Public License v3
(LGPLv3)**, or commercial licence. Qt is dynamically linked (DLLs placed next to
`SlicerStudio.exe` by `windeployqt`). Qt licence texts and third-party notices are in the Qt
installation (`Licenses/` folder) and must be included with any binary distribution of the
app. Qt's `opengl32sw.dll` (Mesa llvmpipe, MIT-style Mesa licence) is a software OpenGL
fallback deployed by `windeployqt` on Windows.

### Runtime components

| Component | Licence | Notes |
| --- | --- | --- |
| OpenGL 2.0 driver (`opengl32.dll` / GPU driver, or `opengl32sw.dll` / Mesa llvmpipe) | System / driver vendor, Mesa licence for llvmpipe | Provided by the operating system or the graphics driver; not shipped by SlicerStudio except the Qt software fallback |
| MSVC C++ runtime (`vcruntime140.dll`, `msvcp140.dll` on Windows) | Microsoft redistributable | Deployed by `windeployqt` when needed |

## Build tools (not distributed with the source)

- CMake (BSD-3-Clause), Ninja (Apache-2.0), MSVC 2022 / g++ (compiler licences)
- Qt 6 SDK (LGPLv3 or commercial) — headers and CMake config needed to build
- Inno Setup 6 (Inno Setup licence) — needed for the installer
- GitHub Actions `actions/checkout`, `jurplel/install-qt-action`, `ilammy/msvc-dev-cmd`,
  `actions/upload-artifact` (MIT) in CI
- Python 3 (PSF licence) — optional, only used by `resources/generate_icon.py`
