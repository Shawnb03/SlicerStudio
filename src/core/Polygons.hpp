// SlicerStudio - 2D polygon helpers (offsets, booleans, clipping, stitching) on top of Clipper2
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Geometry.hpp"
#include <utility>
#include <vector>

namespace ss {

using Path2 = std::vector<Vec2>;
using Paths2 = std::vector<Path2>;

namespace Polygons {

double signedArea(const Path2& p);
double pathArea(const Path2& p);
double pathsArea(const Paths2& ps);
double pathLength(const Path2& p, bool closed);

Paths2 unite(const Paths2& input);
// Positive delta grows the outline, negative delta shrinks it.
Paths2 offset(const Paths2& input, double delta, bool roundJoin = true);
// Buffers open paths (lines) into closed outlines around the stroke, with round ends.
Paths2 offsetOpen(const Paths2& input, double delta);
Paths2 intersect(const Paths2& subject, const Paths2& clip);
Paths2 difference(const Paths2& subject, const Paths2& clip);

// Clips a straight open line against closed outlines (even-odd rule).
Paths2 clipLine(Vec2 a, Vec2 b, const Paths2& clipOutlines);

Path2 simplify(const Path2& p, double minDist = 0.001);
Paths2 simplify(const Paths2& ps, double minDist = 0.001);

Paths2 rotate(const Paths2& ps, Vec2 origin, double degrees);

bool bounds(const Paths2& ps, Vec2& minPt, Vec2& maxPt);
bool pointInPaths(const Paths2& outline, Vec2 p);

// Joins unordered 2D segments into closed loops. Chains that do not close are dropped.
Paths2 stitchSegments(const std::vector<std::pair<Vec2, Vec2>>& segments, double maxGap = 0.05);

} // namespace Polygons
} // namespace ss
