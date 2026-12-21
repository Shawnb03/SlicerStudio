// SlicerStudio - triangle mesh and mesh operations (bounds, ray cast, slicing, cut with cap)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Mesh.hpp"

#include "clipper2/clipper.h"
#include "clipper2/clipper.triangulation.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <vector>

namespace ss {

// ---------------------------------------------------------------------------------------
// Mesh

Aabb Mesh::bounds() const {
    Aabb b = Aabb::empty();
    for (const auto& v : vertices) b.expand(v);
    return b;
}

void Mesh::append(const Mesh& other) {
    int baseIndex = (int)vertices.size();
    vertices.insert(vertices.end(), other.vertices.begin(), other.vertices.end());
    for (const auto& t : other.triangles)
        triangles.emplace_back(t.a + baseIndex, t.b + baseIndex, t.c + baseIndex);
}

void Mesh::appendTransformed(const Mesh& other, const Mat4& m) {
    int baseIndex = (int)vertices.size();
    for (const auto& v : other.vertices) vertices.push_back(m.apply(v));
    for (const auto& t : other.triangles)
        triangles.emplace_back(t.a + baseIndex, t.b + baseIndex, t.c + baseIndex);
}

// ---------------------------------------------------------------------------------------
// MeshOps

namespace MeshOps {

namespace {
double csRound(double x) { return std::nearbyint(x); }
} // namespace

Mesh transform(const Mesh& mesh, const Mat4& m) {
    Mesh r;
    r.vertices.reserve(mesh.vertices.size());
    for (const auto& v : mesh.vertices) r.vertices.push_back(m.apply(v));
    r.triangles = mesh.triangles;
    // A mirroring transform flips triangle orientation; restore outward winding.
    if (m.determinant3() < 0)
        for (auto& t : r.triangles) std::swap(t.b, t.c);
    return r;
}

bool rayMesh(const Mesh& mesh, Vec3 origin, Vec3 dir, double& t, Vec3& hitPoint, int& hitTriangle) {
    bool hit = false;
    double best = 1e300;
    int bestTri = 0;
    for (int ti = 0; ti < (int)mesh.triangles.size(); ++ti) {
        const Triangle& tri = mesh.triangles[ti];
        Vec3 v0 = mesh.vertices[tri.a];
        Vec3 v1 = mesh.vertices[tri.b];
        Vec3 v2 = mesh.vertices[tri.c];
        Vec3 e1 = v1 - v0, e2 = v2 - v0;
        Vec3 pv = dir.cross(e2);
        double det = e1.dot(pv);
        if (std::abs(det) < 1e-12) continue;
        double inv = 1.0 / det;
        Vec3 tv = origin - v0;
        double u = tv.dot(pv) * inv;
        if (u < -1e-9 || u > 1.0 + 1e-9) continue;
        Vec3 qv = tv.cross(e1);
        double v = dir.dot(qv) * inv;
        if (v < -1e-9 || u + v > 1.0 + 1e-9) continue;
        double tt = e2.dot(qv) * inv;
        if (tt > 1e-9 && tt < best) {
            best = tt;
            bestTri = ti;
            hit = true;
        }
    }
    if (hit) {
        t = best;
        hitPoint = origin + dir * best;
        hitTriangle = bestTri;
        return true;
    }
    t = 0;
    hitPoint = Vec3();
    hitTriangle = -1;
    return false;
}

double signedVolume(const Mesh& mesh) {
    double v = 0.0;
    for (const auto& t : mesh.triangles) {
        Vec3 a = mesh.vertices[t.a];
        Vec3 b = mesh.vertices[t.b];
        Vec3 c = mesh.vertices[t.c];
        v += a.dot(b.cross(c)) / 6.0;
    }
    return v;
}

bool isWatertight(const Mesh& mesh) {
    auto key = [](Vec3 v) -> long long {
        long long x = (long long)csRound(v.x * 1000.0) & 0x1fffffLL;
        long long y = (long long)csRound(v.y * 1000.0) & 0x1fffffLL;
        long long z = (long long)csRound(v.z * 1000.0) & 0x1fffffLL;
        return (x << 42) | (y << 21) | z;
    };
    std::map<std::pair<long long, long long>, int> edges;
    for (const auto& t : mesh.triangles) {
        long long k[3] = {key(mesh.vertices[t.a]), key(mesh.vertices[t.b]), key(mesh.vertices[t.c])};
        for (int e = 0; e < 3; ++e) {
            long long a = k[e], b = k[(e + 1) % 3];
            if (a == b) continue;
            if (a > b) std::swap(a, b);
            edges[{a, b}] += 1;
        }
    }
    for (const auto& kv : edges)
        if (kv.second != 2) return false;
    return !mesh.triangles.empty();
}

Slice2D sliceAtZ(const Mesh& mesh, double z, bool onlyDownwardFaces, double minNormalZ) {
    Slice2D output;
    for (const auto& tri : mesh.triangles) {
        Vec3 a = mesh.vertices[tri.a];
        Vec3 b = mesh.vertices[tri.b];
        Vec3 c = mesh.vertices[tri.c];
        if (onlyDownwardFaces) {
            Vec3 n = (b - a).cross(c - a);
            double len = n.length();
            if (len < 1e-15) continue;
            double nz = n.z / len;
            if (std::abs(nz) < minNormalZ) continue;
            if (nz >= 0) continue;
        }
        double da = a.z - z, db = b.z - z, dc = c.z - z;
        bool aboveA = da >= 0, aboveB = db >= 0, aboveC = dc >= 0;
        if (aboveA == aboveB && aboveB == aboveC) continue;
        Vec2 pts[2];
        int np = 0;
        Vec3 vs[3] = {a, b, c};
        double ds[3] = {da, db, dc};
        bool above[3] = {aboveA, aboveB, aboveC};
        for (int e = 0; e < 3 && np < 2; ++e) {
            int f = (e + 1) % 3;
            if (above[e] == above[f]) continue;
            double t = ds[e] / (ds[e] - ds[f]);
            Vec3 p = vs[e] + (vs[f] - vs[e]) * t;
            pts[np++] = Vec2(p.x, p.y);
        }
        if (np == 2) output.segments.emplace_back(pts[0], pts[1]);
    }
    output.loops = Polygons::stitchSegments(output.segments, 0.05);
    return output;
}

Mesh cut(const Mesh& mesh, Vec3 planePoint, Vec3 planeNormal, bool keepPositive, bool& capOk) {
    capOk = false;
    Mesh output;
    Vec3 N = planeNormal.normalized();
    double side = keepPositive ? 1.0 : -1.0;

    // Orthonormal basis (U, V, N) on the plane.
    Vec3 U = std::abs(N.z) < 0.9 ? Vec3(0, 0, 1).cross(N).normalized() : Vec3(1, 0, 0).cross(N).normalized();
    Vec3 V = N.cross(U);
    Vec3 origin = planePoint;

    auto to2 = [&](Vec3 p) {
        Vec3 d = p - origin;
        return Vec2(d.dot(U), d.dot(V));
    };
    auto to3 = [&](Vec2 p) { return origin + U * p.x + V * p.y; };

    std::vector<std::pair<Vec2, Vec2>> cutSegs;

    // Clip every triangle to the kept half-space.
    Vec3 p[3];
    double d[3];
    for (const auto& tri : mesh.triangles) {
        p[0] = mesh.vertices[tri.a]; p[1] = mesh.vertices[tri.b]; p[2] = mesh.vertices[tri.c];
        for (int k = 0; k < 3; ++k) d[k] = side * (p[k] - origin).dot(N);
        std::vector<Vec3> poly;
        poly.reserve(4);
        bool inside[3] = {d[0] >= 0, d[1] >= 0, d[2] >= 0};
        for (int k = 0; k < 3; ++k) {
            int f = (k + 1) % 3;
            if (inside[k]) poly.push_back(p[k]);
            if (inside[k] != inside[f]) {
                double t = d[k] / (d[k] - d[f]);
                poly.push_back(p[k] + (p[f] - p[k]) * t);
            }
        }
        for (int k = 1; k + 1 < (int)poly.size(); ++k) {
            int baseIndex = (int)output.vertices.size();
            output.vertices.push_back(poly[0]);
            output.vertices.push_back(poly[k]);
            output.vertices.push_back(poly[k + 1]);
            output.triangles.emplace_back(baseIndex, baseIndex + 1, baseIndex + 2);
        }
    }

    // The two points where the plane crosses a triangle's edges form one segment of the cut outline.
    for (const auto& tri : mesh.triangles) {
        p[0] = mesh.vertices[tri.a]; p[1] = mesh.vertices[tri.b]; p[2] = mesh.vertices[tri.c];
        for (int k = 0; k < 3; ++k) d[k] = side * (p[k] - origin).dot(N);
        Vec2 pts[2];
        int np = 0;
        for (int k = 0; k < 3 && np < 2; ++k) {
            int f = (k + 1) % 3;
            bool a = d[k] >= 0, b = d[f] >= 0;
            if (a == b) continue;
            double t = d[k] / (d[k] - d[f]);
            Vec3 ip = p[k] + (p[f] - p[k]) * t;
            pts[np++] = to2(ip);
        }
        if (np == 2 && (pts[1] - pts[0]).length() > 1e-7) cutSegs.emplace_back(pts[0], pts[1]);
    }

    const long long Scale = 10000; // 0.0001 mm, same precision as the polygon helpers
    auto Sx = [&](double x) -> long long { return (long long)csRound(x * (double)Scale); };
    auto Sy = [&](double y) -> long long { return (long long)csRound(y * (double)Scale); };

    auto triangulateLoops = [&](const Paths2& loops, Paths2& solution) -> bool {
        solution.clear();
        Clipper2Lib::PathsD input;
        for (const auto& lp : loops) {
            if (lp.size() < 3) continue;
            Clipper2Lib::PathD pd;
            pd.reserve(lp.size());
            for (const auto& v : lp)
                pd.emplace_back((double)Sx(v.x) / (double)Scale, (double)Sy(v.y) / (double)Scale);
            input.push_back(std::move(pd));
        }
        if (input.empty()) return false;
        Clipper2Lib::PathsD sol;
        auto result = Clipper2Lib::Triangulate(input, 4, sol, false);
        if (result != Clipper2Lib::TriangulateResult::success || sol.empty()) return false;
        for (const auto& tp : sol) {
            if (tp.size() < 3) continue;
            Path2 q;
            q.reserve(tp.size());
            for (const auto& v : tp) q.emplace_back(v.x, v.y);
            solution.push_back(std::move(q));
        }
        return !solution.empty();
    };

    Paths2 loops = Polygons::stitchSegments(cutSegs, 0.05);
    Paths2 sol;
    bool triOk = triangulateLoops(loops, sol);
    if (!triOk) {
        loops = Polygons::unite(loops);
        triOk = triangulateLoops(loops, sol);
    }
    if (!loops.empty() && triOk) {
        // Cap faces the removed side: normal = -side * N.
        Vec3 wantNormal = N * (-side);
        std::set<std::pair<long long, long long>> extraSet;
        for (const auto& lp : loops)
            for (const auto& v : lp) extraSet.insert({Sx(v.x), Sy(v.y)});
        std::vector<std::pair<long long, long long>> extra(extraSet.begin(), extraSet.end());

        auto addCapTri = [&](std::pair<long long, long long> ia, std::pair<long long, long long> ib,
                             std::pair<long long, long long> ic) {
            if (ia == ib || ib == ic || ia == ic) return;
            long long crossv = (ib.first - ia.first) * (ic.second - ia.second) -
                               (ib.second - ia.second) * (ic.first - ia.first);
            if (crossv == 0) return;
            int baseIndex = (int)output.vertices.size();
            output.vertices.push_back(to3(Vec2((double)ia.first / (double)Scale, (double)ia.second / (double)Scale)));
            output.vertices.push_back(to3(Vec2((double)ib.first / (double)Scale, (double)ib.second / (double)Scale)));
            output.vertices.push_back(to3(Vec2((double)ic.first / (double)Scale, (double)ic.second / (double)Scale)));
            Vec3 a = output.vertices[baseIndex], b = output.vertices[baseIndex + 1], c = output.vertices[baseIndex + 2];
            Vec3 gn = (b - a).cross(c - a);
            if (gn.dot(wantNormal) < 0)
                std::swap(output.vertices[baseIndex + 1], output.vertices[baseIndex + 2]);
            output.triangles.emplace_back(baseIndex, baseIndex + 1, baseIndex + 2);
        };

        // Extra cut points that lie on edge p-q, sorted along p->q. Clipper's triangulator
        // drops collinear points; the fan below puts them back so the cap stays watertight.
        auto edgePoints = [&](std::pair<long long, long long> pa, std::pair<long long, long long> qa,
                              std::vector<std::pair<long long, long long>>& outPts) {
            double dx = (double)(qa.first - pa.first), dy = (double)(qa.second - pa.second);
            double len2 = dx * dx + dy * dy;
            if (len2 < 1.0) return;
            std::vector<std::pair<double, std::pair<long long, long long>>> items;
            for (const auto& e : extra) {
                if (e == pa || e == qa) continue;
                double ex = (double)(e.first - pa.first), ey = (double)(e.second - pa.second);
                double t = (ex * dx + ey * dy) / len2;
                if (t <= 1e-9 || t >= 1.0 - 1e-9) continue;
                double perp = std::abs(ex * dy - ey * dx) / std::sqrt(len2);
                if (perp > 1.5) continue;
                items.emplace_back(t, e);
            }
            std::sort(items.begin(), items.end(),
                      [](const auto& x, const auto& y) { return x.first < y.first; });
            for (const auto& it : items) outPts.push_back(it.second);
        };

        for (const auto& tp : sol) {
            if (tp.size() < 3) continue;
            std::pair<long long, long long> a{Sx(tp[0].x), Sy(tp[0].y)};
            std::pair<long long, long long> b{Sx(tp[1].x), Sy(tp[1].y)};
            std::pair<long long, long long> c{Sx(tp[2].x), Sy(tp[2].y)};
            std::vector<std::pair<long long, long long>> poly;
            poly.push_back(a);
            edgePoints(a, b, poly);
            poly.push_back(b);
            edgePoints(b, c, poly);
            poly.push_back(c);
            edgePoints(c, a, poly);
            std::pair<long long, long long> mid{(a.first + b.first + c.first) / 3, (a.second + b.second + c.second) / 3};
            for (size_t i = 0; i < poly.size(); ++i)
                addCapTri(mid, poly[i], poly[(i + 1) % poly.size()]);
        }
        capOk = true;
    }
    return output;
}

} // namespace MeshOps
} // namespace ss
