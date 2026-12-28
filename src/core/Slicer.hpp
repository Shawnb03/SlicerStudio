// SlicerStudio - slicing engine
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Geometry.hpp"
#include "Mesh.hpp"
#include "Scene.hpp"
#include "Settings.hpp"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace ss {

struct LayerInfo {
    int index = 0;
    double z = 0;      // top Z of the layer
    double height = 0; // layer thickness
};

struct ToolMove {
    Vec3 from, to;
    double speed = 0;     // mm/s
    double extrusion = 0; // mm of filament: > 0 extrude, < 0 retract, 0 no filament move
    Feature feature = Feature::Travel;
    int layer = 0;
    int tool = 0;         // extruder / tool index 0..15
};

struct FeatureStats {
    double timeSeconds = 0;
    double filamentMm = 0;
};

struct SliceStats {
    double timeSeconds = 0;
    double filamentMm = 0;
    double filamentGrams = 0;
    int moves = 0;
    int layers = 0;
    std::array<FeatureStats, FEATURE_COUNT> byFeature{};
};

struct SliceResult {
    bool ok = false;
    std::string error;
    std::vector<ToolMove> moves;
    std::vector<LayerInfo> layers;
    SliceStats stats;
    std::vector<std::string> warnings;
    std::vector<Feature> featureOrder;
    Settings used;
    // Raw G-code from an external engine (PrusaSlicer). Empty for the built-in engine.
    std::string gcode;
};

namespace Supports {
std::vector<Paths2> generate(const Mesh& mesh, const Settings& s, const std::vector<double>& layerZ,
    const std::vector<double>& layerH, const std::vector<Paths2>& modelContours,
    const std::vector<ModifierVolume>* modifiers = nullptr, const std::vector<PaintRegion>* paints = nullptr);
bool isTree(const Settings& s);
int supportTypeIndex(const Settings& s);
std::string supportTypeName(const Settings& s);
bool pointInPaths(const Paths2& outline, Vec2 p);
} // namespace Supports

namespace Slicer {
constexpr const char* VERSION = "0.2.0";

std::vector<LayerInfo> computeLayers(const Mesh& mesh, const Settings& s,
    const std::vector<ZRangeOverride>* zRanges = nullptr);

SliceResult sliceMesh(const Mesh& meshIn, const Settings& settingsIn,
    const std::vector<ZRangeOverride>* zRanges = nullptr,
    std::function<void(int, int)> progress = nullptr,
    const std::vector<ModifierVolume>* modifiers = nullptr,
    const std::vector<PaintRegion>* supportPaints = nullptr,
    const std::vector<Vec2>* seamPaintWorld = nullptr,
    int tool = 0);

void finalizeStats(SliceStats& stats, const Settings& settings);
std::string formatDuration(double seconds);
std::string formatFilament(double mm);
} // namespace Slicer

// Machine simulation helper: interpolated toolhead position at a time along the sliced moves.
namespace Simulation {
double totalTime(const SliceResult& result);
Vec3 toolheadPosition(const SliceResult& result, double timeSeconds);
} // namespace Simulation

} // namespace ss
