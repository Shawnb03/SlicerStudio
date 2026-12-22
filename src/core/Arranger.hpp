// SlicerStudio - real nesting arrange for models on the bed
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Scene.hpp"

#include <string>
#include <vector>

namespace ss {

// Places objects on the bed with a shelf nester.
namespace Arranger {

struct Placement {
    SceneObject* object = nullptr;
    double rotationZ = 0;       // degrees added to the object's own Z rotation
    double x = 0, y = 0;        // new bed position (bed centre = 0,0)
    double width = 0, depth = 0; // footprint after rotation
    double minX = 0, minY = 0, maxX = 0, maxY = 0; // placed footprint (world)
    bool placed = false;       // true when the object fits on the bed
};

std::vector<Placement> arrange(const std::vector<SceneObject*>& objects, double bedX, double bedY, double gap = 5.0);
std::string describe(const std::vector<Placement>& placements, double bedX, double bedY);

} // namespace Arranger
} // namespace ss
