// SlicerStudio - .gcode.3mf export (3MF archive that contains the sliced G-code)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Settings.hpp"

#include <string>

namespace ss {
namespace GCode3mf {

// Builds the .gcode.3mf archive bytes in memory. Returns an empty string on failure.
std::string makeZipBytes(const std::string& gcode, const Settings& s, const std::string& modelName);

// Writes the .gcode.3mf archive to path.
bool write(const std::string& gcode, const Settings& s, const std::string& modelName, const std::string& path);

} // namespace GCode3mf
} // namespace ss
