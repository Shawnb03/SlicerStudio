// SlicerStudio - extruded stroke-font text (embossed text geometry)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Mesh.hpp"

#include <string>

namespace ss {
namespace TextEmboss {

// Builds raised (embossed) text as a triangle mesh: every stroke of a built-in
// vector font becomes an extruded bar from z = 0 to z = depthMm. The text is
// centred at (0, 0) in XY. Uppercase and lowercase letters, digits and the
// symbols - _ . / : are supported; other characters are drawn as a space.
// Returns an empty mesh for blank text or invalid sizes.
Mesh create(const std::string& text, double charHeightMm, double depthMm, double strokeWidthMm);

} // namespace TextEmboss
} // namespace ss
