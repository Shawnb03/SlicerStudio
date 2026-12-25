// SlicerStudio - support generation (grid columns and organic tree supports)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Slicer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace ss {
namespace Supports {

namespace {

struct OverhangTri {
    double zMin = 0, zMax = 0, cz = 0;
    Path2 tri;
    Vec2 centroid;
    Vec3 v[3];
};

std::vector<OverhangTri> collectOverhangTriangles(const Mesh& mesh, const Settings& s) {
    std::vector<OverhangTri> output;
    double threshold = s.supportThresholdAngle;
    double cosT = std::cos(threshold * Math::PI / 180.0);
    for (const auto& t : mesh.triangles) {
        Vec3 a = mesh.vertices[t.a];
        Vec3 b = mesh.vertices[t.b];
        Vec3 c = mesh.vertices[t.c];
        Vec3 n = (b - a).cross(c - a);
        double len = n.length();
        if (len < 1e-12) continue;
        n = n / len;
        // Downward-facing faces flatter than the threshold angle from horizontal.
        if (n.z > -cosT) continue;
        OverhangTri o;
        o.zMin = std::min(a.z, std::min(b.z, c.z));
        o.zMax = std::max(a.z, std::max(b.z, c.z));
        o.cz = (a.z + b.z + c.z) / 3.0;
        o.centroid = Vec2((a.x + b.x + c.x) / 3.0, (a.y + b.y + c.y) / 3.0);
        // Ignore the flat underside of an object that rests directly on the bed.
        if (o.zMax <= 0.05) continue;
        o.tri = Path2{Vec2(a.x, a.y), Vec2(b.x, b.y), Vec2(c.x, c.y)};
        o.v[0] = a;
        o.v[1] = b;
        o.v[2] = c;
        if (Polygons::pathArea(o.tri) < 1e-4) continue;
        output.push_back(std::move(o));
    }
    return output;
}

Path2 bedRect(const Settings& s) {
    double hx = (double)s.bedSizeX * 0.5 - 0.5, hy = (double)s.bedSizeY * 0.5 - 0.5;
    return Path2{Vec2(-hx, -hy), Vec2(hx, -hy), Vec2(hx, hy), Vec2(-hx, hy)};
}

// ---------------------------------------------------------------------------------------
// Normal (grid column) supports
// ---------------------------------------------------------------------------------------
std::vector<Paths2> generateNormalSupports(const Mesh& mesh, const Settings& s,
    const std::vector<double>& layerZ, const std::vector<Paths2>& contours, bool snug) {
    int n = (int)layerZ.size();
    std::vector<Paths2> output(n);
    auto oh = collectOverhangTriangles(mesh, s);
    if (oh.empty()) return output;
    std::sort(oh.begin(), oh.end(), [](const OverhangTri& a, const OverhangTri& b) { return b.cz > a.cz; });

    Paths2 bed{bedRect(s)};
    Paths2 cumulative;
    int next = 0;
    double zGap = s.supportZGap;
    double xyGap = snug ? (double)s.supportXYGap * 0.4 : (double)s.supportXYGap;
    for (int i = n - 1; i >= 0; --i) {
        double z = layerZ[i];
        bool changed = false;
        while (next < (int)oh.size() && oh[next].cz > z + zGap) {
            cumulative.push_back(oh[next].tri);
            ++next;
            changed = true;
        }
        if (cumulative.empty()) continue;
        if (changed || i == n - 1) cumulative = Polygons::unite(cumulative);
        Paths2 grown = Polygons::offset(contours[i], xyGap);
        Paths2 region = Polygons::difference(cumulative, grown);
        region = Polygons::intersect(region, bed);
        region = Polygons::simplify(region, 0.02);
        output[i] = std::move(region);
    }
    return output;
}

// ---------------------------------------------------------------------------------------
// Tree (organic, merging branches) supports
// ---------------------------------------------------------------------------------------
struct Branch {
    Vec2 p;
    double r = 0.4;
    int id = 0;
    // Circles on the layer just above that this branch must overlap. This keeps every
    // branch continuous from layer to layer, so no free-floating tree tops are left.
    std::vector<std::pair<Vec2, double>> anchors;
};

// True when the circle at p with radius r supports every circle from the layer above:
// the upper circle may stick out by at most slopeStep, so the tree wall stays a
// printable slope and never makes a horizontal overhang of its own.
bool supportsAbove(const Vec2& p, double r,
    const std::vector<std::pair<Vec2, double>>& anchors, double slopeStep) {
    for (const auto& a : anchors) {
        if ((p - a.first).length() + a.second > r + slopeStep + 1e-9) return false;
    }
    return true;
}

Path2 circlePath(Vec2 c, double r, int segments = 14) {
    Path2 p;
    p.reserve(segments);
    for (int k = 0; k < segments; ++k) {
        double a = 2.0 * Math::PI * k / segments;
        p.emplace_back(c.x + r * std::cos(a), c.y + r * std::sin(a));
    }
    return p;
}

// Finds a point outside the grown outlines near p, searching outward up to maxDist.
bool findOutside(const Paths2& grown, Vec2& p, double maxDist, double clearance) {
    if (!Polygons::pointInPaths(grown, p)) return true;
    for (double d = 0.25; d <= maxDist; d += 0.25) {
        for (int k = 0; k < 32; ++k) {
            double a = 2.0 * Math::PI * k / 32.0;
            Vec2 q(p.x + d * std::cos(a), p.y + d * std::sin(a));
            if (!Polygons::pointInPaths(grown, q)) {
                Vec2 dir = (q - p).normalized();
                Vec2 q2 = q + dir * clearance;
                p = !Polygons::pointInPaths(grown, q2) ? q2 : q;
                return true;
            }
        }
    }
    return false;
}

bool segmentHitsPaths(const Paths2& area, Vec2 a, Vec2 b) {
    if (area.empty()) return false;
    const int steps = 8;
    for (int k = 0; k <= steps; ++k) {
        double t = (double)k / (double)steps;
        Vec2 p(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
        if (Polygons::pointInPaths(area, p)) return true;
    }
    return false;
}

// Finds the nearest direction from p that leaves the lower solid footprint while
// staying in open air on the current layer. Used to steer a branch out of a recess
// or around a lower block before it collides with it.
bool findEscapeDirection(const Paths2& below, const Paths2& current, Vec2 p,
    double maxDist, Vec2& outDir) {
    if (below.empty()) return false;
    for (double d = 0.5; d <= maxDist; d += 0.5) {
        for (int k = 0; k < 32; ++k) {
            double a = 2.0 * Math::PI * k / 32.0;
            Vec2 dir(std::cos(a), std::sin(a));
            Vec2 q(p.x + dir.x * d, p.y + dir.y * d);
            if (Polygons::pointInPaths(below, q)) continue;
            if (Polygons::pointInPaths(current, q)) continue;
            if (segmentHitsPaths(current, p, q)) continue;
            outDir = dir;
            return true;
        }
    }
    return false;
}

std::vector<Paths2> generateTreeSupports(const Mesh& mesh, const Settings& s,
    const std::vector<double>& layerZ, const std::vector<double>& layerH,
    const std::vector<Paths2>& contours, bool slim) {
    int n = (int)layerZ.size();
    std::vector<Paths2> output(n);
    auto oh = collectOverhangTriangles(mesh, s);
    if (oh.empty()) return output;

    double tipR = std::max(0.2, (double)s.treeTipDiameter * 0.5);
    if (slim) tipR = std::max(0.15, tipR * 0.65);
    // Tree branch diameter sets the thickest part of a branch near the bed. Branches
    // grow from the tip radius down to this radius, limited by the branch angle.
    double targetR = std::max(tipR, (double)s.treeBranchDiameter * 0.5);
    if (slim) targetR = std::min(targetR, tipR * 1.2);
    double zGap = s.supportZGap;
    double xyGap = s.supportXYGap;
    double mergeDist = s.treeMergeDistance;
    double leanDeg = Math::clamp(s.treeBranchAngle, 5.0, 80.0);
    if (slim) leanDeg = std::min(80.0, leanDeg * 1.2);
    double maxLean = std::tan(leanDeg * Math::PI / 180.0);
    double bedHX = (double)s.bedSizeX * 0.5 - 1.0, bedHY = (double)s.bedSizeY * 0.5 - 1.0;
    Paths2 bed{bedRect(s)};

    // Object outline grown by the support gap. Branches must stay outside this area.
    std::vector<Paths2> grownAt((size_t)n);
    for (int i = 0; i < n; ++i)
        if (!contours[i].empty()) grownAt[i] = Polygons::offset(contours[i], xyGap);

    // Footprint of all solid layers below each layer. If a branch sits inside this
    // footprint, it will hit the model lower down, so it must lean out in time.
    std::vector<Paths2> belowSolid((size_t)n);
    Paths2 accumulated;
    for (int i = 0; i < n; ++i) {
        belowSolid[i] = accumulated;
        if (!grownAt[i].empty()) {
            accumulated.insert(accumulated.end(), grownAt[i].begin(), grownAt[i].end());
            accumulated = Polygons::unite(accumulated);
        }
    }

    // Build tips: sample each overhang triangle at the local height of each sample.
    // Sloped undersides need tips at different layers across the face, not all at the
    // lowest corner of the triangle, or the support stops short of the higher part.
    std::vector<std::vector<Branch>> tipsAt(n);
    auto addTip = [&](Vec2 sp, double sampleZ) {
        double zTip = sampleZ - zGap;
        int li = -1;
        for (int i = 0; i < n; ++i) {
            if (layerZ[i] <= zTip + 1e-9) li = i;
            else break;
        }
        if (li < 0) return;
        // A tip that sits over solid model on its own layer does not need support:
        // that part of the overhang is already held up by the model below. Starting
        // a tree there makes it get pushed sideways out of the model and leaves a
        // support that is not attached to the object.
        if (!grownAt[li].empty() && Polygons::pointInPaths(grownAt[li], sp)) return;
        for (const auto& t : tipsAt[li])
            if ((t.p - sp).length() < tipR * 1.2) return;
        Branch br;
        br.p = sp;
        br.r = tipR;
        tipsAt[li].push_back(br);
    };
    // Tip spacing across an overhang face. Large faces used to get only 7 tips, which
    // left wide areas of the overhang without a tree. Sample the face on a grid too.
    const double tipSpacing = std::max(4.0, 8.0 * tipR);
    for (const auto& o : oh) {
        addTip(o.centroid, o.cz);
        for (int k = 0; k < 3; ++k) {
            addTip(o.tri[k], o.v[k].z);
            Vec3 mid = (o.v[k] + o.v[(k + 1) % 3]) * 0.5;
            addTip(Vec2(mid.x, mid.y), mid.z);
        }
        double maxEdge = std::max((o.v[1] - o.v[0]).length(),
            std::max((o.v[2] - o.v[1]).length(), (o.v[0] - o.v[2]).length()));
        int n = (int)std::ceil(maxEdge / tipSpacing);
        if (n >= 2) {
            n = std::min(n, 60);
            for (int a = 0; a <= n; ++a) {
                for (int b = 0; b <= n - a; ++b) {
                    double u = (double)a / (double)n;
                    double v = (double)b / (double)n;
                    double w = 1.0 - u - v;
                    Vec3 p = o.v[0] * w + o.v[1] * u + o.v[2] * v;
                    addTip(Vec2(p.x, p.y), p.z);
                }
            }
        }
    }

    std::vector<std::vector<Branch>> branches(n);
    std::vector<Branch> below;
    int nextId = 1;

    for (int i = n - 1; i >= 0; --i) {
        double dz = (i + 1 < n) ? (layerZ[i + 1] - layerZ[i]) : layerH[i];
        if (dz <= 1e-9) dz = 0.05;
        const double slopeStep = maxLean * dz;
        // Search step for placing a branch. It must be smaller than the allowed lean per
        // layer, or thin layers (for example 0.08 mm) find no valid position and the
        // branch is dropped. Also used to grow a branch toward treeBranchDiameter.
        const double placeStep = std::max(0.002, std::min(0.1, slopeStep * 0.75));
        std::vector<Branch> cur;
        cur.reserve(below.size());
        for (const auto& b : below) {
            Branch nb;
            nb.p = b.p;
            // Grow the branch wall by at most the allowed lean per layer, so the tree
            // itself never gets an overhang while it thickens toward the base.
            nb.r = std::min(targetR, b.r + slopeStep);
            nb.id = b.id;
            nb.anchors.push_back({b.p, b.r});
            cur.push_back(std::move(nb));
        }

        const Paths2& grown = grownAt[i];

        // Lean branches toward a nearby branch so they merge smoothly.
        for (int a = 0; a < (int)cur.size(); ++a) {
            double bestD = mergeDist * 2.5 + cur[a].r;
            int best = -1;
            for (int b = 0; b < (int)cur.size(); ++b) {
                if (a == b) continue;
                if (std::abs(below[b].p.x - below[a].p.x) > bestD || std::abs(below[b].p.y - below[a].p.y) > bestD) continue;
                double d = (below[b].p - below[a].p).length();
                if (d < bestD) {
                    bestD = d;
                    best = b;
                }
            }
            if (best >= 0) {
                Vec2 dir = (below[best].p - below[a].p).normalized();
                // Keep the branch circle overlapping the one above it so the tree is one
                // continuous body from the overhang down to the build plate.
                double overlapStep = 0.6 * (below[a].r + cur[a].r);
                double step = std::min({bestD * 0.5, maxLean * dz, overlapStep});
                Vec2 cand = below[a].p + dir * step;
                // Do not lean a branch through the model.
                if (!segmentHitsPaths(grown, below[a].p, cand)) cur[a].p = cand;
            }
        }

        // New tips start at this layer.
        for (const auto& t : tipsAt[i]) {
            Branch nb;
            nb.p = t.p;
            nb.r = t.r;
            nb.id = nextId++;
            cur.push_back(nb);
        }

        // Merge branches that got close.
        bool merged = true;
        int guard = 0;
        while (merged && guard++ < 8) {
            merged = false;
            for (int a = 0; a < (int)cur.size() && !merged; ++a) {
                for (int b = a + 1; b < (int)cur.size(); ++b) {
                    double d = (cur[a].p - cur[b].p).length();
                    if (d < mergeDist + cur[a].r + cur[b].r) {
                        double wa = cur[a].r * cur[a].r, wb = cur[b].r * cur[b].r;
                        Vec2 np = (cur[a].p * wa + cur[b].p * wb) / (wa + wb);
                        // Never merge across or into an object boundary.
                        if (segmentHitsPaths(grown, cur[a].p, np) || segmentHitsPaths(grown, cur[b].p, np)) continue;
                        double nr = std::max(std::sqrt(wa + wb) * (slim ? 0.85 : 1.0),
                            std::max(cur[a].r, cur[b].r));
                        nr = std::min(nr, targetR);
                        // The merged circle must cover both parent circles from this layer.
                        // New tips have no anchors, and two tips close together must not
                        // merge into a circle that misses both tips.
                        if ((np - cur[a].p).length() + cur[a].r > nr + slopeStep + 1e-9 ||
                            (np - cur[b].p).length() + cur[b].r > nr + slopeStep + 1e-9) continue;
                        // The merged circle must still overlap both parent branches, or the
                        // branch would jump sideways and leave a gap between two layers.
                        if ((np - cur[a].p).length() > 0.85 * (nr + cur[a].r) ||
                            (np - cur[b].p).length() > 0.85 * (nr + cur[b].r)) continue;
                        // The merged circle must cover both parent branches from the layer
                        // above, up to the allowed branch slope. If they are still too far
                        // apart, do not merge yet; a sudden wide cap would be an overhang
                        // on the tree support itself.
                        if (!supportsAbove(np, nr, cur[a].anchors, slopeStep) ||
                            !supportsAbove(np, nr, cur[b].anchors, slopeStep)) continue;
                        int keep = cur[a].id;
                        Branch nb;
                        nb.p = np;
                        nb.r = nr;
                        nb.id = keep;
                        nb.anchors = cur[a].anchors;
                        nb.anchors.insert(nb.anchors.end(), cur[b].anchors.begin(), cur[b].anchors.end());
                        cur[a] = nb;
                        cur.erase(cur.begin() + b);
                        merged = true;
                        break;
                    }
                }
            }
        }

        // Slim trees stay thin: keep the radius near the tip size.
        for (auto& br : cur) br.r = std::min(br.r, targetR);

        // Keep the branch center outside the model gap. The output clip below still
        // trims any part of the round strand that comes within the XY gap.
        double maxR = 0.0;
        for (const auto& br : cur) maxR = std::max(maxR, br.r);
        Paths2 safe;
        if (!contours[i].empty()) safe = Polygons::offset(contours[i], xyGap + 0.05);
        std::vector<Branch> kept;
        for (auto br : cur) {
            double maxPush = 1.5 + maxLean * dz * 2.0 + maxR;
            Vec2 pos = br.p;
            bool placed = false;
            if (!br.anchors.empty() && !belowSolid[i].empty() &&
                Polygons::pointInPaths(belowSolid[i], br.p)) {
                const double escStep = std::max(0.002, std::min(0.04, slopeStep * 0.5));
                Vec2 esc;
                if (findEscapeDirection(belowSolid[i], grown, br.p, 80.0, esc)) {
                    for (double step = slopeStep; step >= escStep - 1e-9; step -= escStep) {
                        Vec2 cand(br.p.x + esc.x * step, br.p.y + esc.y * step);
                        if (Polygons::pointInPaths(grown, cand)) continue;
                        if (segmentHitsPaths(grown, br.p, cand)) continue;
                        if (!supportsAbove(cand, br.r, br.anchors, slopeStep)) continue;
                        br.p = cand;
                        break;
                    }
                }
            }
            pos = br.p;
            if (br.anchors.empty()) {
                // New tip: keep it exactly under its overhang sample. Pushing it out by
                // the full branch radius can move it off a narrow ledge, leaving a
                // support top that does not touch the object. The clip below still
                // keeps the XY gap to the model wall.
                placed = true;
            } else if (findOutside(safe, pos, maxPush, 0.0) &&
                       supportsAbove(pos, br.r, br.anchors, slopeStep)) {
                placed = true;
            } else {
                // The straight push broke continuity with the layer above. Look for the
                // nearest free point that still overlaps the branch above, so the branch
                // bends around the model instead of jumping sideways and leaving a
                // support top that does not touch the object.
                pos = br.p;
                // A valid move is never farther than the radius growth plus the allowed
                // lean of this layer. Limit the search to that so thin layers stay fast.
                double maxMove = slopeStep;
                for (const auto& a : br.anchors)
                    maxMove = std::max(maxMove, slopeStep + br.r - a.second);
                maxMove = std::min(maxMove, maxPush);
                for (double d = placeStep; d <= maxMove + 1e-9 && !placed; d += placeStep) {
                    for (int k = 0; k < 24; ++k) {
                        double a = 2.0 * Math::PI * k / 24.0;
                        Vec2 q(br.p.x + d * std::cos(a), br.p.y + d * std::sin(a));
                        if (Polygons::pointInPaths(safe, q)) continue;
                        if (!supportsAbove(q, br.r, br.anchors, slopeStep)) continue;
                        pos = q;
                        placed = true;
                        break;
                    }
                }
            }
            if (!placed) continue; // blocked: drop the branch cleanly instead of jumping
            pos.x = Math::clamp(pos.x, -bedHX, bedHX);
            pos.y = Math::clamp(pos.y, -bedHY, bedHY);
            if (!supportsAbove(pos, br.r, br.anchors, slopeStep)) continue;
            br.p = pos;
            br.anchors.clear();
            kept.push_back(std::move(br));
        }
        cur = std::move(kept);

        branches[i] = cur;
        below = cur;
        // Every tree foot on the build plate gets a wider first-layer pad so the support
        // is firmly attached to the plate.
        const double basePad = i == 0 ? std::max(0.4, (double)s.lineWidth * 0.8) : 0.0;
        for (const auto& br : cur) output[i].push_back(circlePath(br.p, br.r + basePad));
        if (!output[i].empty()) {
            output[i] = Polygons::unite(output[i]);
            // Safety clip: a branch may never overlap an object outline.
            if (!grown.empty()) output[i] = Polygons::difference(output[i], grown);
            output[i] = Polygons::intersect(output[i], bed);
            output[i] = Polygons::simplify(output[i], 0.02);
        }
    }
    // Clipping against the object can cut a lower layer more than the layer above it
    // (for example just above the top of a wall). Trim each layer to the allowed slope
    // of the layer below so the tree itself never gets an overhang.
    for (int i = 1; i < n; ++i) {
        if (output[i].empty() || output[i - 1].empty()) continue;
        double dz = layerZ[i] - layerZ[i - 1];
        Paths2 allowed = Polygons::offset(output[i - 1], maxLean * dz + 0.02);
        output[i] = Polygons::intersect(output[i], allowed);
        if (!output[i].empty()) output[i] = Polygons::simplify(output[i], 0.02);
    }

    // Guarantee that every piece of tree support is connected down to layer 0.
    // Remove any island that still has no overlap with the layer below it.
    for (int i = 1; i < n; ++i) {
        if (output[i].empty()) continue;
        Paths2 kept;
        for (const auto& poly : output[i]) {
            Paths2 one{poly};
            if (output[i - 1].empty()) continue;
            double inter = Polygons::pathsArea(Polygons::intersect(one, output[i - 1]));
            if (inter > 1e-3) kept.push_back(poly);
        }
        output[i] = std::move(kept);
        if (output[i].empty()) {
            // No support can remain at this layer; clear the layers above it too so no
            // floating tree is left in the air.
            for (int j = i + 1; j < n; ++j) output[j].clear();
            break;
        }
    }
    // Remove pieces that start in mid-air. After clipping and slope trimming, a thin
    // layer can leave a small sliver that has no overlap with the layer above it. A
    // branch top is only valid when it holds a tip (a contact under the overhang).
    for (int i = n - 1; i >= 0; --i) {
        if (output[i].empty()) continue;
        const bool hasTips = !tipsAt[i].empty();
        Paths2 kept;
        for (const auto& poly : output[i]) {
            Paths2 one{poly};
            bool connectedAbove = i + 1 < n && !output[i + 1].empty() &&
                Polygons::pathsArea(Polygons::intersect(one, output[i + 1])) > 1e-3;
            if (connectedAbove) { kept.push_back(poly); continue; }
            if (!hasTips) continue;
            bool holdsTip = false;
            for (const auto& t : tipsAt[i]) {
                if (Polygons::pointInPaths(one, t.p)) { holdsTip = true; break; }
            }
            if (holdsTip) kept.push_back(poly);
        }
        output[i] = std::move(kept);
    }
    return output;
}

// ---------------------------------------------------------------------------------------
// Fan supports: round fans that start at the overhang and spread down toward the bed.
// Gusset supports: angled solid gussets under the overhang, built on the +X side.
// ---------------------------------------------------------------------------------------
std::vector<Paths2> generateFanSupports(const Mesh& mesh, const Settings& s,
    const std::vector<double>& layerZ, const std::vector<Paths2>& contours) {
    int n = (int)layerZ.size();
    std::vector<Paths2> output(n);
    auto oh = collectOverhangTriangles(mesh, s);
    if (oh.empty()) return output;
    double tanA = std::tan(Math::clamp((double)s.supportFanAngle, 10.0, 80.0) * Math::PI / 180.0);
    Paths2 bed{bedRect(s)};
    for (int i = n - 1; i >= 0; --i) {
        double z = layerZ[i];
        Paths2 reg;
        for (const auto& o : oh) {
            double zTip = o.zMin - (double)s.supportZGap;
            if (z >= zTip - 1e-9) continue;
            double depth = zTip - z;
            double r = std::min(80.0, depth * tanA + (double)s.lineWidth * 0.5);
            if (r < 0.2) continue;
            reg.push_back(circlePath(o.centroid, r));
            for (int k = 0; k < 3; ++k)
                reg.push_back(circlePath(o.tri[k], r * 0.55));
        }
        if (reg.empty()) continue;
        reg = Polygons::unite(reg);
        Paths2 grown = Polygons::offset(contours[i], (double)s.supportXYGap);
        reg = Polygons::difference(reg, grown);
        reg = Polygons::intersect(reg, bed);
        output[i] = Polygons::simplify(reg, 0.05);
    }
    return output;
}

std::vector<Paths2> generateGussetSupports(const Mesh& mesh, const Settings& s,
    const std::vector<double>& layerZ, const std::vector<Paths2>& contours) {
    int n = (int)layerZ.size();
    std::vector<Paths2> output(n);
    auto oh = collectOverhangTriangles(mesh, s);
    if (oh.empty()) return output;
    double tanA = std::tan(Math::clamp((double)s.supportGussetAngle, 10.0, 80.0) * Math::PI / 180.0);
    Paths2 bed{bedRect(s)};
    for (int i = n - 1; i >= 0; --i) {
        double z = layerZ[i];
        Paths2 reg;
        for (const auto& o : oh) {
            double zTip = o.zMin - (double)s.supportZGap;
            if (z >= zTip - 1e-9) continue;
            double depth = zTip - z;
            double d = std::min(80.0, depth * tanA + (double)s.lineWidth * 0.5);
            if (d < 0.2) continue;
            int steps = std::clamp((int)std::ceil(d / 1.5), 1, 48);
            for (int k = 0; k <= steps; ++k) {
                double dx = d * (double)k / (double)steps;
                Path2 shifted = o.tri;
                for (auto& p : shifted) p.x += dx;
                reg.push_back(shifted);
            }
        }
        if (reg.empty()) continue;
        reg = Polygons::unite(reg);
        Paths2 grown = Polygons::offset(contours[i], (double)s.supportXYGap);
        reg = Polygons::difference(reg, grown);
        reg = Polygons::intersect(reg, bed);
        output[i] = Polygons::simplify(reg, 0.05);
    }
    return output;
}

bool pointInTriangleXY(const Path2& tri, Vec2 p) {
    if (tri.size() < 3) return false;
    Vec2 a = tri[0], b = tri[1], c = tri[2];
    double d1 = (p.x - b.x) * (a.y - b.y) - (a.x - b.x) * (p.y - b.y);
    double d2 = (p.x - c.x) * (b.y - c.y) - (b.x - c.x) * (p.y - c.y);
    double d3 = (p.x - a.x) * (c.y - a.y) - (c.x - a.x) * (p.y - a.y);
    bool neg = d1 < 0 || d2 < 0 || d3 < 0;
    bool pos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(neg && pos);
}

} // namespace

bool pointInPaths(const Paths2& outline, Vec2 p) { return Polygons::pointInPaths(outline, p); }

int supportTypeIndex(const Settings& s) {
    double r = std::nearbyint((double)s.supportType);
    return (int)Math::clamp(r, 0.0, 5.0);
}

std::string supportTypeName(const Settings& s) {
    static const std::string names[] = {"Grid", "Snug", "Tree organic", "Tree slim", "Fan", "Gusset"};
    return names[supportTypeIndex(s)];
}

bool isTree(const Settings& s) {
    int t = supportTypeIndex(s);
    return t == 2 || t == 3;
}

std::vector<Paths2> generate(const Mesh& mesh, const Settings& s, const std::vector<double>& layerZ,
    const std::vector<double>& layerH, const std::vector<Paths2>& modelContours,
    const std::vector<ModifierVolume>* modifiers, const std::vector<PaintRegion>* paints) {
    int n = (int)layerZ.size();
    std::vector<Paths2> output((size_t)n);

    // Automatic supports can be off while manual support enforcers or painted
    // supports still add columns. If no manual enforcer exists, stop quickly.
    const bool autoOn = s.getBool("supportEnabled");
    if (!autoOn) {
        bool anyEnforcer = false;
        if (modifiers != nullptr)
            for (const auto& m : *modifiers)
                if (m.kind == ModifierKind::SupportEnforcer && !m.mesh.empty()) { anyEnforcer = true; break; }
        if (!anyEnforcer && paints != nullptr)
            for (const auto& p : *paints)
                if (!p.blocker && !p.points.empty()) { anyEnforcer = true; break; }
        if (!anyEnforcer) return output;
    }
    if (autoOn) {
        int type = supportTypeIndex(s);
        if (type == 4) output = generateFanSupports(mesh, s, layerZ, modelContours);
        else if (type == 5) output = generateGussetSupports(mesh, s, layerZ, modelContours);
        else if (isTree(s)) output = generateTreeSupports(mesh, s, layerZ, layerH, modelContours, type == 3);
        else output = generateNormalSupports(mesh, s, layerZ, modelContours, type == 1);
    }

    // Object outline with a small gap, for clipping manual support columns. Manual
    // supports bypass the automatic support X/Y gap so they still work when the gap
    // is set very large.
    std::vector<Paths2> clipAt((size_t)n);
    for (int i = 0; i < n && i < (int)modelContours.size(); ++i)
        if (!modelContours[i].empty()) clipAt[i] = Polygons::offset(modelContours[i], 0.05);
    Paths2 bed{bedRect(s)};

    // Support enforcers from modifier volumes: full XY footprint from the bed up to the volume top.
    if (modifiers != nullptr) {
        for (const auto& mv : *modifiers) {
            if (mv.kind != ModifierKind::SupportEnforcer || mv.mesh.empty()) continue;
            Aabb mb = mv.mesh.bounds();
            if (!mb.valid()) continue;
            Paths2 foot;
            for (int k = 0; k < 5; ++k) {
                double z = mb.min.z + (mb.max.z - mb.min.z) * (k + 0.5) / 5.0;
                auto sl = MeshOps::sliceAtZ(mv.mesh, z);
                foot.insert(foot.end(), sl.loops.begin(), sl.loops.end());
            }
            if (foot.empty()) continue;
            foot = Polygons::unite(foot);
            for (int i = 0; i < n && layerZ[i] <= mb.max.z + 1e-6; ++i)
                output[i].insert(output[i].end(), foot.begin(), foot.end());
        }
    }
    // Painted enforcers: support columns under the painted surface. A painted point
    // carries the height of the surface it was painted on, so a column stops at that
    // height. Older paint data without a height uses the lowest overhang above the point.
    if (paints != nullptr && !paints->empty()) {
        auto oh = collectOverhangTriangles(mesh, s);
        for (const auto& pr : *paints) {
            if (pr.blocker) continue;
            const bool hasZ = pr.worldZ.size() == pr.points.size();
            for (size_t k = 0; k < pr.points.size(); ++k) {
                const Vec2& pt = pr.points[k];
                double contactZ = std::numeric_limits<double>::max();
                if (hasZ && pr.worldZ[k] >= 0.0) {
                    contactZ = pr.worldZ[k];
                } else {
                    for (const auto& o : oh) {
                        if (!pointInTriangleXY(o.tri, pt)) continue;
                        if (o.zMin < contactZ) contactZ = o.zMin;
                    }
                }
                if (contactZ == std::numeric_limits<double>::max()) continue;
                Path2 circle = circlePath(pt, std::max(0.5, pr.radius));
                for (int i = 0; i < n && layerZ[i] <= contactZ - (double)s.supportZGap + 1e-9; ++i) {
                    Paths2 one{circle};
                    if (!clipAt[i].empty()) one = Polygons::difference(one, clipAt[i]);
                    one = Polygons::intersect(one, bed);
                    if (!one.empty()) output[i].insert(output[i].end(), one.begin(), one.end());
                }
            }
        }
    }
    // Union with enforcers so the footprints are clean outlines.
    for (int i = 0; i < n; ++i)
        if (!output[i].empty()) output[i] = Polygons::unite(output[i]);

    // Support blockers: modifier volumes (slice at the layer Z) and painted blocker strokes.
    bool hasVolumeBlockers = false;
    if (modifiers != nullptr)
        for (const auto& m : *modifiers)
            if (m.kind == ModifierKind::SupportBlocker && !m.mesh.empty()) { hasVolumeBlockers = true; break; }
    bool hasPaintBlockers = false;
    if (paints != nullptr)
        for (const auto& p : *paints)
            if (p.blocker) { hasPaintBlockers = true; break; }
    if (hasVolumeBlockers || hasPaintBlockers) {
        for (int i = 0; i < n; ++i) {
            if (output[i].empty()) continue;
            Paths2 block;
            if (hasVolumeBlockers) {
                for (const auto& mv : *modifiers) {
                    if (mv.kind != ModifierKind::SupportBlocker || mv.mesh.empty()) continue;
                    auto sl = MeshOps::sliceAtZ(mv.mesh, layerZ[i]);
                    block.insert(block.end(), sl.loops.begin(), sl.loops.end());
                }
            }
            if (hasPaintBlockers) {
                for (const auto& pr : *paints) {
                    if (!pr.blocker) continue;
                    for (const auto& pt : pr.points) block.push_back(circlePath(pt, std::max(0.5, pr.radius)));
                }
            }
            if (block.empty()) continue;
            block = Polygons::unite(block);
            output[i] = Polygons::difference(output[i], block);
        }
    }
    return output;
}

} // namespace Supports
} // namespace ss
