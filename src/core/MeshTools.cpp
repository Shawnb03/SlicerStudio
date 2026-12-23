// SlicerStudio - extra mesh tools: place on face, vertex-clustering reduction, connector dowel pins
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Mesh.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <vector>

namespace ss {
namespace MeshOps {

namespace {

Vec3 triangleNormal(const Mesh& mesh, const Triangle& t) {
    Vec3 a = mesh.vertices[t.a];
    Vec3 b = mesh.vertices[t.b];
    Vec3 c = mesh.vertices[t.c];
    return (b - a).cross(c - a);
}

// One closed cylinder with the given axis, centred at `centre`.
Mesh makeCylinder(Vec3 centre, Vec3 axisIn, double radius, double length, int sides) {
    Mesh m;
    Vec3 axis = axisIn.normalized();
    if (axis.length() < 1e-9) axis = Vec3(0, 0, 1);
    radius = std::max(0.05, radius);
    length = std::max(0.1, length);
    // Pick a vector perpendicular to the axis.
    Vec3 helper = std::abs(axis.x) < 0.9 ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
    Vec3 u = helper - axis * helper.dot(axis);
    if (u.length() < 1e-9) u = Vec3(1, 0, 0);
    u = u.normalized();
    Vec3 v = axis.cross(u).normalized(); // u x v = axis

    int n = std::max(3, sides);
    Vec3 half = axis * (length * 0.5);
    int bottomBase = 0;
    int topBase = n;
    int centreBottom = 2 * n;
    int centreTop = 2 * n + 1;
    m.vertices.reserve((size_t)(2 * n + 2));
    for (int k = 0; k < n; ++k) {
        double a = 2.0 * Math::PI * (double)k / (double)n;
        Vec3 off = u * (radius * std::cos(a)) + v * (radius * std::sin(a));
        m.vertices.push_back(centre - half + off);
    }
    for (int k = 0; k < n; ++k) {
        double a = 2.0 * Math::PI * (double)k / (double)n;
        Vec3 off = u * (radius * std::cos(a)) + v * (radius * std::sin(a));
        m.vertices.push_back(centre + half + off);
    }
    m.vertices.push_back(centre - half);
    m.vertices.push_back(centre + half);

    for (int k = 0; k < n; ++k) {
        int k1 = (k + 1) % n;
        int b0 = bottomBase + k, b1 = bottomBase + k1;
        int t0 = topBase + k, t1 = topBase + k1;
        // Side (outward normal): b0 -> b1 -> t1 and b0 -> t1 -> t0.
        m.triangles.emplace_back(b0, b1, t1);
        m.triangles.emplace_back(b0, t1, t0);
        // Top cap: outward normal +axis.
        m.triangles.emplace_back(centreTop, t0, t1);
        // Bottom cap: outward normal -axis.
        m.triangles.emplace_back(centreBottom, b1, b0);
    }
    return m;
}

// Vertex-clustering pass with a fixed cell size. Returns a mesh with unused vertices removed.
Mesh clusterMesh(const Mesh& mesh, double cellSize) {
    Mesh out;
    if (mesh.triangles.empty() || cellSize <= 0.0) return mesh;
    std::map<std::tuple<long long, long long, long long>, int> cells;
    std::vector<int> remap(mesh.vertices.size(), -1);
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        const Vec3& p = mesh.vertices[i];
        auto key = std::make_tuple((long long)std::floor(p.x / cellSize),
                                   (long long)std::floor(p.y / cellSize),
                                   (long long)std::floor(p.z / cellSize));
        auto it = cells.find(key);
        if (it == cells.end()) {
            int idx = (int)out.vertices.size();
            cells.emplace(key, idx);
            out.vertices.push_back(p);
            remap[i] = idx;
        } else {
            remap[i] = it->second;
        }
    }
    out.triangles.reserve(mesh.triangles.size());
    for (const auto& t : mesh.triangles) {
        if (t.a < 0 || t.b < 0 || t.c < 0) continue;
        if (t.a >= (int)remap.size() || t.b >= (int)remap.size() || t.c >= (int)remap.size()) continue;
        int a = remap[(size_t)t.a], b = remap[(size_t)t.b], c = remap[(size_t)t.c];
        if (a == b || b == c || a == c) continue;
        Vec3 pa = out.vertices[(size_t)a];
        Vec3 pb = out.vertices[(size_t)b];
        Vec3 pc = out.vertices[(size_t)c];
        Vec3 n = (pb - pa).cross(pc - pa);
        if (n.lengthSq() < 1e-24) continue;
        out.triangles.emplace_back(a, b, c);
    }
    // Compact: drop vertices that no surviving triangle uses.
    std::vector<int> used(out.vertices.size(), 0);
    for (const auto& t : out.triangles) {
        used[(size_t)t.a] = 1;
        used[(size_t)t.b] = 1;
        used[(size_t)t.c] = 1;
    }
    Mesh compact;
    std::vector<int> newIndex(out.vertices.size(), -1);
    for (size_t i = 0; i < out.vertices.size(); ++i) {
        if (!used[i]) continue;
        newIndex[i] = (int)compact.vertices.size();
        compact.vertices.push_back(out.vertices[i]);
    }
    for (const auto& t : out.triangles)
        compact.triangles.emplace_back(newIndex[(size_t)t.a], newIndex[(size_t)t.b], newIndex[(size_t)t.c]);
    return compact;
}

} // namespace

// Rotates the mesh so the chosen triangle faces down, then rests it on Z = 0 centred on the
// XY origin.
Mesh placeOnFace(const Mesh& mesh, int faceIndex) {
    if (mesh.empty() || faceIndex < 0 || faceIndex >= (int)mesh.triangles.size()) return mesh;
    const Triangle& tri = mesh.triangles[(size_t)faceIndex];
    Vec3 nRaw = triangleNormal(mesh, tri);
    if (nRaw.length() < 1e-12) return mesh;
    Vec3 n = nRaw.normalized();
    Vec3 target(0, 0, -1);
    double d = Math::clamp(n.dot(target), -1.0, 1.0);
    Mat4 r;
    if (d > 1.0 - 1e-9) {
        // Already facing down.
    } else if (d < -1.0 + 1e-9) {
        // Facing up: rotate 180 degrees about the X axis.
        r = Mat4::rotationAxis(Vec3(1, 0, 0), 180.0);
    } else {
        Vec3 axis = n.cross(target);
        double angle = std::acos(d) * 180.0 / Math::PI;
        r = Mat4::rotationAxis(axis, angle);
    }
    Vec3 centroid = (mesh.vertices[(size_t)tri.a] + mesh.vertices[(size_t)tri.b] + mesh.vertices[(size_t)tri.c]) / 3.0;
    Vec3 rotatedCentroid = r.apply(centroid);
    Mat4 toOrigin = Mat4::translation(-rotatedCentroid);
    Mesh out = transform(mesh, toOrigin * r);
    Aabb b = out.bounds();
    if (b.valid()) {
        Vec3 c = b.center();
        Vec3 shift(-c.x, -c.y, -b.min.z);
        out = transform(out, Mat4::translation(shift));
    }
    return out;
}

Mesh reduce(const Mesh& mesh, double ratio) {
    if (mesh.empty()) return mesh;
    ratio = Math::clamp(ratio, 0.05, 1.0);
    if (ratio >= 0.999) return mesh;
    int inputTris = (int)mesh.triangles.size();
    if (inputTris <= 4) return mesh;
    int target = std::max(4, (int)std::floor(ratio * (double)inputTris));
    Aabb b = mesh.bounds();
    if (!b.valid()) return mesh;
    Vec3 size = b.size();
    double diagonal = std::sqrt(size.x * size.x + size.y * size.y + size.z * size.z);
    if (diagonal < 1e-9) return mesh;

    Mesh bestValid;
    Mesh bestAbove;
    int bestAboveTris = inputTris + 1;
    double lo = 0.0, hi = diagonal * 0.5;
    for (int iter = 0; iter < 28; ++iter) {
        double cell = (lo + hi) * 0.5;
        if (cell < 1e-9) break;
        Mesh cand = clusterMesh(mesh, cell);
        int n = (int)cand.triangles.size();
        if (n == 0) {
            // Too coarse: try smaller cells (lower half of the range).
            hi = cell;
            continue;
        }
        if (n <= target) {
            bestValid = std::move(cand);
            hi = cell;
        } else {
            if (n < bestAboveTris && n <= (int)(target * 1.9) + 4) {
                bestAboveTris = n;
                bestAbove = std::move(cand);
            }
            lo = cell;
        }
    }
    if (!bestValid.triangles.empty()) return bestValid;
    if (!bestAbove.triangles.empty()) return bestAbove;
    // Last resort: slightly smaller cell than the last successful probe.
    Mesh fallback = clusterMesh(mesh, std::max(1e-6, hi > 0.0 ? hi : diagonal * 0.02));
    if (!fallback.triangles.empty()) return fallback;
    return mesh;
}

Mesh dowelPins(const Aabb& bounds, Vec3 planePoint, Vec3 planeNormal, int count, double diameter, double length) {
    Mesh out;
    Vec3 axis = planeNormal.normalized();
    if (axis.length() < 1e-9) axis = Vec3(0, 0, 1);
    count = std::clamp(count, 1, 8);
    double radius = std::max(0.1, diameter * 0.5);
    double pinLength = std::max(0.5, length);

    // Centre of the plane slice through the bounds: project the bounds centre onto the plane.
    Vec3 c = bounds.valid() ? bounds.center() : Vec3(0, 0, 0);
    Vec3 onPlane = planePoint;
    if (bounds.valid()) {
        double t = (c - planePoint).dot(axis);
        onPlane = c - axis * t;
    }

    Vec3 helper = std::abs(axis.x) < 0.9 ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
    Vec3 u = (helper - axis * helper.dot(axis)).normalized();
    if (u.length() < 1e-9) u = Vec3(1, 0, 0);
    Vec3 v = axis.cross(u).normalized();

    Vec3 size = bounds.valid() ? bounds.size() : Vec3(40, 40, 40);
    double minExtent = std::max(1.0, std::min(size.x, std::min(size.y, size.z)));
    double ringRadius = std::min(minExtent * 0.3, 30.0);
    ringRadius = std::max(ringRadius, radius * 2.5);
    for (int i = 0; i < count; ++i) {
        Vec3 offset(0, 0, 0);
        if (count > 1) {
            double a = 2.0 * Math::PI * (double)i / (double)count;
            offset = u * (ringRadius * std::cos(a)) + v * (ringRadius * std::sin(a));
        }
        out.append(makeCylinder(onPlane + offset, axis, radius, pinLength, 16));
    }
    return out;
}

} // namespace MeshOps
} // namespace ss
