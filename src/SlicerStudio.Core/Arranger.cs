// SlicerStudio - real nesting arrange for models on the bed
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace SlicerStudio.Core;

/// <summary>
/// Places objects on the bed with a shelf nester: objects are sorted by footprint depth, each one is
/// tried at 0, 90, 180 and 270 degrees of extra Z rotation, and the rotation and row that waste the
/// least bed space are used. Objects that do not fit stay where they are and are reported.
/// </summary>
public static class Arranger
{
    public sealed class Placement
    {
        public SceneObject Object = null!;
        public double RotationZ;   // degrees added to the object's own Z rotation
        public double X, Y;        // new bed position (bed centre = 0,0)
        public double Width, Depth; // footprint after rotation
        public double MinX, MinY, MaxX, MaxY; // placed footprint (world)
    }

    public static List<Placement> Arrange(IReadOnlyList<SceneObject> objects, double bedX, double bedY, double gap = 5.0)
    {
        gap = Math.Max(0.0, gap);
        double hx = bedX * 0.5, hy = bedY * 0.5;
        var result = new List<Placement>();
        var pending = new List<SceneObject>();
        foreach (var o in objects)
        {
            if (!o.Visible || o.Mesh.Empty) continue;
            pending.Add(o);
        }

        // Measure every object at the four extra rotations.
        var options = new Dictionary<SceneObject, List<(double Rot, double W, double D)>>();
        foreach (var o in pending)
        {
            var list = new List<(double, double, double)>();
            foreach (double extra in new[] { 0.0, 90.0, 180.0, 270.0 })
            {
                SceneObject probe = o.Clone();
                probe.Rotation.Z = o.Rotation.Z + extra;
                Aabb b = probe.WorldBounds();
                Vec3 sz = b.Size;
                list.Add((extra, sz.X, sz.Y));
            }
            options[o] = list;
        }

        // Sort by the largest footprint dimension first (big pieces first).
        pending.Sort((a, b) =>
        {
            double ma = options[a].Max(x => Math.Max(x.W, x.D));
            double mb = options[b].Max(x => Math.Max(x.W, x.D));
            return mb.CompareTo(ma);
        });

        double cursorX = -hx + gap, rowY = -hy + gap, rowDepth = 0.0;
        foreach (var o in pending)
        {
            var opts = options[o];
            // Try to keep the object's own rotation if it fits in the current row; else try other rotations.
            double bestRot = 0, bestW = 0, bestD = 0;
            bool placed = false;
            bool rowBroken = false;
            for (int attempt = 0; attempt < 2 && !placed; ++attempt)
            {
                // attempt 0: current row; attempt 1: start a new row.
                double startX = attempt == 0 ? cursorX : -hx + gap;
                double startY = attempt == 0 ? rowY : rowY + rowDepth + (rowDepth > 0 ? gap : 0.0);
                // Rotation that fits the current row with the smallest width; prefer deeper orientation when
                // the row is fresh so the row depth stays small.
                (double Rot, double W, double D)? pick = null;
                foreach (var op in opts)
                {
                    if (startX + op.W > hx - gap + 1e-9) continue;
                    if (startY + op.D > hy - gap + 1e-9) continue;
                    if (pick == null) { pick = op; continue; }
                    var cur = pick.Value;
                    bool prefer = attempt == 0
                        ? (op.W < cur.W - 1e-9) || (Math.Abs(op.W - cur.W) < 1e-9 && op.Rot < cur.Rot)
                        : (op.D < cur.D - 1e-9) || (Math.Abs(op.D - cur.D) < 1e-9 && op.W < cur.W - 1e-9);
                    if (prefer) pick = op;
                }
                if (pick != null)
                {
                    var p = pick.Value;
                    bestRot = p.Rot;
                    bestW = p.W;
                    bestD = p.D;
                    cursorX = startX;
                    rowY = startY;
                    rowDepth = Math.Max(rowDepth, bestD);
                    placed = true;
                }
                else if (attempt == 0)
                {
                    rowBroken = cursorX > -hx + gap + 1e-9;
                }
            }
            var placement = new Placement { Object = o, RotationZ = bestRot };
            if (placed)
            {
                double extra = bestRot - opts.First(x => Math.Abs(x.Rot - bestRot) < 1e-9).Rot; // 0 by construction
                // Apply rotation, then measure the rotated footprint to compute the new bed position.
                Vec3 savedRot = o.Rotation;
                Vec3 savedPos = o.Position;
                o.Rotation.Z = savedRot.Z + bestRot;
                o.Position = new Vec3(0, 0, savedPos.Z);
                Aabb wb = o.WorldBounds();
                Vec2 curMin = new(wb.Min.X, wb.Min.Y);
                double dx = cursorX - curMin.X, dy = rowY - curMin.Y;
                o.Position = new Vec3(dx, dy, savedPos.Z);
                o.PlaceOnBed();
                Aabb pb = o.WorldBounds();
                placement.X = o.Position.X;
                placement.Y = o.Position.Y;
                placement.Width = pb.Size.X;
                placement.Depth = pb.Size.Y;
                placement.MinX = pb.Min.X;
                placement.MinY = pb.Min.Y;
                placement.MaxX = pb.Max.X;
                placement.MaxY = pb.Max.Y;
                placement.RotationZ = bestRot;
                cursorX += bestW + gap;
                result.Add(placement);
            }
            else
            {
                // Does not fit on the bed: leave it unchanged.
                Aabb wb = o.WorldBounds();
                placement.X = o.Position.X;
                placement.Y = o.Position.Y;
                placement.Width = wb.Size.X;
                placement.Depth = wb.Size.Y;
                placement.MinX = wb.Min.X;
                placement.MinY = wb.Min.Y;
                placement.MaxX = wb.Max.X;
                placement.MaxY = wb.Max.Y;
                placement.RotationZ = 0.0;
                result.Add(placement);
            }
            _ = rowBroken;
        }
        _ = cursorX;
        return result;
    }

    public static string Describe(IReadOnlyList<Placement> placements, double bedX, double bedY)
    {
        int ok = 0;
        foreach (var p in placements)
        {
            if (p.MinX >= -bedX * 0.5 - 0.01 && p.MaxX <= bedX * 0.5 + 0.01 && p.MinY >= -bedY * 0.5 - 0.01 && p.MaxY <= bedY * 0.5 + 0.01)
                ++ok;
        }
        return string.Format(CultureInfo.InvariantCulture, "{0} of {1} models placed on the bed", ok, placements.Count);
    }
}
