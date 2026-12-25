// SlicerStudio - scene objects shared between the GUI panels and the viewport
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Geometry.hpp"
#include "Mesh.hpp"
#include "Settings.hpp"

#include <string>
#include <vector>

namespace ss {

struct Rgb {
    unsigned char r = 0, g = 0, b = 0;
    Rgb() = default;
    Rgb(unsigned char r_, unsigned char g_, unsigned char b_) : r(r_), g(g_), b(b_) {}
};

enum class ModifierKind {
    Settings = 0,
    SupportBlocker = 1,
    SupportEnforcer = 2,
};

// A modifier mesh that belongs to one model (settings modifier, support blocker or support enforcer).
struct ModifierVolume {
    std::string name = "Modifier";
    ModifierKind kind = ModifierKind::Settings;
    Mesh mesh;
    Vec3 position, rotation;
    Vec3 scale{1, 1, 1};
    SettingsDelta overrides;

    Mat4 matrix() const { return Mat4::translation(position) * Mat4::rotationEuler(rotation) * Mat4::scaling(scale); }
    Aabb worldBounds(const Mat4& parentWorld) const;
    ModifierVolume clone() const {
        ModifierVolume v;
        v.name = name; v.kind = kind; v.mesh = mesh.clone(); v.position = position;
        v.rotation = rotation; v.scale = scale; v.overrides = overrides.clone();
        return v;
    }
};

// A painted support stroke: a set of local points with a brush radius and the local
// Z height of the surface under each point. Enforcer (add) or blocker (remove).
struct SupportPaint {
    bool blocker = false;
    double radius = 2.5;
    std::vector<Vec2> points;
    std::vector<double> zs;
    SupportPaint clone() const {
        SupportPaint p;
        p.blocker = blocker; p.radius = radius; p.points = points; p.zs = zs;
        return p;
    }
};

// A support paint stroke converted to world coordinates for the support generator.
struct PaintRegion {
    bool blocker = false;
    double radius = 2.5;
    std::vector<Vec2> points;
    std::vector<double> worldZ;
};

// A painted multi-material stroke: tool index (0..15) and a stroke of XY points.
struct MaterialPaint {
    int tool = 0;
    double radius = 2.5;
    std::vector<Vec2> points;
    MaterialPaint clone() const { MaterialPaint p; p.tool = tool; p.radius = radius; p.points = points; return p; }
};

struct SceneObject {
    std::string name;
    std::string filePath;
    Mesh mesh;
    Vec3 position, rotation;
    Vec3 scale{1, 1, 1};
    bool visible = true;
    int processIndex = -1;
    SettingsDelta overrides;
    Rgb color{120, 170, 230};
    int plateIndex = 0;
    std::vector<ModifierVolume> modifiers;
    std::vector<SupportPaint> supportPaints;
    std::vector<Vec2> seamPaints;
    int extruder = 0;
    std::vector<MaterialPaint> materialPaints;

    Mat4 matrix() const { return Mat4::translation(position) * Mat4::rotationEuler(rotation) * Mat4::scaling(scale); }
    Aabb localBounds() const;
    Aabb worldBounds() const;
    std::vector<ModifierVolume> worldModifiers() const;
    std::vector<PaintRegion> worldSupportPaints() const;
    std::vector<Vec2> worldSeamPaints() const;
    std::vector<MaterialPaint> worldMaterialPaints() const;
    void placeOnBed();
    void centerOnBed();
    SceneObject clone() const;
};

} // namespace ss
