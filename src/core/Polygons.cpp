// SlicerStudio - 2D polygon helpers (offsets, booleans, clipping, stitching) on top of Clipper2
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Polygons.hpp"

#include "clipper2/clipper.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>

namespace ss {
namespace Polygons {

namespace {

constexpr int Precision = 4; // 0.0001 mm

Clipper2Lib::PathD toClipper(const Path2& p) {
    Clipper2Lib::PathD r;
    r.reserve(p.size());
    for (const auto& v : p) r.emplace_back(v.x, v.y);
    return r;
}

Clipper2Lib::PathsD toClipper(const Paths2& ps) {
    Clipper2Lib::PathsD r;
    for (const auto& p : ps)
        if (p.size() >= 3) r.push_back(toClipper(p));
    return r;
}

Paths2 fromClipper(const Clipper2Lib::PathsD& ps) {
    Paths2 r;
    for (const auto& p : ps) {
        if (p.size() < 3) continue;
        Path2 q;
        q.reserve(p.size());
        for (const auto& v : p) q.emplace_back(v.x, v.y);
        r.push_back(std::move(q));
    }
    return r;
}

long long key(double x, double y) {
    long long ix = (long long)std::llround(x * 10000.0);
    long long iy = (long long)std::llround(y * 10000.0);
    return (ix << 32) ^ (iy & 0xffffffffLL);
}

} // namespace

double signedArea(const Path2& p) {
    double a = 0.0;
    int n = (int)p.size();
    for (int i = 0; i < n; ++i) {
        const Vec2& a0 = p[i];
        const Vec2& a1 = p[(i + 1) % n];
        a += a0.x * a1.y - a1.x * a0.y;
    }
    return a * 0.5;
}

double pathArea(const Path2& p) { return std::abs(signedArea(p)); }

double pathsArea(const Paths2& ps) {
    double total = 0.0;
    for (const auto& p : ps) total += signedArea(p);
    return std::abs(total);
}

double pathLength(const Path2& p, bool closed) {
    if (p.size() < 2) return 0.0;
    double len = 0.0;
    for (size_t i = 1; i < p.size(); ++i) len += (p[i] - p[i - 1]).length();
    if (closed) len += (p.front() - p.back()).length();
    return len;
}

Paths2 unite(const Paths2& input) {
    auto subj = toClipper(input);
    if (subj.empty()) return Paths2();
    return fromClipper(Clipper2Lib::Union(subj, Clipper2Lib::FillRule::NonZero, Precision));
}

Paths2 offset(const Paths2& input, double delta, bool roundJoin) {
    auto subj = toClipper(input);
    if (subj.empty()) return Paths2();
    Clipper2Lib::PathsD sol = Clipper2Lib::InflatePaths(subj, delta,
        roundJoin ? Clipper2Lib::JoinType::Round : Clipper2Lib::JoinType::Miter,
        Clipper2Lib::EndType::Polygon, 2.0, Precision, 0.01);
    if (sol.empty()) return Paths2();
    Clipper2Lib::PathsD cleaned = Clipper2Lib::Union(sol, Clipper2Lib::FillRule::Positive, Precision);
    return fromClipper(cleaned);
}

Paths2 offsetOpen(const Paths2& input, double delta) {
    auto subj = toClipper(input);
    if (subj.empty()) return Paths2();
    Clipper2Lib::PathsD sol = Clipper2Lib::InflatePaths(subj, delta, Clipper2Lib::JoinType::Round,
        Clipper2Lib::EndType::Round, 2.0, Precision, 0.01);
    if (sol.empty()) return Paths2();
    return fromClipper(Clipper2Lib::Union(sol, Clipper2Lib::FillRule::Positive, Precision));
}

Paths2 intersect(const Paths2& subject, const Paths2& clip) {
    auto a = toClipper(subject);
    auto b = toClipper(clip);
    if (a.empty() || b.empty()) return Paths2();
    return fromClipper(Clipper2Lib::Intersect(a, b, Clipper2Lib::FillRule::NonZero, Precision));
}

Paths2 difference(const Paths2& subject, const Paths2& clip) {
    auto a = toClipper(subject);
    if (a.empty()) return Paths2();
    auto b = toClipper(clip);
    if (b.empty()) return unite(subject);
    return fromClipper(Clipper2Lib::Difference(a, b, Clipper2Lib::FillRule::NonZero, Precision));
}

Paths2 clipLine(Vec2 a, Vec2 b, const Paths2& clipOutlines) {
    Paths2 result;
    if (clipOutlines.empty()) return result;
    Vec2 d = b - a;
    double len2 = d.lengthSq();
    if (len2 < 1e-18) return result;
    std::vector<double> ts;
    for (const auto& poly : clipOutlines) {
        int n = (int)poly.size();
        for (int i = 0, j = n - 1; i < n; j = i++) {
            Vec2 p = poly[i];
            Vec2 q = poly[j];
            // Half-open rule on the line parameter avoids double counting shared vertices.
            double denom = (q.x - p.x) * d.y - (q.y - p.y) * d.x;
            if (std::abs(denom) < 1e-15) continue;
            double t = ((p.x - a.x) * (q.y - p.y) - (p.y - a.y) * (q.x - p.x)) / -denom;
            double u = ((p.x - a.x) * d.y - (p.y - a.y) * d.x) / -denom;
            if (u >= 0.0 && u < 1.0 && t > 0.0 && t < 1.0) ts.push_back(t);
        }
    }
    if (ts.size() < 2) return result;
    std::sort(ts.begin(), ts.end());
    for (size_t k = 0; k + 1 < ts.size(); k += 2) {
        if (ts[k + 1] - ts[k] < 1e-12) continue;
        result.push_back(Path2{a + d * ts[k], a + d * ts[k + 1]});
    }
    return result;
}

Path2 simplify(const Path2& p, double minDist) {
    Path2 r;
    double d2 = minDist * minDist;
    for (const auto& v : p)
        if (r.empty() || (v - r.back()).lengthSq() > d2) r.push_back(v);
    while (r.size() > 1 && (r.front() - r.back()).lengthSq() <= d2) r.pop_back();
    return r;
}

Paths2 simplify(const Paths2& ps, double minDist) {
    Paths2 r;
    for (const auto& p : ps) {
        Path2 s = simplify(p, minDist);
        if (s.size() >= 3) r.push_back(std::move(s));
    }
    return r;
}

Paths2 rotate(const Paths2& ps, Vec2 origin, double degrees) {
    double rad = degrees * Math::PI / 180.0;
    double c = std::cos(rad), s = std::sin(rad);
    Paths2 r;
    r.reserve(ps.size());
    for (const auto& p : ps) {
        Path2 q;
        q.reserve(p.size());
        for (const auto& v : p) {
            Vec2 d = v - origin;
            q.emplace_back(origin.x + d.x * c - d.y * s, origin.y + d.x * s + d.y * c);
        }
        r.push_back(std::move(q));
    }
    return r;
}

bool bounds(const Paths2& ps, Vec2& minPt, Vec2& maxPt) {
    bool any = false;
    minPt = Vec2(1e300, 1e300);
    maxPt = Vec2(-1e300, -1e300);
    for (const auto& p : ps)
        for (const auto& v : p) {
            any = true;
            minPt.x = std::min(minPt.x, v.x); minPt.y = std::min(minPt.y, v.y);
            maxPt.x = std::max(maxPt.x, v.x); maxPt.y = std::max(maxPt.y, v.y);
        }
    return any;
}

bool pointInPaths(const Paths2& outline, Vec2 p) {
    int crossings = 0;
    for (const auto& poly : outline) {
        int n = (int)poly.size();
        for (int i = 0, j = n - 1; i < n; j = i++) {
            Vec2 a = poly[i];
            Vec2 b = poly[j];
            if (((a.y > p.y) != (b.y > p.y)) && (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)) ++crossings;
        }
    }
    return (crossings & 1) != 0;
}

Paths2 stitchSegments(const std::vector<std::pair<Vec2, Vec2>>& segments, double maxGap) {
    Paths2 outLoops;
    std::vector<std::pair<Vec2, Vec2>> segs;
    for (const auto& s : segments)
        if ((s.second - s.first).length() >= 1e-6) segs.push_back(s);
    int n = (int)segs.size();
    std::vector<bool> used(n, false);
    std::unordered_map<long long, std::vector<int>> startsAt, endsAt;
    for (int i = 0; i < n; ++i) {
        long long ka = key(segs[i].first.x, segs[i].first.y);
        long long kb = key(segs[i].second.x, segs[i].second.y);
        startsAt[ka].push_back(i);
        endsAt[kb].push_back(i);
    }

    for (int i = 0; i < n; ++i) {
        if (used[i]) continue;
        used[i] = true;
        Path2 loop{segs[i].first, segs[i].second};
        Vec2 start = loop[0];
        bool closed = false;
        while (!closed) {
            Vec2 tail = loop.back();
            if ((tail - start).length() < 1e-4 && loop.size() >= 3) break;
            bool found = false;
            auto it = startsAt.find(key(tail.x, tail.y));
            if (it != startsAt.end()) {
                for (int j : it->second) {
                    if (used[j]) continue;
                    used[j] = true;
                    loop.push_back(segs[j].second);
                    found = true;
                    break;
                }
            }
            if (found) {
                if ((loop.back() - start).length() < 1e-4) closed = true;
                continue;
            }
            auto it2 = endsAt.find(key(tail.x, tail.y));
            if (it2 != endsAt.end()) {
                for (int j : it2->second) {
                    if (used[j]) continue;
                    used[j] = true;
                    loop.push_back(segs[j].first);
                    found = true;
                    break;
                }
            }
            if (found) continue;
            // Nearest free endpoint within maxGap.
            double best = maxGap;
            int bestIdx = -1;
            bool bestRev = false;
            for (int j = 0; j < n; ++j) {
                if (used[j]) continue;
                double d0 = (segs[j].first - tail).length();
                if (d0 < best) { best = d0; bestIdx = j; bestRev = false; }
                double d1 = (segs[j].second - tail).length();
                if (d1 < best) { best = d1; bestIdx = j; bestRev = true; }
            }
            if (bestIdx >= 0) {
                used[bestIdx] = true;
                loop.push_back(bestRev ? segs[bestIdx].first : segs[bestIdx].second);
            } else {
                break;
            }
        }
        if (loop.size() >= 4 && (loop.back() - loop.front()).length() < maxGap) {
            loop.pop_back();
            if (loop.size() >= 3) outLoops.push_back(std::move(loop));
        }
    }
    return outLoops;
}

} // namespace Polygons
} // namespace ss
