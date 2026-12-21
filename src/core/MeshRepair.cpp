// SlicerStudio - mesh repair: weld vertices, fix flipped / inconsistent triangles, fill holes
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Mesh.hpp"

#include "clipper2/clipper.h"
#include "clipper2/clipper.triangulation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <vector>

namespace ss {

std::string RepairReport::summary() const {
    if (!changed()) return "mesh already clean";
    char buf[256];
    std::snprintf(buf, sizeof(buf),
        "welded %d vertices, removed %d bad triangles, flipped %d triangles, filled %d holes (+%d triangles)",
        weldedVertices, removedTriangles, flippedTriangles, holesFilled, addedTriangles);
    return std::string(buf);
}

namespace MeshRepair {

namespace {

double csRound(double x) { return std::nearbyint(x); }

std::tuple<long long, long long, long long> vKey(Vec3 v) {
    return { (long long)csRound(v.x * 1000.0), (long long)csRound(v.y * 1000.0), (long long)csRound(v.z * 1000.0) };
}

std::pair<long long, long long> edgeKey(int a, int b) {
    return a < b ? std::make_pair((long long)a, (long long)b) : std::make_pair((long long)b, (long long)a);
}

int nearestIndex(const std::vector<Vec2>& pts, const Clipper2Lib::PointD& q) {
    int best = 0;
    double bd = 1e300;
    for (int i = 0; i < (int)pts.size(); ++i) {
        double dx = pts[i].x - q.x, dy = pts[i].y - q.y;
        double d = dx * dx + dy * dy;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

bool fillHole(Mesh& mesh, const std::vector<int>& loop, RepairReport& report) {
    // Remove repeats while keeping the first occurrence.
    std::set<int> seen;
    std::vector<int> pts;
    for (int i : loop)
        if (seen.insert(i).second) pts.push_back(i);
    if (pts.size() < 3) return false;
    // Newell normal.
    Vec3 n(0, 0, 0);
    for (int i = 0; i < (int)pts.size(); ++i) {
        Vec3 a = mesh.vertices[pts[i]], b = mesh.vertices[pts[(i + 1) % pts.size()]];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    if (n.length() < 1e-12) return false;
    n = n.normalized();
    Vec3 center(0, 0, 0);
    for (int i : pts) center = center + mesh.vertices[i];
    center = center / (double)pts.size();
    // Orthonormal basis on the hole plane.
    Vec3 helper = std::abs(n.z) < 0.9 ? Vec3(0, 0, 1) : Vec3(1, 0, 0);
    Vec3 u = helper.cross(n).normalized();
    Vec3 v = n.cross(u);

    std::vector<Vec3> p3(pts.size());
    std::vector<Vec2> p2(pts.size());
    for (int i = 0; i < (int)pts.size(); ++i) {
        p3[i] = mesh.vertices[pts[i]];
        Vec3 d = p3[i] - center;
        p2[i] = Vec2(d.dot(u), d.dot(v));
    }
    Clipper2Lib::PathD pathD;
    pathD.reserve(pts.size());
    for (const auto& q : p2) pathD.emplace_back(q.x, q.y);
    Clipper2Lib::PathsD input{pathD};
    Clipper2Lib::PathsD sol;
    auto result = Clipper2Lib::Triangulate(input, 4, sol, false);
    if (result != Clipper2Lib::TriangulateResult::success || sol.empty()) return false;
    for (const auto& tri : sol) {
        if (tri.size() < 3) continue;
        int ia = nearestIndex(p2, tri[0]), ib = nearestIndex(p2, tri[1]), ic = nearestIndex(p2, tri[2]);
        if (ia == ib || ib == ic || ia == ic) continue;
        Vec3 a = p3[ia], b = p3[ib], c = p3[ic];
        Vec3 gn = (b - a).cross(c - a);
        if (gn.dot(n) < 0) std::swap(ib, ic);
        int baseIndex = (int)mesh.vertices.size();
        mesh.vertices.push_back(p3[ia]);
        mesh.vertices.push_back(p3[ib]);
        mesh.vertices.push_back(p3[ic]);
        mesh.triangles.emplace_back(baseIndex, baseIndex + 1, baseIndex + 2);
        report.addedTriangles++;
    }
    return true;
}

} // namespace

Mesh repair(const Mesh& input, RepairReport& report) {
    report = RepairReport();
    Mesh mesh;
    // 1. Weld vertices.
    std::map<std::tuple<long long, long long, long long>, int> map;
    std::vector<int> remap(input.vertices.size());
    for (int i = 0; i < (int)input.vertices.size(); ++i) {
        auto k = vKey(input.vertices[i]);
        auto it = map.find(k);
        int ni;
        if (it == map.end()) {
            ni = (int)mesh.vertices.size();
            map[k] = ni;
            mesh.vertices.push_back(input.vertices[i]);
        } else {
            ni = it->second;
            report.weldedVertices++;
        }
        remap[i] = ni;
    }
    // 2. Drop degenerate triangles.
    for (const auto& t : input.triangles) {
        int a = remap[t.a], b = remap[t.b], c = remap[t.c];
        if (a == b || b == c || a == c) {
            report.removedTriangles++;
            continue;
        }
        Vec3 pa = mesh.vertices[a], pb = mesh.vertices[b], pc = mesh.vertices[c];
        if ((pb - pa).cross(pc - pa).length() < 1e-12) {
            report.removedTriangles++;
            continue;
        }
        mesh.triangles.emplace_back(a, b, c);
    }

    int nt = (int)mesh.triangles.size();
    if (nt == 0) return mesh;

    // 3. Consistent winding per connected part (BFS across shared edges).
    std::map<std::pair<long long, long long>, std::vector<int>> edgeTris;
    for (int ti = 0; ti < nt; ++ti) {
        const auto& t = mesh.triangles[ti];
        for (int e = 0; e < 3; ++e) edgeTris[edgeKey(t[e], t[(e + 1) % 3])].push_back(ti);
    }
    auto sameDir = [](const Triangle& t, int a, int b) {
        for (int e = 0; e < 3; ++e)
            if (t[e] == a && t[(e + 1) % 3] == b) return true;
        return false;
    };
    std::vector<int> comp(nt, -1);
    std::vector<std::vector<int>> comps;
    for (int start = 0; start < nt; ++start) {
        if (comp[start] >= 0) continue;
        int cid = (int)comps.size();
        comps.emplace_back();
        auto& list = comps.back();
        std::queue<int> q;
        q.push(start);
        comp[start] = cid;
        while (!q.empty()) {
            int ti = q.front();
            q.pop();
            list.push_back(ti);
            const auto& t = mesh.triangles[ti];
            for (int e = 0; e < 3; ++e) {
                int a = t[e], b = t[(e + 1) % 3];
                auto it = edgeTris.find(edgeKey(a, b));
                if (it == edgeTris.end()) continue;
                for (int tj : it->second) {
                    if (tj == ti) continue;
                    const auto& u = mesh.triangles[tj];
                    bool same = sameDir(u, a, b);
                    if (comp[tj] < 0) {
                        if (same) {
                            mesh.triangles[tj] = Triangle(u.a, u.c, u.b);
                            report.flippedTriangles++;
                        }
                        comp[tj] = cid;
                        q.push(tj);
                    }
                }
            }
        }
    }
    // 4. Flip whole parts that are inside-out (negative signed volume).
    for (const auto& list : comps) {
        double vol = 0.0;
        for (int ti : list) {
            const auto& t = mesh.triangles[ti];
            vol += mesh.vertices[t.a].dot(mesh.vertices[t.b].cross(mesh.vertices[t.c])) / 6.0;
        }
        if (vol < 0.0) {
            for (int ti : list) {
                const auto& t = mesh.triangles[ti];
                mesh.triangles[ti] = Triangle(t.a, t.c, t.b);
            }
            report.flippedTriangles += (int)list.size();
        }
    }

    // 5. Fill holes: boundary edges form directed loops.
    std::map<std::pair<long long, long long>, std::vector<std::pair<int, int>>> edgeUse;
    for (int ti = 0; ti < (int)mesh.triangles.size(); ++ti) {
        const auto& t = mesh.triangles[ti];
        for (int e = 0; e < 3; ++e) {
            int a = t[e], b = t[(e + 1) % 3];
            edgeUse[edgeKey(a, b)].emplace_back(a, b);
        }
    }
    std::map<int, std::vector<int>> next;
    for (const auto& kv : edgeUse) {
        if (kv.second.size() != 1) continue;
        int a = kv.second[0].first, b = kv.second[0].second;
        next[b].push_back(a);
    }
    std::set<std::pair<int, int>> usedStart;
    for (const auto& kv : next) {
        int from = kv.first;
        for (int to0 : kv.second) {
            if (usedStart.count({from, to0})) continue;
            std::vector<int> loop{from, to0};
            usedStart.insert({from, to0});
            int cur = to0;
            int guard = 0;
            while (guard++ < 100000) {
                auto it = next.find(cur);
                if (it == next.end()) break;
                const auto& cand = it->second;
                int nxtIdx = -1;
                for (int i = 0; i < (int)cand.size(); ++i) {
                    if (usedStart.count({cur, cand[i]})) continue;
                    // Prefer a vertex that is not already in the loop, then any.
                    bool inLoop = std::find(loop.begin(), loop.end(), cand[i]) != loop.end();
                    if (!inLoop || cand[i] == loop.back()) { nxtIdx = i; break; }
                    if (nxtIdx < 0) nxtIdx = i;
                }
                if (nxtIdx < 0) break;
                int nxt = cand[nxtIdx];
                usedStart.insert({cur, nxt});
                cur = nxt;
                if (cur == loop.back()) break;
                loop.push_back(cur);
                if (cur == loop[0]) break;
            }
            // loop as built: [b, a, ...] walks against the boundary direction, which is the cap direction.
            if (loop.size() >= 3 && loop.front() == loop.back()) loop.pop_back();
            if (loop.size() >= 3 && fillHole(mesh, loop, report)) report.holesFilled++;
        }
    }
    return mesh;
}

} // namespace MeshRepair
} // namespace ss
