# OrcaSlicer engine - concrete attempt and blockers

Date of attempt: 2026-12-21. Environment: Linux container (Ubuntu 24.04 base), 4 CPU cores,
7 GB RAM, about 8 GB free disk space, non-root user, no display server, network access to
GitHub and NuGet.

Goal: check concretely whether the real **OrcaSlicer** engine can be fetched, configured and
built here, so that SlicerStudio could use it instead of, or next to, its own C# engine.
Result: **it cannot be built in this environment.** This file records what was tried, the
exact errors, the missing dependencies, and what a real Orca engine would add.

No OrcaSlicer code was copied into SlicerStudio. The clone was made in `/tmp` only and is
not part of the project.

## 1. What was run

```bash
git clone --depth 1 --filter=blob:none --sparse https://github.com/SoftFever/OrcaSlicer.git /tmp/orcaslicer
cd /tmp/orcaslicer
git sparse-checkout disable          # fetch the full tree (593 MB); the first sparse checkout was incomplete
git log -1 --format='%H %cd'         # fdafbc2e665aa0f83d5c2bd2e895c1853c92686e  Sun Dec 20 18:18:52 2026 -0600
```

Toolchain present: `cmake 4.5.1`, `ninja 1.13.2`, `g++ (Ubuntu 13.3.0) 13.3.0`,
`pkg-config 1.8.1`, `git`.

Build documentation: `README.md` points to the official wiki
(`https://www.orcaslicer.com/wiki/how_to_build`); the repository carries `build_linux.sh`
(usage: `./build_linux.sh -u` to install system dependencies with sudo, then `./build_linux.sh -dsi`;
`-d` downloads and builds dependencies in `./deps/`).

Configure attempt 1 (first missing package):

```bash
cmake -S . -B /tmp/orca-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSLIC3R_STATIC=OFF
```

```
-- The C compiler identification is GNU 13.3.0
-- The CXX compiler identification is GNU 13.3.0
-- Downloading uv 0.13.7 from https://github.com/astral-sh/uv/releases/download/0.13.7/uv-x86_64-unknown-linux-gnu.tar.gz ...
-- Extracting uv ...
-- SLIC3R_GUI: ON
-- DEP_BUILD_DIR: /tmp/orcaslicer/deps/orca-build (generated automatically and saved to cache)
-- CMAKE_PREFIX_PATH: /tmp/orcaslicer/deps/orca-build/OrcaSlicer_dep/usr/local (generated automatically and saved to cache)
CMake Warning at CMakeLists.txt:526 (message):
  CMAKE_PREFIX_PATH element doesn't exist:
  /tmp/orcaslicer/deps/orca-build/OrcaSlicer_dep/usr/local
-- Found PkgConfig: /usr/bin/pkg-config (found version "1.8.1")
-- Found Threads: TRUE
CMake Error at CMakeLists.txt:576 (find_package):
  Could not find a package configuration file provided by "DBus" ...
CMake Error at .../FindPackageHandleStandardArgs.cmake:290 (message):
  Could NOT find DBus (missing: DBUS_INCLUDE_DIRS DBUS_LIBRARIES)
-- Configuring incomplete, errors occurred!
```

Configure attempt 2 (DBus disabled) reaches the next missing package:

```
CMake Error at CMakeLists.txt:576 (find_package):
  find_package for module DBus called with REQUIRED, but CMAKE_DISABLE_FIND_PACKAGE_DBus is enabled.
CMake Error at CMakeLists.txt:816 (find_package):
  Could NOT find Boost (missing: Boost_INCLUDE_DIR ...)
```

System package install attempt:

```bash
apt-get install -y --no-install-recommends libdbus-1-dev
E: Could not open lock file /var/lib/dpkg/lock-frontend - open (13: Permission denied)
E: Unable to acquire the dpkg frontend lock (...), are you root?

sudo -n true
sudo: The "no new privileges" flag is set, which prevents sudo from running as root.
```

So `./build_linux.sh -u` cannot install the system dependencies here.

## 2. Exact blockers

1. **No root / no sudo.** The container runs as a normal user with `no_new_privs`. `apt-get`
   cannot install anything. `build_linux.sh -u` (the documented first step) needs sudo.
2. **No system development packages.** Checked in `/usr/include`: none of DBus, Boost,
   Eigen3, wxWidgets/GTK3, OpenGL (GL headers), TBB, OpenSSL, CURL, Expat, libpng, GLFW,
   cereal, NLopt are present.
3. **First hard failure:** `find_package(DBus REQUIRED)` at `CMakeLists.txt:576`:
   `Could NOT find DBus (missing: DBUS_INCLUDE_DIRS DBUS_LIBRARIES)`. With DBus disabled,
   the next hard failure is `find_package(Boost 1.83.0 REQUIRED ...)` at `CMakeLists.txt:816`.
4. **Required find_package list** (from `CMakeLists.txt` of commit `fdafbc2e`):
   `PkgConfig`, `Threads`, `DBus`, `Boost 1.83.0` (components: system, filesystem, thread,
   log, log_setup, locale, regex, chrono, atomic, date_time, iostreams, program_options,
   nowide), `Eigen3 5.0.1`, `TBB`, `OpenSSL`, `CURL`, `LibDataChannel` (CONFIG), `ZLIB`,
   `EXPAT 2.10.0`, `PNG`, `OpenGL`, `glfw3`, `cereal`, `NLopt 1.4`, `Python3 3.12.13` (exact
   bundled version), plus wxWidgets/GTK3 for the GUI (`SLIC3R_GUI=ON`) and OpenCASCADE
   (`SLIC3R_CAD=ON`). The tree also contains `deps/` and `deps_src/` (admesh, agg, clipper2,
   libigl, libnest2d, libigl, qhull, OpenVDB builds, ...), normally fetched and compiled by
   `build_linux.sh -d`.
5. **`build_linux.sh -d` dependency superbuild was not started.** It downloads and compiles a
   long list of C++ libraries from source into `deps/orca-build`; it needs the system
   packages from step 1 first (`-u` runs before `-d` in the documented workflow) and would
   take far longer than the available command time and disk (about 8 GB free, 7 GB RAM).
6. **Resources.** 4 cores, 7 GB RAM, about 8 GB free disk. A full OrcaSlicer release build
   (libslic3r + slic3r GUI + wxWidgets + deps) typically needs 16 GB+ RAM for linking and
   tens of GB of disk; it is not realistic in this container even with root.
7. **Integration cost (after a successful build).** OrcaSlicer is C++ with its own GUI. To
   use it from SlicerStudio (C#) one would need: a native `libslic3r` build used headless, a
   C ABI wrapper, P/Invoke bindings, marshalling of meshes, config keys (Orca's config
   system), 3MF/AMF/STEP handling and G-code output; or crop the app to Orca's C++ CLI. The
   engine is AGPL-3.0 (same family as SlicerStudio), so shipping it requires shipping its
   complete corresponding source and notices, and the build would move from "one .NET SDK" to
   a C++ toolchain plus prebuilt native binaries per platform.

What would unblock it: a Linux builder with root (or a prepared image with the OrcaSlicer
build dependencies from the wiki / `build_linux.sh -u`), 16+ GB RAM, 40+ GB free disk, and
hours of build time; or use the official OrcaSlicer release binaries. Neither is available
here.

## 3. What a real Orca engine would add

- **Arachne variable-width wall generator** (perimeter width adapts to thin geometry; fewer
  gaps, better thin walls) instead of fixed-width perimeters with a partial thin loop.
- **Mature thin-wall / gap fill** that closes every remaining slit between walls and infill.
- **Robust polygon pipeline** (Clipper2/Boost.Geometry based, with millions of real-world
  models behind it) and better slicing robustness on non-manifold / self-intersecting meshes.
- **Real organic tree supports** (branch collision with the model, tip ramps, interface
  layers, tree slim/strong/hybrid variants, paint-on supports that drive the tree directly).
- **Rich infill library** (3D honeycomb, gyroid, lighting, adaptive cubic, cross hatch,
  support cubic, ...) with real physical behaviour per pattern.
- **True multi-material / multi-extruder support**, prime towers, wipe tower, tool changes.
- **Seam placement and painting** with alignment to sharp corners, scarf seams with real Z
  slope, and seam gap control.
- **Fuzzy skin, ironing, top-surface threshold, bridge flow** modelled on PrusaSlicer/Orca
  code paths that have been tuned on many printers.
- **Pressure advance / input shaping, per-feature overrides, calibration generators**
  (flow, pressure advance, temperature, retraction, tolerance).
- **Printer/filament/process profile libraries** and 3MF project read/write in Orca format.
- **Speed**: multi-threaded C++ slicing of large models.

SlicerStudio's own C# engine implements reduced versions of several of these (see
`docs/feature-comparison.md`); the list above is what the real engine would replace.

## 4. Current position

SlicerStudio keeps its own C# engine. `docs/feature-comparison.md` marks each feature as
Done / Partial / Missing / Unverified, and the README says clearly that the app is not built
with OrcaSlicer.
