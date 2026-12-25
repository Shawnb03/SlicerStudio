// SlicerStudio - scene objects shared between the GUI panels and the viewport
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Scene.hpp"

namespace ss {

Aabb ModifierVolume::worldBounds(const Mat4& parentWorld) const {
    return MeshOps::transform(mesh, parentWorld * matrix()).bounds();
}

Aabb SceneObject::localBounds() const { return mesh.bounds(); }

Aabb SceneObject::worldBounds() const { return MeshOps::transform(mesh, matrix()).bounds(); }

std::vector<ModifierVolume> SceneObject::worldModifiers() const {
    std::vector<ModifierVolume> list;
    Mat4 m = matrix();
    for (const auto& v : modifiers) {
        ModifierVolume c = v.clone();
        c.mesh = MeshOps::transform(v.mesh, m * v.matrix());
        c.position = Vec3();
        c.rotation = Vec3();
        c.scale = Vec3(1, 1, 1);
        list.push_back(std::move(c));
    }
    return list;
}

std::vector<PaintRegion> SceneObject::worldSupportPaints() const {
    std::vector<PaintRegion> list;
    if (supportPaints.empty()) return list;
    Mat4 m = matrix();
    for (const auto& sp : supportPaints) {
        if (sp.points.empty()) continue;
        PaintRegion pr;
        pr.blocker = sp.blocker;
        pr.radius = sp.radius;
        const bool hasZ = sp.zs.size() == sp.points.size();
        for (size_t i = 0; i < sp.points.size(); ++i) {
            const Vec2& p = sp.points[i];
            const bool bedHit = hasZ && sp.zs[i] < -0.5;
            Vec3 w = m.apply(Vec3(p.x, p.y, bedHit ? 0.0 : (hasZ ? sp.zs[i] : 0.0)));
            pr.points.emplace_back(w.x, w.y);
            if (hasZ) pr.worldZ.push_back(bedHit ? -1.0 : w.z);
        }
        list.push_back(std::move(pr));
    }
    return list;
}

std::vector<Vec2> SceneObject::worldSeamPaints() const {
    std::vector<Vec2> list;
    if (seamPaints.empty()) return list;
    Mat4 m = matrix();
    for (const auto& p : seamPaints) {
        Vec3 w = m.apply(Vec3(p.x, p.y, 0));
        list.emplace_back(w.x, w.y);
    }
    return list;
}

std::vector<MaterialPaint> SceneObject::worldMaterialPaints() const {
    std::vector<MaterialPaint> list;
    if (materialPaints.empty()) return list;
    Mat4 m = matrix();
    for (const auto& mp : materialPaints) {
        if (mp.points.empty()) continue;
        MaterialPaint w;
        w.tool = mp.tool;
        w.radius = mp.radius;
        for (const auto& p : mp.points) {
            Vec3 q = m.apply(Vec3(p.x, p.y, 0));
            w.points.emplace_back(q.x, q.y);
        }
        list.push_back(std::move(w));
    }
    return list;
}

void SceneObject::placeOnBed() {
    if (mesh.empty()) return;
    Aabb b = worldBounds();
    if (!b.valid()) return;
    position.z -= b.min.z;
}

void SceneObject::centerOnBed() {
    if (mesh.empty()) return;
    Aabb b = worldBounds();
    if (!b.valid()) return;
    Vec3 c = b.center();
    position.x -= c.x;
    position.y -= c.y;
}

SceneObject SceneObject::clone() const {
    SceneObject o;
    o.name = name;
    o.filePath = filePath;
    o.mesh = mesh.clone();
    o.position = position;
    o.rotation = rotation;
    o.scale = scale;
    o.visible = visible;
    o.processIndex = processIndex;
    o.overrides = overrides.clone();
    o.color = color;
    o.plateIndex = plateIndex;
    for (const auto& m : modifiers) o.modifiers.push_back(m.clone());
    for (const auto& sp : supportPaints) o.supportPaints.push_back(sp.clone());
    o.seamPaints = seamPaints;
    o.extruder = extruder;
    for (const auto& mp : materialPaints) o.materialPaints.push_back(mp.clone());
    return o;
}

} // namespace ss
