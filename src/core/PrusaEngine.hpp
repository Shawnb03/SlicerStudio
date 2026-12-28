// SlicerStudio - PrusaSlicer engine adapter (runs prusa-slicer-console.exe)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Slicer.hpp"
#include "Settings.hpp"

#include <string>

namespace ss {

// Runs the real PrusaSlicer engine (libslic3r) through its console tool.
// SlicerStudio writes an STL + a PrusaSlicer INI built from our Settings, runs
//   prusa-slicer-console.exe --export-gcode --load config.ini -o out.gcode model.stl
// and parses the G-code back into a SliceResult for the preview.
namespace PrusaEngine {

// Environment variable that points to prusa-slicer-console.exe (or prusa-slicer-console on Linux).
constexpr const char* ENV_VAR = "SLICERSTUDIO_PRUSA_CONSOLE";

// Resolved path of the console tool. Empty if it is not found.
std::string consolePath();
bool available();

// PrusaSlicer configuration (key = value lines) mapped from our process settings.
std::string buildConfigIni(const Settings& s);

// Parses PrusaSlicer G-code into moves, layers and stats. Returns false only when the
// G-code has no G0/G1 moves.
bool parseGcode(const std::string& gcode, const Settings& s, SliceResult& out);

// Slices a world-space mesh with the PrusaSlicer console tool. out.gcode holds the raw G-code.
bool sliceMesh(const Mesh& worldMesh, const Settings& s, SliceResult& out, std::string* error = nullptr);

} // namespace PrusaEngine
} // namespace ss
