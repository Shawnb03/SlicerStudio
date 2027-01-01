// SlicerStudio - slicing engine (layer grid with Z-axis contouring, nested perimeters with seam control,
// variable-width walls, infill patterns, solid infill with gap fill and ironing, fuzzy skin, scarf joints,
// modifiers, supports with interface layers, statistics)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Slicer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace ss {

namespace {

// ---------------------------------------------------------------------------------------
// Z-axis contouring helpers
// ---------------------------------------------------------------------------------------

// Adaptive layer height from local surface slope at height z.
double adaptiveHeightAt(const Mesh& mesh, const Settings& s, double z) {
    double weightSum = 0.0, horizontalSum = 0.0;
    for (const auto& t : mesh.triangles) {
        Vec3 a = mesh.vertices[t.a];
        Vec3 b = mesh.vertices[t.b];
        Vec3 c = mesh.vertices[t.c];
        double zmin = std::min(a.z, std::min(b.z, c.z));
        double zmax = std::max(a.z, std::max(b.z, c.z));
        if (z < zmin || z > zmax) continue;
        Vec3 n = (b - a).cross(c - a);
        double len = n.length();
        if (len < 1e-12) continue;
        n = n / len;
        // |n.z| is 1 on horizontal faces and 0 on vertical walls.
        double w = 1.0;
        weightSum += w;
        horizontalSum += w * std::abs(n.z);
    }
    double minH = std::min((double)s.zContourMinHeight, (double)s.zContourMaxHeight);
    double maxH = std::max((double)s.zContourMinHeight, (double)s.zContourMaxHeight);
    if (weightSum <= 1e-9) return (double)s.layerHeight;
    double f = Math::clamp((horizontalSum / weightSum) * (double)s.zContourDetail, 0.0, 1.0);
    return maxH - (maxH - minH) * f;
}

double profileHeightAt(const std::vector<Vec2>& profile, double z, double fallback) {
    if (profile.empty()) return fallback;
    if (z <= profile[0].x) return profile[0].y;
    if (z >= profile.back().x) return profile.back().y;
    for (size_t i = 1; i < profile.size(); ++i) {
        if (z <= profile[i].x) {
            Vec2 a = profile[i - 1];
            Vec2 b = profile[i];
            double t = (b.x - a.x) > 1e-12 ? (z - a.x) / (b.x - a.x) : 0.0;
            return a.y + (b.y - a.y) * t;
        }
    }
    return profile.back().y;
}

Settings effectiveForZ(const Settings& baseSettings, const std::vector<ZRangeOverride>& ranges, double z) {
    SettingsDelta d;
    for (const auto& r : ranges) {
        double lo = std::min(r.startZ, r.endZ), hi = std::max(r.startZ, r.endZ);
        if (z > lo && z <= hi)
            for (const auto& kv : r.values.items()) d[kv.first] = kv.second;
    }
    return d.isEmpty() ? baseSettings : SettingsOps::applyDelta(baseSettings, d);
}

// ---------------------------------------------------------------------------------------
// Bridge detection
// ---------------------------------------------------------------------------------------

struct BridgeSegments {
    std::vector<char> bridge; // one flag per segment of the closed loop
    double longestChord = 0.0;
    double angleDeg = 0.0;
};

// Finds straight closed-loop segments that cross air (the segment midpoint is not on the
// supported outline below). A run of such segments that forms a straight chord between two
// supported segments is a bridge. `ptsIn` is the closed loop (a repeated closing point is
// allowed); `support` is the grown outline of the layer below.
BridgeSegments detectBridgeSegments(const Path2& ptsIn, const Paths2& support, double minChord, double maxDeviation) {
    BridgeSegments out;
    Path2 P = ptsIn;
    if (P.size() > 1 && (P.front() - P.back()).length() < 1e-9) P.pop_back();
    const int m = (int)P.size();
    if (m < 3) return out;
    out.bridge.assign((size_t)m, 0);
    std::vector<char> open((size_t)m, 0);
    for (int k = 0; k < m; ++k) {
        Vec2 a = P[(size_t)k], b = P[(size_t)((k + 1) % m)];
        Vec2 mid = (a + b) * 0.5;
        open[(size_t)k] = Polygons::pointInPaths(support, mid) ? 0 : 1;
    }
    int start = -1;
    for (int k = 0; k < m; ++k)
        if (!open[(size_t)k]) { start = k; break; }
    if (start < 0) return out; // the whole loop is over air: an overhang, not a bridge
    int k = 0;
    while (k < m) {
        if (!open[(size_t)((start + k) % m)]) { ++k; continue; }
        int runLen = 0;
        while (k < m && open[(size_t)((start + k) % m)]) { ++runLen; ++k; }
        int a = (start + k - runLen) % m;
        int b = (start + k - 1) % m;
        Vec2 pa = P[(size_t)a];
        Vec2 pb = P[(size_t)((b + 1) % m)];
        double L = (pb - pa).length();
        if (L < minChord) continue;
        Vec2 dir = (pb - pa) / L;
        bool straight = true;
        for (int t = 0; t < runLen; ++t) {
            Vec2 q = P[(size_t)((a + t) % m)];
            if (std::abs((q - pa).cross(dir)) > maxDeviation) { straight = false; break; }
        }
        if (!straight) continue;
        for (int t = 0; t < runLen; ++t) out.bridge[(size_t)((a + t) % m)] = 1;
        if (L > out.longestChord) {
            out.longestChord = L;
            double ang = std::atan2(pb.y - pa.y, pb.x - pa.x) * 180.0 / Math::PI;
            while (ang < 0.0) ang += 180.0;
            while (ang >= 180.0) ang -= 180.0;
            out.angleDeg = ang;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------------------
// Toolpath builder
// ---------------------------------------------------------------------------------------

class Builder {
public:
    const Settings& s;
    std::vector<ToolMove>& moves;
    double filamentArea;
    Vec3 pos;
    bool hasPos = false;
    bool retracted = false;
    int curLayer = 0;
    double curLayerZ = 0.0;
    double curLayerH = 0.2;
    Vec2 lastSeam;
    bool hasSeam = false;
    int tool = 0;
    // Grown outline of the layer below (set per layer). Outer-wall pieces whose midpoint is not
    // on it cross air; straight runs become bridges.
    const Paths2* bridgeSupport = nullptr;
    std::array<double, FEATURE_COUNT> featureTime{};
    std::array<double, FEATURE_COUNT> featureFilament{};

    Builder(const Settings& settings, std::vector<ToolMove>& outMoves, int toolIndex = 0)
        : s(settings), moves(outMoves), tool(toolIndex) {
        double fd = std::max(0.5, (double)settings.filamentDiameter);
        if (tool >= 0 && tool < (int)settings.extruders.size())
            fd = std::max(0.5, settings.extruders[(size_t)tool].filamentDiameter);
        filamentArea = Math::PI * (fd * 0.5) * (fd * 0.5);
    }

    void emitMove(Vec3 to, double speed, double extrusion, Feature feature) {
        double len = (to - pos).length();
        if (len < 1e-9 && std::abs(extrusion) < 1e-9) return;
        ToolMove m;
        m.from = pos;
        m.to = to;
        m.speed = std::max(1.0, speed);
        m.extrusion = extrusion;
        m.feature = feature;
        m.layer = curLayer;
        m.tool = tool;
        moves.push_back(m);
        double t = len > 1e-9 ? len / m.speed : std::abs(extrusion) / m.speed;
        featureTime[(int)feature] += t;
        if (extrusion > 0 && feature != Feature::Travel) featureFilament[(int)feature] += extrusion;
        pos = to;
    }

    // Travel with retraction and optional Z hop. Ends at (target.x, target.y, curLayerZ).
    void travelTo(Vec2 target) {
        Vec3 dst(target.x, target.y, curLayerZ);
        if (!hasPos) {
            emitMove(dst, (double)s.travelSpeed, 0.0, Feature::Travel);
            hasPos = true;
            retracted = false;
            return;
        }
        double dist = (Vec2(pos.x, pos.y) - target).length();
        bool needRetract = s.getBool("retractEnabled") && (double)s.retractLength > 1e-6 && !retracted && dist > (double)s.retractMinTravel;
        if (needRetract) {
            emitMove(pos, (double)s.retractSpeed, -(double)s.retractLength, Feature::Travel);
            retracted = true;
        }
        double lift = needRetract && (double)s.retractLift > 1e-6 ? (double)s.retractLift : 0.0;
        if (lift > 0) emitMove(Vec3(pos.x, pos.y, pos.z + lift), (double)s.travelSpeed, 0.0, Feature::Travel);
        if (dist > 1e-9) emitMove(Vec3(target.x, target.y, pos.z), (double)s.travelSpeed, 0.0, Feature::Travel);
        if (std::abs(pos.x - target.x) > 1e-9 || std::abs(pos.y - target.y) > 1e-9)
            emitMove(Vec3(target.x, target.y, pos.z), (double)s.travelSpeed, 0.0, Feature::Travel);
        if (std::abs(pos.z - curLayerZ) > 1e-9)
            emitMove(Vec3(pos.x, pos.y, curLayerZ), (double)s.travelSpeed, 0.0, Feature::Travel);
        if (retracted) {
            emitMove(pos, (double)s.retractSpeed, (double)s.retractLength, Feature::Travel);
            retracted = false;
        }
    }

    void beginLayer(int layer, double z, double h) {
        curLayer = layer;
        curLayerZ = z;
        curLayerH = h;
    }

    double featureSpeed(double speed) const {
        double sp = speed;
        if (curLayer == 0) sp = std::min(sp, (double)s.firstLayerSpeed);
        return std::max(1.0, sp);
    }

    // Emits one polyline. width = 0 uses the process line width. flowFactor scales the extrusion
    // (ironing, scarf joint). Fuzzy skin (outer wall) and scarf joints (outer wall, closed) are
    // applied here using the active settings.
    void emitPolyline(const Path2& ptsIn, bool closed, Feature feature, double speed, double width = 0.0, double flowFactor = 1.0) {
        if (ptsIn.size() < 2) return;
        double w = width > 1e-6 ? width : (double)s.lineWidth;
        // Per-feature overrides: outer wall width and extra per-feature flow multipliers.
        if (feature == Feature::PerimeterOuter && width <= 1e-6 && (double)s.outerWallWidth > 1e-6)
            w = (double)s.outerWallWidth;
        double featureFlow = 1.0;
        switch (feature) {
            case Feature::PerimeterOuter: featureFlow = (double)s.flowOuterWall; break;
            case Feature::PerimeterInner: featureFlow = (double)s.flowInnerWall; break;
            case Feature::Infill: featureFlow = (double)s.flowInfill; break;
            case Feature::SolidInfill: featureFlow = (double)s.flowSolidInfill; break;
            case Feature::Support: case Feature::SupportInterface: featureFlow = (double)s.flowSupport; break;
            case Feature::Skirt: case Feature::Brim: featureFlow = (double)s.flowSkirt; break;
            case Feature::Bridge: featureFlow = (double)s.flowBridge; break;
            default: break;
        }
        flowFactor *= featureFlow;
        Path2 pts = ptsIn;
        if (closed) pts.push_back(pts[0]);

        // Fuzzy skin: resample the outer wall and offset every other point sideways.
        if (feature == Feature::PerimeterOuter && s.getBool("fuzzySkin") && (double)s.fuzzySkinThickness > 1e-6) {
            double step = std::max(0.1, (double)s.fuzzySkinPointDist);
            double th = (double)s.fuzzySkinThickness;
            std::vector<Vec2> fuzzy;
            fuzzy.push_back(pts[0]);
            int cnt = 1;
            for (size_t i = 1; i < pts.size(); ++i) {
                Vec2 a = pts[i - 1], b = pts[i];
                double len = (b - a).length();
                if (len < 1e-9) continue;
                int parts = std::max(1, (int)std::nearbyint(len / step));
                Vec2 dir = (b - a) / len;
                Vec2 nrm = dir.perp();
                for (int k = 1; k <= parts; ++k) {
                    Vec2 p = a + (b - a) * ((double)k / parts);
                    bool lastOfAll = i == pts.size() - 1 && k == parts;
                    if (!lastOfAll) {
                        double f = ((cnt % 2) == 0 ? 1.0 : -1.0) * th * 0.5;
                        p = p + nrm * f;
                        ++cnt;
                    }
                    fuzzy.push_back(p);
                }
            }
            pts = std::move(fuzzy);
        }

        // Bridge runs: outer-wall pieces that span air between two supported parts print at
        // the bridge speed with the bridge flow and are tagged as Bridge moves.
        std::vector<char> bridgeSeg;
        if (feature == Feature::PerimeterOuter && closed && bridgeSupport != nullptr && !bridgeSupport->empty()) {
            BridgeSegments bs = detectBridgeSegments(pts, *bridgeSupport, std::max(2.0, w * 2.0), 0.15);
            if (bs.longestChord > 0.0) bridgeSeg = std::move(bs.bridge);
        }

        travelTo(pts[0]);
        double sp = featureSpeed(speed);
        double total = 0.0;
        for (size_t i = 1; i < pts.size(); ++i) total += (pts[i] - pts[i - 1]).length();
        double scarfLen = 0.0;
        if (closed && feature == Feature::PerimeterOuter && s.getBool("scarfJoint") && (double)s.scarfJointLength > 1e-6)
            scarfLen = std::min((double)s.scarfJointLength, total * 0.45);
        double travelled = 0.0;
        for (size_t i = 1; i < pts.size(); ++i) {
            double len = (pts[i] - pts[i - 1]).length();
            if (len < 1e-9) continue;
            bool isBridge = (size_t)(i - 1) < bridgeSeg.size() && bridgeSeg[(size_t)(i - 1)] != 0;
            double flow = (double)s.extrusionMultiplier * (isBridge ? (double)s.flowBridge : flowFactor);
            if (curLayer == 0) flow *= Math::clamp((double)s.firstLayerFlow, 0.1, 3.0);
            if (scarfLen > 1e-6 && !isBridge) {
                // Taper the flow at the start and at the end of the loop: the seam becomes a scarf ramp.
                if (travelled < scarfLen) flow *= 0.25 + 0.75 * (travelled / scarfLen);
                else if (total - travelled < scarfLen) flow *= 0.25 + 0.75 * ((total - travelled) / scarfLen);
            }
            double e = len * w * curLayerH / filamentArea * flow;
            double segSp = isBridge ? featureSpeed((double)s.bridgeSpeed) : sp;
            emitMove(Vec3(pts[i].x, pts[i].y, curLayerZ), segSp, e, isBridge ? Feature::Bridge : feature);
            travelled += len;
        }
        hasPos = true;
        retracted = false;
    }
};

// Rotates a closed loop so it starts at the seam point chosen by the seam setting or paint.
Path2 rotateToSeam(Builder& b, const Path2& p, int loopIndex, const std::vector<Vec2>* seamPaints) {
    if (p.size() < 3) return p;
    const Settings& s = b.s;
    size_t best = 0;
    if (seamPaints != nullptr && !seamPaints->empty()) {
        double bd = std::numeric_limits<double>::max();
        for (const auto& pp : *seamPaints)
            for (size_t i = 0; i < p.size(); ++i) {
                double d = (p[i] - pp).lengthSq();
                if (d < bd) { bd = d; best = i; }
            }
    } else {
        int mode = (int)std::nearbyint((double)s.seamPosition);
        if (mode == 1 && b.hasSeam) { // Aligned
            double bd = std::numeric_limits<double>::max();
            for (size_t i = 0; i < p.size(); ++i) {
                double d = (p[i] - b.lastSeam).lengthSq();
                if (d < bd) { bd = d; best = i; }
            }
        } else if (mode == 2) { // Rear: smallest Y, then nearest to X = 0
            double bs = std::numeric_limits<double>::max();
            for (size_t i = 0; i < p.size(); ++i) {
                double sc = p[i].y * 1000.0 + std::abs(p[i].x);
                if (sc < bs) { bs = sc; best = i; }
            }
        } else if (mode == 3) { // Random (deterministic per layer and loop)
            uint32_t h = (uint32_t)b.curLayer * 2654435761u ^ (uint32_t)(loopIndex * 40503 + 12345) ^ (uint32_t)(p.size() * 97);
            h ^= h >> 13;
            h *= 0x5bd1e995u;
            h ^= h >> 15;
            best = (size_t)(h % (uint32_t)p.size());
        } else { // Nearest (0), or Aligned without a previous seam
            Vec2 cur(b.pos.x, b.pos.y);
            double bd = std::numeric_limits<double>::max();
            for (size_t i = 0; i < p.size(); ++i) {
                double d = (p[i] - cur).lengthSq();
                if (d < bd) { bd = d; best = i; }
            }
        }
    }
    if (best == 0) return p;
    Path2 q;
    q.reserve(p.size());
    for (size_t i = 0; i < p.size(); ++i) q.push_back(p[(best + i) % p.size()]);
    return q;
}

void emitPaths(Builder& b, const Paths2& pathsIn, bool closed, Feature feature, double speed,
    bool applySeam = false, const std::vector<Vec2>* seamPaints = nullptr, double flowFactor = 1.0, double width = 0.0) {
    std::vector<Path2> paths;
    for (const auto& p : pathsIn)
        if (p.size() >= 2) paths.push_back(p);
    if (paths.empty()) return;
    Vec2 cur(b.pos.x, b.pos.y);
    std::vector<bool> used(paths.size(), false);
    int loopIndex = 0;
    for (size_t k = 0; k < paths.size(); ++k) {
        int best = -1;
        double bestD = std::numeric_limits<double>::max();
        bool rev = false;
        for (size_t i = 0; i < paths.size(); ++i) {
            if (used[i]) continue;
            double d0 = (paths[i][0] - cur).length();
            if (d0 < bestD) { bestD = d0; best = (int)i; rev = false; }
            if (!closed) {
                double d1 = (paths[i].back() - cur).length();
                if (d1 < bestD) { bestD = d1; best = (int)i; rev = true; }
            }
        }
        if (best < 0) break;
        used[(size_t)best] = true;
        Path2 p = paths[(size_t)best];
        if (rev) std::reverse(p.begin(), p.end());
        if (closed && applySeam) {
            p = rotateToSeam(b, p, loopIndex, seamPaints);
            b.lastSeam = p[0];
            b.hasSeam = true;
        }
        ++loopIndex;
        b.emitPolyline(p, closed, feature, speed, width, flowFactor);
        cur = closed ? p[0] : p.back();
    }
}

// One set of parallel infill lines clipped to a region.
Paths2 lineSet(const Paths2& region, double spacing, double angleDeg) {
    Paths2 output;
    if (region.empty() || spacing <= 1e-6) return output;
    Vec2 minPt, maxPt;
    if (!Polygons::bounds(region, minPt, maxPt)) return output;
    Vec2 center = (minPt + maxPt) * 0.5;
    Paths2 rotated = Polygons::rotate(region, center, -angleDeg);
    Vec2 rmin, rmax;
    if (!Polygons::bounds(rotated, rmin, rmax)) return output;
    double start = rmin.y + spacing * 0.5;
    for (double y = start; y < rmax.y; y += spacing) {
        Vec2 a(rmin.x - 1.0, y), c(rmax.x + 1.0, y);
        Paths2 clipped = Polygons::clipLine(a, c, rotated);
        for (auto& seg : clipped) output.push_back(std::move(seg));
    }
    return Polygons::rotate(output, center, angleDeg);
}

// Wavy or zigzag infill lines (used for gyroid and 3D honeycomb approximations). The wave makes
// the lines connect between layers: the phase moves with the layer index.
Paths2 wavyLines(const Paths2& region, double spacing, double amplitude, double wavelength, double angleDeg, double phase, bool zigzag) {
    Paths2 output;
    if (region.empty() || spacing <= 1e-6) return output;
    Vec2 minPt, maxPt;
    if (!Polygons::bounds(region, minPt, maxPt)) return output;
    Vec2 center = (minPt + maxPt) * 0.5;
    Paths2 rotated = Polygons::rotate(region, center, -angleDeg);
    Vec2 rmin, rmax;
    if (!Polygons::bounds(rotated, rmin, rmax)) return output;
    double stepX = std::max(0.2, std::min(0.6, spacing * 0.25));
    double start = rmin.y + spacing * 0.5;
    for (double y0 = start; y0 < rmax.y; y0 += spacing) {
        int curIdx = -1;
        for (double x = rmin.x; x <= rmax.x + 1e-9; x += stepX) {
            double u = x / std::max(0.5, wavelength);
            double wave;
            if (zigzag) {
                double f = u - std::floor(u);
                wave = 1.0 - 4.0 * std::abs(f - 0.5);
            } else {
                wave = std::sin(2.0 * Math::PI * u + phase);
            }
            Vec2 p(x, y0 + amplitude * wave);
            if (Polygons::pointInPaths(rotated, p)) {
                if (curIdx < 0) {
                    output.push_back(Path2());
                    curIdx = (int)output.size() - 1;
                }
                output[(size_t)curIdx].push_back(p);
            } else {
                curIdx = -1;
            }
        }
    }
    Paths2 cleaned;
    for (auto& p : output)
        if (p.size() >= 3) cleaned.push_back(std::move(p));
    return Polygons::rotate(cleaned, center, angleDeg);
}

Paths2 concentricLoops(const Paths2& region, double spacing) {
    Paths2 output;
    if (region.empty() || spacing <= 1e-6) return output;
    for (int k = 0; k < 2000; ++k) {
        Paths2 r = Polygons::offset(region, -spacing * (k + 0.5));
        if (r.empty()) break;
        for (auto& p : r) output.push_back(std::move(p));
    }
    return output;
}

// Sparse infill. Kinds: 0 Rectilinear, 1 Grid, 2 Triangles, 3 Concentric, 4 Gyroid (wave
// approximation), 5 Cubic, 6 3D honeycomb (zigzag approximation), 7 Lightning, 8 Adaptive cubic.
void emitSparseInfill(Builder& b, const Paths2& region, const Settings& eff, int layerIndex) {
    if (region.empty()) return;
    double density = Math::clamp((double)eff.infillDensity, 0.0, 100.0);
    if (density <= 0.01) return;
    int kind = (int)Math::clamp(std::nearbyint((double)eff.infillPattern), 0.0, 8.0);
    double angle = (double)eff.infillAngle;
    double lw = (double)eff.lineWidth;
    double infillSpeed = (double)eff.infillSpeed;
    if (kind == 3) {
        Paths2 loops = concentricLoops(region, lw / std::max(0.05, density / 100.0));
        emitPaths(b, loops, true, Feature::Infill, infillSpeed);
        return;
    }
    double spacing = lw / (density / 100.0);
    if (kind == 4) {
        Paths2 gy = wavyLines(region, spacing, spacing * 0.3, spacing * 4.0, angle + 45.0, layerIndex * Math::PI / 2.0, false);
        emitPaths(b, gy, false, Feature::Infill, infillSpeed);
        return;
    }
    if (kind == 6) {
        Paths2 hc = wavyLines(region, spacing, spacing * 0.35, spacing * 2.5, angle, layerIndex * Math::PI, true);
        emitPaths(b, hc, false, Feature::Infill, infillSpeed);
        return;
    }
    Paths2 lines;
    auto add = [&](double deg, double sp) {
        Paths2 l = lineSet(region, sp, deg);
        for (auto& p : l) lines.push_back(std::move(p));
    };
    switch (kind) {
        case 0:
            add(angle + (layerIndex % 2 == 1 ? 90.0 : 0.0), spacing);
            break;
        case 1:
            add(angle, spacing);
            add(angle + 90.0, spacing);
            break;
        case 2:
            add(angle, spacing);
            add(angle + 60.0, spacing);
            add(angle + 120.0, spacing);
            break;
        case 5: // Cubic: one direction per layer, turned 90 degrees on the next layer
            add(angle + 45.0 + (layerIndex % 2) * 90.0, spacing * 0.85);
            break;
        case 7: // Lightning: very sparse single lines (approximation; no branch network)
            add(angle + 45.0 + (layerIndex % 2) * 90.0, spacing * 2.5);
            break;
        case 8: // Adaptive cubic: cubic core with a denser band near the region boundary
        {
            double a = angle + 45.0 + (layerIndex % 2) * 90.0;
            add(a, spacing);
            Paths2 band = Polygons::difference(region, Polygons::offset(region, -3.0));
            if (!band.empty()) add(a + 90.0, spacing * 0.5);
            break;
        }
    }
    emitPaths(b, lines, false, Feature::Infill, infillSpeed);
}

void emitSolidInfill(Builder& b, const Paths2& region, const Settings& eff, int layerIndex) {
    if (region.empty()) return;
    double angle = 45.0 + (layerIndex % 2 == 1 ? 90.0 : 0.0);
    Paths2 lines = lineSet(region, (double)eff.lineWidth, angle);
    emitPaths(b, lines, false, Feature::SolidInfill, (double)eff.solidInfillSpeed);
}

// Prints the perimeters and infill of one zone (the whole model, or the part of a layer that one
// modifier volume covers). zs holds the settings that apply to the zone.
void printZone(Builder& b, const Paths2& model, const Settings& zs, int layerIndex, int bottomLayers, int topLayers,
    const Paths2& topSolid, const Paths2& exposedHere, const std::vector<Vec2>* seamPaints,
    const Paths2* bridgeHere = nullptr, double bridgeAngle = 0.0) {
    if (model.empty()) return;
    double lw = (double)zs.lineWidth;
    int per = (int)Math::clamp((double)zs.perimeters, 0.0, 20.0);
    Paths2 region;

    if (zs.getBool("arachneWalls") && per > 0) {
        // Arachne-style variable-width walls: fill the wall band with loops whose width follows
        // the local wall thickness. Wide regions use walls up to arachneMaxWidth; thin regions
        // get one or more thin loops instead of leaving an unfilled gap.
        double minW = Math::clamp((double)zs.arachneMinWidth, 0.08, 2.0);
        double maxW = std::max(lw, (double)zs.arachneMaxWidth);
        if (maxW < minW) maxW = minW;
        double target = per * lw;
        int nWalls = std::max(1, (int)std::ceil(target / maxW));
        double baseW = Math::clamp(target / nWalls, minW, maxW);
        Paths2 remaining = model;
        double budget = target;
        int loopsDone = 0;
        bool finished = false;
        for (int k = 0; k < per + 8 && !remaining.empty() && budget > minW * 0.45; ++k) {
            double area = Polygons::pathsArea(remaining);
            double perim = 0.0;
            for (const auto& lp : remaining) perim += Polygons::pathLength(lp, true);
            double meanWidth = perim > 1e-6 ? 2.0 * area / perim : baseW;
            Feature f = loopsDone == 0 ? Feature::PerimeterOuter : Feature::PerimeterInner;
            double sp = loopsDone == 0 ? (double)zs.outerPerimeterSpeed : (double)zs.perimeterSpeed;
            if (meanWidth <= maxW * 1.02) {
                // The remaining region is a thin wall: print its outline with the measured width.
                double w = Math::clamp(meanWidth, minW, maxW);
                if (loopsDone == 0) emitPaths(b, remaining, true, f, sp, true, seamPaints, 1.0, w);
                else {
                    for (const auto& lp : remaining) {
                        if (lp.size() < 3) continue;
                        b.emitPolyline(lp, true, f, sp, w);
                    }
                }
                remaining = Paths2();
                budget = 0.0;
                ++loopsDone;
                break;
            }
            double w = Math::clamp(std::min(baseW, meanWidth), minW, maxW);
            if (w > budget) w = budget;
            if (w < minW * 0.5) break;
            Paths2 loops = Polygons::offset(remaining, -w * 0.5);
            if (loops.empty()) {
                for (const auto& lp : remaining) {
                    if (lp.size() < 3) continue;
                    b.emitPolyline(lp, true, f, sp, Math::clamp(meanWidth, minW, maxW));
                }
                remaining = Paths2();
                budget = 0.0;
                ++loopsDone;
                break;
            }
            emitPaths(b, loops, true, f, sp, f == Feature::PerimeterOuter, seamPaints, 1.0, w);
            ++loopsDone;
            budget -= w;
            Paths2 next = Polygons::offset(remaining, -w);
            if (next.empty()) {
                remaining = Paths2();
                finished = true;
                break;
            }
            remaining = std::move(next);
        }
        (void)finished;
        region = remaining;
    } else {
        // Perimeters (outer wall first) with seam control.
        int kDone = 0;
        for (int k = 0; k < per; ++k) {
            Paths2 loops = Polygons::offset(model, -lw * (k + 0.5));
            if (loops.empty()) break;
            Feature f = k == 0 ? Feature::PerimeterOuter : Feature::PerimeterInner;
            double sp = k == 0 ? (double)zs.outerPerimeterSpeed : (double)zs.perimeterSpeed;
            emitPaths(b, loops, true, f, sp, f == Feature::PerimeterOuter, seamPaints);
            ++kDone;
        }

        // Variable-width walls: where fixed-width perimeters stop before reaching the requested
        // count, put a thin wall loop through the remaining core with the measured width.
        if (zs.getBool("variableWidthWalls") && kDone < per) {
            Paths2 core = kDone == 0 ? Paths2(model) : Polygons::offset(model, -kDone * lw);
            if (!core.empty()) {
                Paths2 thin = Polygons::offset(core, -lw * 0.3);
                if (thin.empty()) thin = core;
                for (const auto& lp : thin) {
                    if (lp.size() < 3) continue;
                    double area = Polygons::pathArea(lp), plen = Polygons::pathLength(lp, true);
                    double est = plen > 1e-6 ? 2.0 * area / plen : lw;
                    double w = Math::clamp(est, lw * 0.5, lw * 1.5);
                    b.emitPolyline(lp, true, Feature::PerimeterInner, (double)zs.perimeterSpeed, w);
                }
            }
        }

        region = per > 0 ? Polygons::offset(model, -per * lw) : Paths2(model);
        if (region.empty()) region = Polygons::offset(model, -std::max(0.0, (double)per - 0.5) * lw);
    }
    if (region.empty()) return;
    // Bridge fill: the part of the layer above air prints as straight lines along the bridge
    // direction at the bridge speed and flow (like PrusaSlicer), before the normal infill.
    Paths2 bridgeFill;
    if (bridgeHere != nullptr && !bridgeHere->empty()) {
        bridgeFill = Polygons::intersect(region, *bridgeHere);
        if (!bridgeFill.empty()) {
            Paths2 bl = lineSet(bridgeFill, lw, bridgeAngle);
            emitPaths(b, bl, false, Feature::Bridge, (double)zs.bridgeSpeed);
        }
    }
    Paths2 fillRegion = bridgeFill.empty() ? region : Polygons::difference(region, bridgeFill);
    if (fillRegion.empty()) return;
    Paths2 solidRegion;
    Paths2 sparseRegion;
    if (layerIndex < bottomLayers) {
        solidRegion = fillRegion;
    } else {
        if ((double)zs.infillDensity < 100.0 && topLayers > 0 && !topSolid.empty())
            solidRegion = Polygons::intersect(fillRegion, topSolid);
        if ((double)zs.infillDensity >= 100.0) solidRegion = fillRegion;
        else if (!solidRegion.empty()) sparseRegion = Polygons::difference(fillRegion, solidRegion);
        else sparseRegion = fillRegion;
    }
    emitSolidInfill(b, solidRegion, zs, layerIndex);

    // Gap fill: small slivers of the solid region that the solid lines did not cover.
    if (!solidRegion.empty() && zs.getBool("gapFill")) {
        double solidAngle = 45.0 + (layerIndex % 2 == 1 ? 90.0 : 0.0);
        Paths2 solidLines = lineSet(solidRegion, (double)zs.lineWidth, solidAngle);
        Paths2 covered = Polygons::offsetOpen(solidLines, (double)zs.lineWidth * 0.45);
        Paths2 gaps = Polygons::difference(solidRegion, covered);
        if (!gaps.empty()) {
            Paths2 fill = lineSet(gaps, std::max(0.1, (double)zs.lineWidth * 0.9), solidAngle + 90.0);
            emitPaths(b, fill, false, Feature::GapFill, (double)zs.solidInfillSpeed);
        }
    }

    // Ironing: slow passes with a small flow over the real top surfaces.
    if (!solidRegion.empty() && zs.getBool("ironingEnabled") && !exposedHere.empty()) {
        Paths2 iron = Polygons::intersect(solidRegion, exposedHere);
        if (!iron.empty()) {
            double ia = 45.0 + (layerIndex % 2 == 1 ? 90.0 : 0.0);
            Paths2 il = lineSet(iron, std::max(0.05, (double)zs.lineWidth * 0.9), ia);
            emitPaths(b, il, false, Feature::Ironing, (double)zs.ironingSpeed, false, nullptr,
                Math::clamp((double)zs.ironingFlow, 0.0, 50.0) / 100.0);
        }
    }

    emitSparseInfill(b, sparseRegion, zs, layerIndex);
}

} // namespace

// ---------------------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------------------

namespace Slicer {

// Layer heights and Z tops for a mesh/settings pair. Z-range variable settings take part in the
// layer grid, so a layerHeight override inside a Z range changes the layer spacing there.
// Includes Z-axis contouring (automatic or manual profile).
std::vector<LayerInfo> computeLayers(const Mesh& mesh, const Settings& s, const std::vector<ZRangeOverride>* zRangesPtr) {
    std::vector<LayerInfo> layers;
    if (mesh.empty()) return layers;
    Aabb bb = mesh.bounds();
    if (!bb.valid()) return layers;
    double topZ = bb.max.z;
    if (topZ <= 1e-6) return layers;
    static const std::vector<ZRangeOverride> noRanges;
    const std::vector<ZRangeOverride>& zRanges = zRangesPtr != nullptr ? *zRangesPtr : noRanges;
    double maxZ = std::min(topZ, (double)s.bedSizeZ);
    Settings s0 = effectiveForZ(s, zRanges, 1e-3);
    double firstH = Math::clamp((double)s0.firstLayerHeight, 0.02, 3.0);
    bool contour = s.getBool("zContourEnabled");

    std::vector<double> heights;
    if (!contour) {
        heights.push_back(firstH);
        double z = firstH;
        while (z < maxZ - 1e-6 && heights.size() < 50000) {
            // The layer that starts at z uses the settings of that Z position.
            Settings se = effectiveForZ(s, zRanges, z + 1e-3);
            double h = Math::clamp((double)se.layerHeight, 0.02, 2.0);
            heights.push_back(h);
            z += h;
        }
    } else {
        // Walk Z on the nominal grid, pick an adaptive height for every layer, then smooth.
        std::vector<double> raw;
        double z = 0.0;
        int guard = 0;
        while (z < maxZ - 1e-6 && guard++ < 100000) {
            Settings se = effectiveForZ(s, zRanges, z + 1e-3);
            double nom = std::max(0.02, std::min(Math::clamp((double)se.layerHeight, 0.03, 1.0), std::max(0.05, (double)se.zContourMinHeight)));
            double h;
            if (raw.empty()) h = Math::clamp((double)se.firstLayerHeight, 0.02, 3.0);
            else if ((double)se.zContourMode >= 0.5 && !se.zContourProfile.empty()) h = profileHeightAt(se.zContourProfile, z, (double)se.layerHeight);
            else h = adaptiveHeightAt(mesh, se, z);
            double lo = std::min((double)se.zContourMinHeight, (double)se.zContourMaxHeight);
            double hi = std::max((double)se.zContourMinHeight, (double)se.zContourMaxHeight);
            h = Math::clamp(h, lo, hi);
            raw.push_back(h);
            z += nom;
        }
        int passes = (int)Math::clamp((double)s.zContourSmooth, 0.0, 10.0);
        for (int p = 0; p < passes && raw.size() > 3; ++p) {
            std::vector<double> sm = raw;
            for (size_t i = 2; i + 1 < raw.size(); ++i) sm[i] = (raw[i - 1] + 2.0 * raw[i] + raw[i + 1]) * 0.25;
            raw = std::move(sm);
        }
        heights = std::move(raw);
    }

    double zz = 0.0;
    int idx = 0;
    for (double h : heights) {
        if (zz >= maxZ - 1e-6) break;
        double top = zz + h;
        if (top > maxZ) top = maxZ;
        double actual = top - zz;
        if (actual < 0.01 && idx > 0) break;
        LayerInfo li;
        li.index = idx++;
        li.z = top;
        li.height = actual;
        layers.push_back(li);
        zz = top;
    }
    return layers;
}

SliceResult sliceMesh(const Mesh& meshIn, const Settings& settingsIn,
    const std::vector<ZRangeOverride>* zRangesPtr,
    std::function<void(int, int)> progress,
    const std::vector<ModifierVolume>* modifiers,
    const std::vector<PaintRegion>* supportPaints,
    const std::vector<Vec2>* seamPaintWorld,
    int tool) {
    static const std::vector<ZRangeOverride> noRanges;
    const std::vector<ZRangeOverride>& zRanges = zRangesPtr != nullptr ? *zRangesPtr : noRanges;
    SliceResult res;
    Settings baseSettings = settingsIn.clone();
    // Sanitise inputs.
    baseSettings.layerHeight = Math::clamp((double)baseSettings.layerHeight, 0.03, 1.0);
    baseSettings.firstLayerHeight = Math::clamp((double)baseSettings.firstLayerHeight, 0.03, 1.5);
    baseSettings.lineWidth = Math::clamp((double)baseSettings.lineWidth, 0.1, 3.0);
    baseSettings.perimeters = Math::clamp((double)baseSettings.perimeters, 0.0, 20.0);
    baseSettings.infillDensity = Math::clamp((double)baseSettings.infillDensity, 0.0, 100.0);
    baseSettings.bedSizeX = std::max(20.0, (double)baseSettings.bedSizeX);
    baseSettings.bedSizeY = std::max(20.0, (double)baseSettings.bedSizeY);
    baseSettings.bedSizeZ = std::max(10.0, (double)baseSettings.bedSizeZ);
    baseSettings.filamentDiameter = std::max(0.5, (double)baseSettings.filamentDiameter);
    res.used = baseSettings;

    if (meshIn.empty()) {
        res.error = "No mesh data to slice.";
        return res;
    }
    Aabb bb = meshIn.bounds();
    if (bb.max.z > (double)baseSettings.bedSizeZ + 0.01) {
        char buf[256];
        std::snprintf(buf, sizeof(buf),
            "Model is %.2f mm tall, taller than the bed Z size (%.1f mm). Slicing is clipped to the bed.",
            bb.max.z, (double)baseSettings.bedSizeZ);
        res.warnings.push_back(buf);
    }
    std::vector<LayerInfo> layers = computeLayers(meshIn, baseSettings, &zRanges);
    if (layers.empty()) {
        res.error = "Model is flat on the bed or below it. Use 'Place on Bed' first.";
        return res;
    }
    int n = (int)layers.size();
    res.layers = layers;

    std::vector<double> layerZ((size_t)n), layerH((size_t)n);
    for (int i = 0; i < n; ++i) {
        layerZ[i] = layers[i].z;
        layerH[i] = layers[i].height;
    }

    // Pass 1: slice the model at every layer.
    std::vector<Paths2> contours((size_t)n);
    for (int i = 0; i < n; ++i) {
        Slice2D sl = MeshOps::sliceAtZ(meshIn, layerZ[i]);
        contours[i] = !sl.loops.empty() ? Polygons::unite(sl.loops) : Paths2();
        if (progress) progress(1 + (int)(40.0 * (i + 1) / n), 100);
    }

    // Pass 2: supports (mesh, layer grid, modifier volumes and painted strokes).
    std::vector<Paths2> supportPolys = Supports::generate(meshIn, baseSettings, layerZ, layerH, contours,
        modifiers, supportPaints);
    if (progress) progress(50, 100);

    // Settings modifier volumes (non-empty overrides) act on their own XY region of each layer.
    std::vector<ModifierVolume> settingsMods;
    if (modifiers != nullptr)
        for (const auto& m : *modifiers)
            if (m.kind == ModifierKind::Settings && !m.overrides.isEmpty() && !m.mesh.empty()) settingsMods.push_back(m);

    // Pass 3: toolpaths.
    Builder b(baseSettings, res.moves, tool);

    // Base infill regions for top-surface detection.
    std::vector<Paths2> baseInfill((size_t)n);
    for (int i = 0; i < n; ++i) {
        Paths2 bi;
        if (contours[i].empty()) {
            bi = Paths2();
        } else {
            bi = (double)baseSettings.perimeters > 0.5
                ? Polygons::offset(contours[i], -(double)baseSettings.perimeters * (double)baseSettings.lineWidth)
                : contours[i];
            if (bi.empty() && (double)baseSettings.perimeters < 1.5) bi = contours[i];
        }
        baseInfill[i] = std::move(bi);
    }
    std::vector<Paths2> exposed((size_t)n);
    for (int i = 0; i < n; ++i) {
        Paths2 above = i + 1 < n ? baseInfill[i + 1] : Paths2();
        if (baseInfill[i].empty()) exposed[i] = Paths2();
        else if (above.empty()) exposed[i] = baseInfill[i];
        else exposed[i] = Polygons::difference(baseInfill[i], above);
    }

    int topLayers = (int)Math::clamp((double)baseSettings.solidTopLayers, 0.0, 30.0);
    int bottomLayers = (int)Math::clamp((double)baseSettings.solidBottomLayers, 0.0, 30.0);

    // Bridge detection: for each layer above the first, find straight unsupported spans of the
    // outer wall (outer wall over air between two supported parts). Such a span gives the
    // bridge direction, and the part of the layer with no material below becomes bridge fill.
    std::vector<Paths2> bridgeArea((size_t)n);
    std::vector<double> bridgeAngle((size_t)n, 0.0);
    {
        double lwB = (double)baseSettings.lineWidth;
        for (int i = 1; i < n; ++i) {
            if (contours[i].empty() || contours[i - 1].empty()) continue;
            Paths2 grown = Polygons::offset(contours[i - 1], lwB * 0.75 + 0.05);
            if (grown.empty()) continue;
            Paths2 outer = Polygons::offset(contours[i], -lwB * 0.5);
            if (outer.empty()) outer = contours[i];
            double bestChord = 0.0, bestAngle = 0.0;
            for (const auto& lp : outer) {
                BridgeSegments bs = detectBridgeSegments(lp, grown, std::max(2.0, lwB * 2.0), 0.15);
                if (bs.longestChord > bestChord) { bestChord = bs.longestChord; bestAngle = bs.angleDeg; }
            }
            if (bestChord <= 0.0) continue;
            Paths2 unsupported = Polygons::difference(contours[i], grown);
            if (Polygons::pathsArea(unsupported) < 0.25) continue;
            bridgeArea[(size_t)i] = std::move(unsupported);
            bridgeAngle[(size_t)i] = bestAngle;
        }
    }

    // Support interface layers: the top N layers of every support area are dense roof layers.
    int interfaceLayers = (int)Math::clamp((double)baseSettings.supportInterfaceLayers, 0.0, 10.0);
    std::vector<bool> supportTop((size_t)n, false);
    bool slopedSupports = Supports::supportTypeIndex(baseSettings) == 4 || Supports::supportTypeIndex(baseSettings) == 5;
    bool treeSupports = Supports::isTree(baseSettings);
    for (int i = 0; i < n; ++i) {
        if (supportPolys[i].empty()) continue;
        if (i + 1 >= n || supportPolys[i + 1].empty()) { supportTop[i] = true; continue; }
        if (slopedSupports) continue; // Fan/gusset grow downward; only the contact layer is a roof.
        Paths2 diff = Polygons::difference(supportPolys[i], supportPolys[i + 1]);
        if (treeSupports) {
            // Tree branches merge and bend on their way down. Only a real roof (a large
            // part of the branch ending here) is an interface layer; small changes where
            // two branches join are still normal support.
            double areaHere = Polygons::pathsArea(supportPolys[i]);
            if (areaHere > 1e-6 && Polygons::pathsArea(diff) > std::max(0.25, 0.5 * areaHere)) supportTop[i] = true;
        } else if (!diff.empty() && Polygons::pathsArea(diff) > 0.25) {
            supportTop[i] = true;
        }
    }

    for (int i = 0; i < n; ++i) {
        b.beginLayer(i, layerZ[i], layerH[i]);
        Settings eff = effectiveForZ(baseSettings, zRanges, layerZ[i]);
        Paths2 model = contours[i];
        Paths2 sup = supportPolys[i];
        double lw = (double)eff.lineWidth;
        Paths2 grownBelow;
        if (i > 0 && !contours[i - 1].empty() && !contours[i].empty())
            grownBelow = Polygons::offset(contours[i - 1], lw * 0.75 + 0.05);
        b.bridgeSupport = grownBelow.empty() ? nullptr : &grownBelow;

        // Skirt + brim on the first layer.
        if (i == 0) {
            Paths2 hull = model;
            if (!sup.empty())
                for (const auto& sp : sup) hull.push_back(sp);
            if (!hull.empty()) {
                hull = Polygons::unite(hull);
                int skirts = (int)Math::clamp((double)eff.skirtLoops, 0.0, 10.0);
                for (int k = 0; k < skirts; ++k) {
                    Paths2 sk = Polygons::offset(hull, (double)eff.skirtGap + lw * (k + 0.5));
                    emitPaths(b, sk, true, Feature::Skirt, (double)eff.skirtSpeed);
                }
                double brim = std::max(0.0, (double)eff.brimWidth);
                if (brim > 0.0 && !model.empty()) {
                    int count = (int)std::ceil(brim / lw);
                    for (int k = 0; k < count; ++k) {
                        double total = std::min(brim, lw * count);
                        double d = total - lw * k - lw * 0.5;
                        if (d <= 0.0) break;
                        Paths2 br = Polygons::offset(model, d);
                        emitPaths(b, br, true, Feature::Brim, (double)eff.skirtSpeed);
                    }
                }
            }
        }

        // Model zones: whole outline with the layer settings, split by settings modifier volumes.
        Paths2 topSolid;
        if (topLayers > 0) {
            for (int j = i; j < std::min(n, i + topLayers); ++j) {
                if (exposed[j].empty()) continue;
                for (const auto& ep : exposed[j]) topSolid.push_back(ep);
            }
            if (!topSolid.empty()) topSolid = Polygons::unite(topSolid);
        }
        if (!model.empty()) {
            if (settingsMods.empty()) {
                printZone(b, model, eff, i, bottomLayers, topLayers, topSolid, exposed[i], seamPaintWorld,
                    &bridgeArea[(size_t)i], bridgeAngle[(size_t)i]);
            } else {
                struct Zone { Paths2 region; Settings s; };
                std::vector<Zone> zones;
                Paths2 covered;
                for (const auto& mz : settingsMods) {
                    Paths2 mp = MeshOps::sliceAtZ(mz.mesh, layerZ[i]).loops;
                    if (mp.empty()) continue;
                    mp = Polygons::unite(mp);
                    Paths2 reg = Polygons::intersect(model, mp);
                    if (reg.empty()) continue;
                    zones.push_back(Zone{reg, SettingsOps::applyDelta(eff, mz.overrides)});
                    for (const auto& mpPath : mp) covered.push_back(mpPath);
                }
                if (zones.empty()) {
                    printZone(b, model, eff, i, bottomLayers, topLayers, topSolid, exposed[i], seamPaintWorld,
                        &bridgeArea[(size_t)i], bridgeAngle[(size_t)i]);
                } else {
                    covered = Polygons::unite(covered);
                    Paths2 rest = Polygons::difference(model, covered);
                    if (!rest.empty()) printZone(b, rest, eff, i, bottomLayers, topLayers, topSolid, exposed[i], seamPaintWorld,
                        &bridgeArea[(size_t)i], bridgeAngle[(size_t)i]);
                    for (const auto& z : zones) printZone(b, z.region, z.s, i, bottomLayers, topLayers, topSolid, exposed[i], seamPaintWorld,
                        &bridgeArea[(size_t)i], bridgeAngle[(size_t)i]);
                }
            }
        }

        // Supports.
        if (!sup.empty()) {
            bool tree = Supports::isTree(eff);
            bool snug = Supports::supportTypeIndex(eff) == 1;
            bool iface = false;
            if (interfaceLayers > 0) {
                for (int t = i; t <= std::min(n - 1, i + interfaceLayers - 1); ++t) {
                    if (supportTop[t]) { iface = true; break; }
                }
            }
            double ifaceSpacing = lw / (Math::clamp((double)eff.supportInterfaceDensity, 20.0, 100.0) / 100.0);

            if (tree) {
                // Each support polygon is a branch cross-section. Print three wall rings
                // and sparse infill with supportDensity inside. Fewer rings make a hollow
                // tube that breaks easily, so keep three rings for solid, strong branches.
                // Interface layers print dense rings to make a solid roof.
                Feature rf = iface ? Feature::SupportInterface : Feature::Support;
                double ringStep = iface ? ifaceSpacing : lw;
                Paths2 treeInner;
                for (const auto& loop : sup) {
                    Paths2 cur{loop};
                    const int rings = iface ? 24 : 3;
                    for (int ring = 0; ring < rings; ++ring) {
                        if (cur.empty()) break;
                        emitPaths(b, cur, true, rf, (double)eff.supportSpeed);
                        cur = Polygons::offset(cur, -ringStep);
                    }
                    if (!iface && !cur.empty())
                        treeInner.insert(treeInner.end(), cur.begin(), cur.end());
                }
                if (!iface && !treeInner.empty()) {
                    treeInner = Polygons::unite(treeInner);
                    double density = Math::clamp((double)eff.supportDensity, 2.0, 100.0);
                    double spacing = lw / (density / 100.0);
                    if (spacing <= lw + 1e-9) {
                        Paths2 cur = treeInner;
                        for (int ring = 0; ring < 24 && !cur.empty(); ++ring) {
                            emitPaths(b, cur, true, Feature::Support, (double)eff.supportSpeed);
                            cur = Polygons::offset(cur, -lw);
                        }
                    } else {
                        Paths2 lines = lineSet(treeInner, spacing, i % 2 == 1 ? 90.0 : 0.0);
                        emitPaths(b, lines, false, Feature::Support, (double)eff.supportSpeed);
                    }
                }
            } else {
                Paths2 inner = Polygons::offset(sup, -lw * 0.5);
                if (inner.empty()) inner = sup;
                if (iface) {
                    emitPaths(b, inner, true, Feature::SupportInterface, (double)eff.supportSpeed);
                    Paths2 lines = lineSet(inner, ifaceSpacing, i % 2 == 1 ? 90.0 : 0.0);
                    emitPaths(b, lines, false, Feature::SupportInterface, (double)eff.supportSpeed);
                } else if (snug) {
                    // Snug: solid columns, no sparse hatch.
                    emitPaths(b, inner, true, Feature::Support, (double)eff.supportSpeed);
                    Paths2 lines = lineSet(inner, lw, i % 2 == 1 ? 90.0 : 0.0);
                    emitPaths(b, lines, false, Feature::Support, (double)eff.supportSpeed);
                } else {
                    emitPaths(b, inner, true, Feature::Support, (double)eff.supportSpeed);
                    double density = Math::clamp((double)eff.supportDensity, 2.0, 100.0);
                    double spacing = lw / (density / 100.0);
                    Paths2 lines = lineSet(inner, spacing, i % 2 == 1 ? 90.0 : 0.0);
                    emitPaths(b, lines, false, Feature::Support, (double)eff.supportSpeed);
                }
            }
        }
        if (progress) progress(50 + (int)(50.0 * (i + 1) / n), 100);
    }

    // Feature stats.
    for (int f = 0; f < FEATURE_COUNT; ++f) {
        res.stats.byFeature[(size_t)f].timeSeconds = b.featureTime[(size_t)f];
        res.stats.byFeature[(size_t)f].filamentMm = b.featureFilament[(size_t)f];
    }
    res.stats.moves = (int)res.moves.size();
    res.stats.layers = n;
    // Each layer change costs a small amount of time (Z move + possible firmware wait).
    res.stats.byFeature[(int)Feature::Travel].timeSeconds += 0.25 * n;
    finalizeStats(res.stats, baseSettings);
    for (int f = 0; f < FEATURE_COUNT; ++f)
        if (res.stats.byFeature[(size_t)f].timeSeconds > 0.0 || res.stats.byFeature[(size_t)f].filamentMm > 0.0)
            res.featureOrder.push_back((Feature)f);
    res.ok = true;
    if (progress) progress(100, 100);
    return res;
}

void finalizeStats(SliceStats& stats, const Settings& settings) {
    double totalTime = 0.0, totalFil = 0.0;
    for (int f = 0; f < FEATURE_COUNT; ++f) {
        totalTime += stats.byFeature[(size_t)f].timeSeconds;
        totalFil += stats.byFeature[(size_t)f].filamentMm;
    }
    stats.timeSeconds = totalTime;
    stats.filamentMm = totalFil;
    double fd = std::max(0.5, (double)settings.filamentDiameter);
    double areaMm2 = Math::PI * (fd * 0.5) * (fd * 0.5);
    stats.filamentGrams = totalFil * areaMm2 * 0.001 * std::max(0.5, (double)settings.filamentDensity);
}

std::string formatDuration(double seconds) {
    if (seconds < 0) seconds = 0;
    long long total = (long long)std::nearbyint(seconds);
    long long h = total / 3600, m = (total % 3600) / 60, s = total % 60;
    char buf[64];
    if (h > 0) {
        std::snprintf(buf, sizeof(buf), "%lldh %02lldm %02llds", h, m, s);
        return buf;
    }
    if (m > 0) {
        std::snprintf(buf, sizeof(buf), "%lldm %02llds", m, s);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%llds", s);
    return buf;
}

std::string formatFilament(double mm) {
    char buf[64];
    if (mm >= 1000.0) {
        std::snprintf(buf, sizeof(buf), "%.2f m", mm / 1000.0);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%.1f mm", mm);
    return buf;
}

} // namespace Slicer

namespace Simulation {

double totalTime(const SliceResult& result) {
    return result.stats.timeSeconds;
}

Vec3 toolheadPosition(const SliceResult& result, double timeSeconds) {
    if (result.moves.empty()) return Vec3(0, 0, 0);
    if (timeSeconds <= 0.0) return result.moves.front().from;
    double t = 0.0;
    for (const auto& m : result.moves) {
        double len = (m.to - m.from).length();
        double moveTime = len > 1e-9 ? len / std::max(1.0, m.speed) : std::abs(m.extrusion) / std::max(1.0, m.speed);
        if (t + moveTime >= timeSeconds) {
            double f = moveTime > 1e-9 ? (timeSeconds - t) / moveTime : 1.0;
            f = Math::clamp(f, 0.0, 1.0);
            return m.from + (m.to - m.from) * f;
        }
        t += moveTime;
    }
    return result.moves.back().to;
}

} // namespace Simulation
} // namespace ss
