# NOTICE

SlicerStudio — desktop 3D printing slicer for Windows 11 (64-bit).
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

All third-party components are consumed as NuGet packages (restored at build time); the
repository does not vendor their source code. The packages are listed here for attribution.

| Component | Version | Licence | Notes |
| --- | --- | --- | --- |
| Avalonia, Avalonia.Desktop, Avalonia.Themes.Fluent, Avalonia.Fonts.Inter, Avalonia.Headless, Avalonia.Skia | 11.3.24 | MIT | Cross-platform UI framework used for the window, panels, dialogs and input handling |
| Clipper2 | 2.0.0 | Boost Software License 1.0 | 2D polygon offsetting, boolean operations, triangulation (`SlicerStudio.Core`) |
| SkiaSharp, HarfBuzzSharp (dependencies of Avalonia.Skia) | as resolved by NuGet | MIT | 2D rendering and text shaping for the window |
| Inter font (Avalonia.Fonts.Inter) | as resolved by NuGet | SIL Open Font License 1.1 | Default UI font, embedded by the package |
| .NET runtime and libraries (Microsoft.NETCore.App, Microsoft.WindowsDesktop.App-free runtime pack for `win-x64`) | 10.x | MIT | Runtime included in the self-contained portable build and installer |

The license text of each NuGet package is inside its package (`.nupkg`) in the NuGet cache
and on the package's project page. A self-contained `win-x64` build also includes the
`.NET` runtime files; their licence and third-party notices are in `SlicerStudio.exe`'s
`*.deps.json` dependency list and the corresponding packages.

## Build tools (not distributed with the source)

- .NET SDK 10 (MIT) — needed to build and test
- Inno Setup 6 (Inno Setup licence) — needed for the installer
- GitHub Actions `actions/checkout`, `actions/setup-dotnet`, `actions/upload-artifact` (MIT) in CI
- Python 3 (PSF licence) — optional, only used by `resources/generate_icon.py`
