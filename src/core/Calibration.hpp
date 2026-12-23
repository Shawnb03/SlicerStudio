// SlicerStudio - calibration G-code generators (first layer, temperature, flow, retraction,
// pressure advance, input shaping)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Settings.hpp"

#include <string>
#include <vector>

namespace ss {
namespace Calibration {

// Names of the built-in calibration generators.
std::vector<std::string> types();

// Returns a complete G-code program for the calibration type and the printer in s.
// Unknown types return an empty string.
std::string generate(const std::string& type, const Settings& s);

// Writes generate(type, s) to path. Returns false on an unknown type or write error.
bool save(const std::string& type, const Settings& s, const std::string& path);

} // namespace Calibration
} // namespace ss
