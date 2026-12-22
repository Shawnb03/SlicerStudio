// SlicerStudio - real nesting arrange for models on the bed
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Arranger.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ss {
namespace Arranger {

namespace {

struct Option {
    double rot = 0, w = 0, d = 0;
};

} // namespace

std::vector<Placement> arrange(const std::vector<SceneObject*>& objects, double bedX, double bedY, double gap) {
    gap = std::max(0.0, gap);
    double hx = bedX * 0.5, hy = bedY * 0.5;
    std::vector<Placement> result;
    std::vector<SceneObject*> pending;
    for (SceneObject* o : objects) {
        if (!o->visible || o->mesh.empty()) continue;
        pending.push_back(o);
    }

    // Measure every object at the four extra rotations.
    std::map<SceneObject*, std::array<Option, 4>> options;
    for (SceneObject* o : pending) {
        std::array<Option, 4> list;
        int k = 0;
        for (double extra : {0.0, 90.0, 180.0, 270.0}) {
            SceneObject probe = o->clone();
            probe.rotation.z = o->rotation.z + extra;
            Aabb b = probe.worldBounds();
            Vec3 sz = b.size();
            list[k++] = Option{extra, sz.x, sz.y};
        }
        options[o] = list;
    }

    // Sort by the largest footprint dimension first (big pieces first).
    std::stable_sort(pending.begin(), pending.end(), [&options](SceneObject* a, SceneObject* b) {
        auto maxDim = [](const std::array<Option, 4>& arr) {
            double m = 0;
            for (const auto& x : arr) m = std::max(m, std::max(x.w, x.d));
            return m;
        };
        double ma = maxDim(options[a]);
        double mb = maxDim(options[b]);
        return mb < ma; // descending
    });

    double cursorX = -hx + gap, rowY = -hy + gap, rowDepth = 0.0;
    for (SceneObject* o : pending) {
        const auto& opts = options[o];
        double bestRot = 0, bestW = 0, bestD = 0;
        bool placed = false;
        for (int attempt = 0; attempt < 2 && !placed; ++attempt) {
            // attempt 0: current row; attempt 1: start a new row.
            double startX = attempt == 0 ? cursorX : -hx + gap;
            double startY = attempt == 0 ? rowY : rowY + rowDepth + (rowDepth > 0 ? gap : 0.0);
            std::optional<Option> pick;
            for (const auto& op : opts) {
                if (startX + op.w > hx - gap + 1e-9) continue;
                if (startY + op.d > hy - gap + 1e-9) continue;
                if (!pick) {
                    pick = op;
                    continue;
                }
                const Option& cur = *pick;
                bool prefer = attempt == 0
                    ? (op.w < cur.w - 1e-9) || (std::abs(op.w - cur.w) < 1e-9 && op.rot < cur.rot)
                    : (op.d < cur.d - 1e-9) || (std::abs(op.d - cur.d) < 1e-9 && op.w < cur.w - 1e-9);
                if (prefer) pick = op;
            }
            if (pick) {
                bestRot = pick->rot;
                bestW = pick->w;
                bestD = pick->d;
                cursorX = startX;
                rowY = startY;
                rowDepth = std::max(rowDepth, bestD);
                placed = true;
            }
        }

        Placement placement;
        placement.object = o;
        placement.rotationZ = bestRot;
        if (placed) {
            // Apply rotation, then measure the rotated footprint to compute the new bed position.
            Vec3 savedRot = o->rotation;
            Vec3 savedPos = o->position;
            o->rotation.z = savedRot.z + bestRot;
            o->position = Vec3(0, 0, savedPos.z);
            Aabb wb = o->worldBounds();
            Vec2 curMin(wb.min.x, wb.min.y);
            double dx = cursorX - curMin.x, dy = rowY - curMin.y;
            o->position = Vec3(dx, dy, savedPos.z);
            o->placeOnBed();
            Aabb pb = o->worldBounds();
            placement.x = o->position.x;
            placement.y = o->position.y;
            placement.width = pb.size().x;
            placement.depth = pb.size().y;
            placement.minX = pb.min.x;
            placement.minY = pb.min.y;
            placement.maxX = pb.max.x;
            placement.maxY = pb.max.y;
            placement.rotationZ = bestRot;
            placement.placed = true;
            cursorX += bestW + gap;
            result.push_back(placement);
        } else {
            // Does not fit on the bed: leave it unchanged.
            Aabb wb = o->worldBounds();
            placement.x = o->position.x;
            placement.y = o->position.y;
            placement.width = wb.size().x;
            placement.depth = wb.size().y;
            placement.minX = wb.min.x;
            placement.minY = wb.min.y;
            placement.maxX = wb.max.x;
            placement.maxY = wb.max.y;
            placement.rotationZ = 0.0;
            result.push_back(placement);
        }
    }

    // Centre the packed layout on the bed, but keep every model inside the bed.
    bool any = false;
    double loX = 0, hiX = 0, loY = 0, hiY = 0;
    for (const auto& p : result) {
        if (!p.placed) continue;
        if (!any) {
            loX = p.minX; hiX = p.maxX; loY = p.minY; hiY = p.maxY; any = true;
        } else {
            loX = std::min(loX, p.minX); hiX = std::max(hiX, p.maxX);
            loY = std::min(loY, p.minY); hiY = std::max(hiY, p.maxY);
        }
    }
    if (any) {
        double shiftX = -(loX + hiX) * 0.5;
        double shiftY = -(loY + hiY) * 0.5;
        shiftX = std::max(-hx - loX, std::min(hx - hiX, shiftX));
        shiftY = std::max(-hy - loY, std::min(hy - hiY, shiftY));
        if (std::abs(shiftX) > 1e-9 || std::abs(shiftY) > 1e-9) {
            for (auto& p : result) {
                if (!p.placed) continue;
                p.object->position.x += shiftX;
                p.object->position.y += shiftY;
                p.x += shiftX; p.y += shiftY;
                p.minX += shiftX; p.maxX += shiftX;
                p.minY += shiftY; p.maxY += shiftY;
            }
        }
    }
    return result;
}

std::string describe(const std::vector<Placement>& placements, double bedX, double bedY) {
    int ok = 0;
    for (const auto& p : placements) {
        if (p.minX >= -bedX * 0.5 - 0.01 && p.maxX <= bedX * 0.5 + 0.01 &&
            p.minY >= -bedY * 0.5 - 0.01 && p.maxY <= bedY * 0.5 + 0.01)
            ++ok;
    }
    char buf[128];
    std::snprintf(buf, sizeof buf, "%d of %d models placed on the bed", ok, (int)placements.size());
    return std::string(buf);
}

} // namespace Arranger
} // namespace ss
