// SlicerStudio - extruded stroke-font text (embossed text geometry)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "TextEmboss.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <vector>

namespace ss {
namespace TextEmboss {

namespace {

// A segment on the 4 x 6 unit glyph grid: x0, y0, x1, y1.
using Seg = std::array<float, 4>;
using Glyph = std::vector<Seg>;

void addGlyph(std::map<char, Glyph>& font, char c, std::initializer_list<Seg> segs) {
    font[c] = Glyph(segs);
}

const std::map<char, Glyph>& font() {
    static const std::map<char, Glyph> f = [] {
        std::map<char, Glyph> g;
        addGlyph(g, 'A', {{0, 0, 2, 6}, {2, 6, 4, 0}, {1, 2.2f, 3, 2.2f}});
        addGlyph(g, 'B', {{0, 0, 0, 6}, {0, 6, 2.5f, 6}, {2.5f, 6, 4, 4.8f}, {4, 4.8f, 2.5f, 3.3f},
                          {2.5f, 3.3f, 0, 3.3f}, {2.5f, 3.3f, 4, 1.8f}, {4, 1.8f, 2.5f, 0}, {2.5f, 0, 0, 0}});
        addGlyph(g, 'C', {{4, 5, 3, 6}, {3, 6, 1, 6}, {1, 6, 0, 5}, {0, 5, 0, 1}, {0, 1, 1, 0},
                          {1, 0, 3, 0}, {3, 0, 4, 1}});
        addGlyph(g, 'D', {{0, 0, 0, 6}, {0, 6, 2.5f, 6}, {2.5f, 6, 4, 4.5f}, {4, 4.5f, 4, 1.5f},
                          {4, 1.5f, 2.5f, 0}, {2.5f, 0, 0, 0}});
        addGlyph(g, 'E', {{4, 6, 0, 6}, {0, 6, 0, 0}, {0, 0, 4, 0}, {0, 3, 3, 3}});
        addGlyph(g, 'F', {{4, 6, 0, 6}, {0, 6, 0, 0}, {0, 3, 3, 3}});
        addGlyph(g, 'G', {{4, 5, 3, 6}, {3, 6, 1, 6}, {1, 6, 0, 5}, {0, 5, 0, 1}, {0, 1, 1, 0},
                          {1, 0, 3, 0}, {3, 0, 4, 1}, {4, 1, 4, 3}, {4, 3, 2, 3}});
        addGlyph(g, 'H', {{0, 0, 0, 6}, {4, 0, 4, 6}, {0, 3, 4, 3}});
        addGlyph(g, 'I', {{1, 6, 3, 6}, {2, 6, 2, 0}, {1, 0, 3, 0}});
        addGlyph(g, 'J', {{4, 6, 4, 1}, {4, 1, 3, 0}, {3, 0, 1, 0}, {1, 0, 0, 1}});
        addGlyph(g, 'K', {{0, 0, 0, 6}, {4, 6, 0, 3}, {0, 3, 4, 0}});
        addGlyph(g, 'L', {{0, 6, 0, 0}, {0, 0, 4, 0}});
        addGlyph(g, 'M', {{0, 0, 0, 6}, {0, 6, 2, 3}, {2, 3, 4, 6}, {4, 6, 4, 0}});
        addGlyph(g, 'N', {{0, 0, 0, 6}, {0, 6, 4, 0}, {4, 0, 4, 6}});
        addGlyph(g, 'O', {{1, 6, 3, 6}, {3, 6, 4, 5}, {4, 5, 4, 1}, {4, 1, 3, 0}, {3, 0, 1, 0},
                          {1, 0, 0, 1}, {0, 1, 0, 5}, {0, 5, 1, 6}});
        addGlyph(g, 'P', {{0, 0, 0, 6}, {0, 6, 3, 6}, {3, 6, 4, 5}, {4, 5, 3, 3.5f}, {3, 3.5f, 0, 3.5f}});
        addGlyph(g, 'Q', {{1, 6, 3, 6}, {3, 6, 4, 5}, {4, 5, 4, 1}, {4, 1, 3, 0}, {3, 0, 1, 0},
                          {1, 0, 0, 1}, {0, 1, 0, 5}, {0, 5, 1, 6}, {2.5f, 1.5f, 4, 0}});
        addGlyph(g, 'R', {{0, 0, 0, 6}, {0, 6, 3, 6}, {3, 6, 4, 5}, {4, 5, 3, 3.5f}, {3, 3.5f, 0, 3.5f},
                          {2, 3.5f, 4, 0}});
        addGlyph(g, 'S', {{4, 5, 3, 6}, {3, 6, 1, 6}, {1, 6, 0, 5}, {0, 5, 1, 3}, {1, 3, 3, 3},
                          {3, 3, 4, 2}, {4, 2, 3, 0}, {3, 0, 1, 0}, {1, 0, 0, 1}});
        addGlyph(g, 'T', {{0, 6, 4, 6}, {2, 6, 2, 0}});
        addGlyph(g, 'U', {{0, 6, 0, 1}, {0, 1, 1, 0}, {1, 0, 3, 0}, {3, 0, 4, 1}, {4, 1, 4, 6}});
        addGlyph(g, 'V', {{0, 6, 2, 0}, {2, 0, 4, 6}});
        addGlyph(g, 'W', {{0, 6, 1, 0}, {1, 0, 2, 3}, {2, 3, 3, 0}, {3, 0, 4, 6}});
        addGlyph(g, 'X', {{0, 0, 4, 6}, {0, 6, 4, 0}});
        addGlyph(g, 'Y', {{0, 6, 2, 3}, {2, 3, 4, 6}, {2, 3, 2, 0}});
        addGlyph(g, 'Z', {{0, 6, 4, 6}, {4, 6, 0, 0}, {0, 0, 4, 0}});

        addGlyph(g, '0', {{1, 6, 3, 6}, {3, 6, 4, 5}, {4, 5, 4, 1}, {4, 1, 3, 0}, {3, 0, 1, 0},
                          {1, 0, 0, 1}, {0, 1, 0, 5}, {0, 5, 1, 6}, {1.5f, 1.5f, 2.5f, 4.5f}});
        addGlyph(g, '1', {{1, 5, 2, 6}, {2, 6, 2, 0}, {1, 0, 3, 0}});
        addGlyph(g, '2', {{0, 5, 1, 6}, {1, 6, 3, 6}, {3, 6, 4, 5}, {4, 5, 0, 0}, {0, 0, 4, 0}});
        addGlyph(g, '3', {{0, 5, 1, 6}, {1, 6, 3, 6}, {3, 6, 4, 5}, {4, 5, 3, 3.2f}, {3, 3.2f, 1.5f, 3.2f},
                          {3, 3.2f, 4, 2}, {4, 2, 3, 0}, {3, 0, 1, 0}, {1, 0, 0, 1}});
        addGlyph(g, '4', {{3, 0, 3, 6}, {3, 6, 0, 2}, {0, 2, 4, 2}});
        addGlyph(g, '5', {{4, 6, 0, 6}, {0, 6, 0, 3.5f}, {0, 3.5f, 3, 3.5f}, {3, 3.5f, 4, 2.5f},
                          {4, 2.5f, 3, 0}, {3, 0, 1, 0}, {1, 0, 0, 1}});
        addGlyph(g, '6', {{4, 5, 3, 6}, {3, 6, 1, 6}, {1, 6, 0, 4}, {0, 4, 0, 1}, {0, 1, 1, 0},
                          {1, 0, 3, 0}, {3, 0, 4, 1}, {4, 1, 4, 2.5f}, {4, 2.5f, 3, 3.5f}, {3, 3.5f, 0, 3.5f}});
        addGlyph(g, '7', {{0, 6, 4, 6}, {4, 6, 1.5f, 0}});
        addGlyph(g, '8', {{1, 3.2f, 0, 4.5f}, {0, 4.5f, 1, 6}, {1, 6, 3, 6}, {3, 6, 4, 4.5f},
                          {4, 4.5f, 3, 3.2f}, {3, 3.2f, 1, 3.2f}, {1, 3.2f, 0, 2}, {0, 2, 1, 0},
                          {1, 0, 3, 0}, {3, 0, 4, 2}, {4, 2, 3, 3.2f}});
        addGlyph(g, '9', {{0, 1, 1, 0}, {1, 0, 3, 0}, {3, 0, 4, 2}, {4, 2, 4, 5}, {4, 5, 3, 6},
                          {3, 6, 1, 6}, {1, 6, 0, 5}, {0, 5, 0, 4}, {0, 4, 1, 3}, {1, 3, 4, 3}});

        addGlyph(g, '-', {{0.8f, 3, 3.2f, 3}});
        addGlyph(g, '_', {{0, 0.2f, 4, 0.2f}});
        addGlyph(g, '.', {{1.8f, 0.4f, 2.2f, 0.4f}});
        addGlyph(g, '/', {{0.5f, 0, 3.5f, 6}});
        addGlyph(g, ':', {{2, 1.2f, 2, 1.5f}, {2, 4.2f, 2, 4.5f}});
        return g;
    }();
    return f;
}

void addBar(Mesh& mesh, double ax, double ay, double bx, double by, double width, double depth) {
    double dx = bx - ax, dy = by - ay;
    double len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-9) return;
    double ux = dx / len, uy = dy / len;
    double nx = -uy * width * 0.5, ny = ux * width * 0.5;

    const Vec3 p0(ax - nx, ay - ny, 0.0);
    const Vec3 p1(ax + nx, ay + ny, 0.0);
    const Vec3 p2(bx + nx, by + ny, 0.0);
    const Vec3 p3(bx - nx, by - ny, 0.0);
    const Vec3 q0(ax - nx, ay - ny, depth);
    const Vec3 q1(ax + nx, ay + ny, depth);
    const Vec3 q2(bx + nx, by + ny, depth);
    const Vec3 q3(bx - nx, by - ny, depth);

    int base = (int)mesh.vertices.size();
    mesh.vertices.push_back(p0); // 0
    mesh.vertices.push_back(p1); // 1
    mesh.vertices.push_back(p2); // 2
    mesh.vertices.push_back(p3); // 3
    mesh.vertices.push_back(q0); // 4
    mesh.vertices.push_back(q1); // 5
    mesh.vertices.push_back(q2); // 6
    mesh.vertices.push_back(q3); // 7

    auto tri = [&](int a, int b, int c) { mesh.triangles.emplace_back(base + a, base + b, base + c); };
    // Bottom (z = 0) faces down, top (z = depth) faces up.
    tri(0, 2, 1); tri(0, 3, 2);
    tri(4, 5, 6); tri(4, 6, 7);
    // Start cap, end cap, and the two long sides.
    tri(0, 1, 5); tri(0, 5, 4);
    tri(3, 2, 6); tri(3, 6, 7);
    tri(0, 4, 7); tri(0, 7, 3);
    tri(1, 2, 6); tri(1, 6, 5);
}

} // namespace

Mesh create(const std::string& text, double charHeightMm, double depthMm, double strokeWidthMm) {
    Mesh mesh;
    if (!(charHeightMm > 0.0) || !(depthMm > 0.0) || !(strokeWidthMm > 0.0)) return mesh;
    if (!std::isfinite(charHeightMm) || !std::isfinite(depthMm) || !std::isfinite(strokeWidthMm))
        return mesh;
    bool anyVisible = false;
    for (unsigned char ch : text)
        if (ch > ' ') { anyVisible = true; break; }
    if (!anyVisible) return mesh;

    double unit = charHeightMm / 6.0;
    double gap = 1.0; // glyph grid units between characters
    double pen = 0.0;
    const auto& f = font();

    struct RawSeg {
        double x0, y0, x1, y1;
    };
    std::vector<RawSeg> segs;
    for (unsigned char raw : text) {
        char c = (char)std::toupper(raw);
        auto it = f.find(c);
        if (c == ' ' || it == f.end()) {
            pen += 4.0 + gap;
            continue;
        }
        for (const auto& s : it->second) {
            RawSeg rs;
            rs.x0 = (pen + s[0]) * unit;
            rs.y0 = s[1] * unit;
            rs.x1 = (pen + s[2]) * unit;
            rs.y1 = s[3] * unit;
            segs.push_back(rs);
        }
        pen += 4.0 + gap;
    }
    if (segs.empty()) return mesh;

    // Centre the glyph bounds at (0, 0), including the stroke half-width.
    double minX = 1e300, maxX = -1e300, minY = 1e300, maxY = -1e300;
    for (const auto& s : segs) {
        minX = std::min(minX, std::min(s.x0, s.x1));
        maxX = std::max(maxX, std::max(s.x0, s.x1));
        minY = std::min(minY, std::min(s.y0, s.y1));
        maxY = std::max(maxY, std::max(s.y0, s.y1));
    }
    double cx = (minX + maxX) * 0.5;
    double cy = (minY + maxY) * 0.5;
    double width = std::max(0.1, strokeWidthMm);
    for (const auto& s : segs)
        addBar(mesh, s.x0 - cx, s.y0 - cy, s.x1 - cx, s.y1 - cy, width, depthMm);
    return mesh;
}

} // namespace TextEmboss
} // namespace ss
