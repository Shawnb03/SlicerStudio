// SlicerStudio - support generation (grid columns and organic tree supports)
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;

namespace SlicerStudio.Core;

public static class Supports
{
    public static bool PointInPaths(Paths2 outline, Vec2 p) => Polygons.PointInPaths(outline, p);

    public static readonly string[] SupportTypeNames = { "Grid", "Snug", "Tree organic", "Tree slim" };

    public static int SupportTypeIndex(Settings s) => (int)SsMath.Clamp(Math.Round(s.supportType), 0, 3);

    public static string SupportTypeName(Settings s) => SupportTypeNames[SupportTypeIndex(s)];

    public static bool IsTree(Settings s) => SupportTypeIndex(s) >= 2;

    private sealed class OverhangTri
    {
        public double ZMin, ZMax, Cz;
        public Path2 Tri = new();
        public Vec2 Centroid;
    }

    private static List<OverhangTri> CollectOverhangTriangles(Mesh mesh, Settings s)
    {
        var output = new List<OverhangTri>();
        double threshold = s.supportThresholdAngle;
        double cosT = Math.Cos(threshold * SsMath.Pi / 180.0);
        foreach (var t in mesh.Triangles)
        {
            Vec3 a = mesh.Vertices[t.A];
            Vec3 b = mesh.Vertices[t.B];
            Vec3 c = mesh.Vertices[t.C];
            Vec3 n = (b - a).Cross(c - a);
            double len = n.Length;
            if (len < 1e-12) continue;
            n = n / len;
            // Downward-facing faces flatter than the threshold angle from horizontal.
            if (n.Z > -cosT) continue;
            var o = new OverhangTri
            {
                ZMin = Math.Min(a.Z, Math.Min(b.Z, c.Z)),
                ZMax = Math.Max(a.Z, Math.Max(b.Z, c.Z)),
                Cz = (a.Z + b.Z + c.Z) / 3.0,
                Centroid = new Vec2((a.X + b.X + c.X) / 3.0, (a.Y + b.Y + c.Y) / 3.0),
            };
            // Ignore the flat underside of an object that rests directly on the bed.
            if (o.ZMax <= 0.05) continue;
            o.Tri = new Path2(new Vec2(a.X, a.Y), new Vec2(b.X, b.Y), new Vec2(c.X, c.Y));
            if (Polygons.PathArea(o.Tri) < 1e-4) continue;
            output.Add(o);
        }
        return output;
    }

    private static Path2 BedRect(Settings s)
    {
        double hx = s.bedSizeX * 0.5 - 0.5, hy = s.bedSizeY * 0.5 - 0.5;
        return new Path2(new Vec2(-hx, -hy), new Vec2(hx, -hy), new Vec2(hx, hy), new Vec2(-hx, hy));
    }

    // ---------------------------------------------------------------------------------------
    // Normal (grid column) supports
    // ---------------------------------------------------------------------------------------
    private static List<Paths2> GenerateNormalSupports(Mesh mesh, Settings s, List<double> layerZ, List<Paths2> contours, bool snug)
    {
        int n = layerZ.Count;
        var output = new List<Paths2>(n);
        for (int i = 0; i < n; ++i) output.Add(new Paths2());
        var oh = CollectOverhangTriangles(mesh, s);
        if (oh.Count == 0) return output;
        oh.Sort((a, b) => b.Cz.CompareTo(a.Cz));

        var bed = new Paths2 { BedRect(s) };
        var cumulative = new Paths2();
        int next = 0;
        double zGap = s.supportZGap;
        double xyGap = snug ? s.supportXYGap * 0.4 : s.supportXYGap;
        for (int i = n - 1; i >= 0; --i)
        {
            double z = layerZ[i];
            bool changed = false;
            while (next < oh.Count && oh[next].Cz > z + zGap)
            {
                cumulative.Add(oh[next].Tri);
                ++next;
                changed = true;
            }
            if (cumulative.Count == 0) continue;
            if (changed || i == n - 1) cumulative = Polygons.Union(cumulative);
            Paths2 grown = Polygons.Offset(contours[i], xyGap);
            Paths2 region = Polygons.Difference(cumulative, grown);
            region = Polygons.Intersect(region, bed);
            region = Polygons.Simplify(region, 0.02);
            output[i] = region;
        }
        return output;
    }

    // ---------------------------------------------------------------------------------------
    // Tree (organic, merging branches) supports
    // ---------------------------------------------------------------------------------------
    private sealed class Branch
    {
        public Vec2 P;
        public double R = 0.4;
        public int Id;
    }

    private static Path2 CirclePath(Vec2 c, double r, int segments = 14)
    {
        var p = new Path2(segments);
        for (int k = 0; k < segments; ++k)
        {
            double a = 2.0 * SsMath.Pi * k / segments;
            p.Add(new Vec2(c.X + r * Math.Cos(a), c.Y + r * Math.Sin(a)));
        }
        return p;
    }

    /// <summary>Finds a point outside the grown outlines near p, searching outward up to maxDist.</summary>
    private static bool FindOutside(Paths2 grown, ref Vec2 p, double maxDist, double clearance)
    {
        if (!Polygons.PointInPaths(grown, p)) return true;
        for (double d = 0.25; d <= maxDist; d += 0.25)
        {
            for (int k = 0; k < 32; ++k)
            {
                double a = 2.0 * SsMath.Pi * k / 32.0;
                var q = new Vec2(p.X + d * Math.Cos(a), p.Y + d * Math.Sin(a));
                if (!Polygons.PointInPaths(grown, q))
                {
                    Vec2 dir = (q - p).Normalized();
                    Vec2 q2 = q + dir * clearance;
                    p = !Polygons.PointInPaths(grown, q2) ? q2 : q;
                    return true;
                }
            }
        }
        return false;
    }

    private static List<Paths2> GenerateTreeSupports(Mesh mesh, Settings s, List<double> layerZ, List<double> layerH, List<Paths2> contours, bool slim)
    {
        int n = layerZ.Count;
        var output = new List<Paths2>(n);
        for (int i = 0; i < n; ++i) output.Add(new Paths2());
        var oh = CollectOverhangTriangles(mesh, s);
        if (oh.Count == 0) return output;

        double tipR = Math.Max(0.2, s.treeTipDiameter * 0.5);
        if (slim) tipR = Math.Max(0.15, tipR * 0.65);
        double zGap = s.supportZGap;
        double xyGap = s.supportXYGap;
        double mergeDist = s.treeMergeDistance;
        double leanDeg = SsMath.Clamp(s.treeBranchAngle, 5.0, 80.0);
        if (slim) leanDeg = Math.Min(80.0, leanDeg * 1.2);
        double maxLean = Math.Tan(leanDeg * SsMath.Pi / 180.0);
        double bedHX = s.bedSizeX * 0.5 - 1.0, bedHY = s.bedSizeY * 0.5 - 1.0;

        // Build tips: sample each overhang triangle at its lowest level.
        var tipsAt = new List<List<Branch>>(n);
        for (int i = 0; i < n; ++i) tipsAt.Add(new List<Branch>());
        foreach (var o in oh)
        {
            double zTip = o.ZMin - zGap;
            int li = -1;
            for (int i = 0; i < n; ++i)
            {
                if (layerZ[i] <= zTip + 1e-9) li = i;
                else break;
            }
            if (li < 0) continue;
            var samples = new List<Vec2> { o.Centroid };
            for (int k = 0; k < 3; ++k)
            {
                samples.Add(o.Tri[k]);
                samples.Add((o.Tri[k] + o.Tri[(k + 1) % 3]) * 0.5);
            }
            foreach (var sp in samples)
            {
                bool dup = false;
                foreach (var t in tipsAt[li])
                    if ((t.P - sp).Length < tipR * 1.2) { dup = true; break; }
                if (!dup) tipsAt[li].Add(new Branch { P = sp, R = tipR });
            }
        }

        var branches = new List<List<Branch>>(n);
        for (int i = 0; i < n; ++i) branches.Add(new List<Branch>());
        var below = new List<Branch>();
        int nextId = 1;

        for (int i = n - 1; i >= 0; --i)
        {
            double dz = (i + 1 < n) ? (layerZ[i + 1] - layerZ[i]) : layerH[i];
            var cur = new List<Branch>(below.Count);
            foreach (var b in below) cur.Add(new Branch { P = b.P, R = b.R, Id = b.Id });

            // Lean branches toward a nearby branch so they merge smoothly.
            for (int a = 0; a < cur.Count; ++a)
            {
                double bestD = mergeDist * 2.5 + cur[a].R;
                int best = -1;
                for (int b = 0; b < cur.Count; ++b)
                {
                    if (a == b) continue;
                    if (Math.Abs(below[b].P.X - below[a].P.X) > bestD || Math.Abs(below[b].P.Y - below[a].P.Y) > bestD) continue;
                    double d = (below[b].P - below[a].P).Length;
                    if (d < bestD)
                    {
                        bestD = d;
                        best = b;
                    }
                }
                if (best >= 0)
                {
                    Vec2 dir = (below[best].P - below[a].P).Normalized();
                    double step = Math.Min(bestD * 0.5, maxLean * dz);
                    cur[a].P = below[a].P + dir * step;
                }
            }

            // New tips start at this layer.
            foreach (var t in tipsAt[i]) cur.Add(new Branch { P = t.P, R = t.R, Id = nextId++ });

            // Merge branches that got close.
            bool merged = true;
            int guard = 0;
            while (merged && guard++ < 8)
            {
                merged = false;
                for (int a = 0; a < cur.Count && !merged; ++a)
                {
                    for (int b = a + 1; b < cur.Count; ++b)
                    {
                        double d = (cur[a].P - cur[b].P).Length;
                        if (d < mergeDist + cur[a].R + cur[b].R)
                        {
                            double wa = cur[a].R * cur[a].R, wb = cur[b].R * cur[b].R;
                            Vec2 np = (cur[a].P * wa + cur[b].P * wb) / (wa + wb);
                            double nr = Math.Sqrt(wa + wb) * (slim ? 0.85 : 1.0);
                            int keep = cur[a].Id;
                            cur[a] = new Branch { P = np, R = nr, Id = keep };
                            cur.RemoveAt(b);
                            merged = true;
                            break;
                        }
                    }
                }
            }

            // Avoid the model: push branches out of the grown model outline.
            Paths2 grown = new();
            if (contours[i].Count > 0) grown = Polygons.Offset(contours[i], xyGap);
            var kept = new List<Branch>();
            foreach (var br in cur)
            {
                if (slim)
                {
                    // Slim trees stay thin: keep the radius near the tip size.
                    br.R = Math.Min(br.R, tipR * 1.6);
                }
                double maxPush = 1.5 + maxLean * dz * 2.0;
                Vec2 pos = br.P;
                if (!FindOutside(grown, ref pos, maxPush, 0.25 + s.lineWidth * 0.5)) continue;
                if (Math.Abs(pos.X) > bedHX || Math.Abs(pos.Y) > bedHY)
                {
                    pos.X = SsMath.Clamp(pos.X, -bedHX, bedHX);
                    pos.Y = SsMath.Clamp(pos.Y, -bedHY, bedHY);
                    if (Polygons.PointInPaths(grown, pos)) continue;
                }
                br.P = pos;
                kept.Add(br);
            }
            cur = kept;

            branches[i] = cur;
            below = cur;
            foreach (var br in cur) output[i].Add(CirclePath(br.P, br.R));
        }
        return output;
    }

    /// <summary>
    /// Returns, for each layer, the support footprint outlines. layerZ holds the top Z of each
    /// layer, layerH its thickness and modelContours the sliced model outlines of that layer.
    /// Modifier volumes (support blockers/enforcers) and painted strokes (world XY) are applied here.
    /// </summary>
    public static List<Paths2> Generate(Mesh mesh, Settings s, List<double> layerZ, List<double> layerH, List<Paths2> modelContours,
        List<ModifierVolume>? modifiers = null, List<PaintRegion>? paints = null)
    {
        int n = layerZ.Count;
        var empty = new List<Paths2>(n);
        for (int i = 0; i < n; ++i) empty.Add(new Paths2());
        if (!s.GetBool("supportEnabled")) return empty;

        int type = SupportTypeIndex(s);
        List<Paths2> output = IsTree(s)
            ? GenerateTreeSupports(mesh, s, layerZ, layerH, modelContours, type == 3)
            : GenerateNormalSupports(mesh, s, layerZ, modelContours, type == 1);

        // Support enforcers from modifier volumes: full XY footprint from the bed up to the volume top.
        if (modifiers != null)
        {
            foreach (var mv in modifiers)
            {
                if (mv.Kind != ModifierKind.SupportEnforcer || mv.Mesh.Empty) continue;
                Aabb mb = mv.Mesh.Bounds();
                if (!mb.Valid) continue;
                var foot = new Paths2();
                for (int k = 0; k < 5; ++k)
                {
                    double z = mb.Min.Z + (mb.Max.Z - mb.Min.Z) * (k + 0.5) / 5.0;
                    foot.AddRange(MeshOps.SliceAtZ(mv.Mesh, z).Loops);
                }
                if (foot.Count == 0) continue;
                foot = Polygons.Union(foot);
                for (int i = 0; i < n && layerZ[i] <= mb.Max.Z + 1e-6; ++i)
                    output[i].AddRange(foot);
            }
        }
        // Painted enforcers: columns from the bed up to the lowest overhang above the painted point.
        if (paints != null && paints.Count > 0)
        {
            var oh = CollectOverhangTriangles(mesh, s);
            foreach (var pr in paints)
            {
                if (pr.Blocker) continue;
                foreach (var pt in pr.Points)
                {
                    double contactZ = double.MaxValue;
                    foreach (var o in oh)
                    {
                        if (!PointInTriangleXY(o.Tri, pt)) continue;
                        double z = o.ZMin;
                        if (z < contactZ) contactZ = z;
                    }
                    if (contactZ == double.MaxValue) continue;
                    var circle = CirclePath(pt, Math.Max(0.5, pr.Radius));
                    for (int i = 0; i < n && layerZ[i] <= contactZ - s.supportZGap + 1e-9; ++i)
                        output[i].Add(circle);
                }
            }
        }
        // Union with enforcers so the footprints are clean outlines.
        for (int i = 0; i < n; ++i)
            if (output[i].Count > 0) output[i] = Polygons.Union(output[i]);

        // Support blockers: modifier volumes (slice at the layer Z) and painted blocker strokes.
        bool hasVolumeBlockers = modifiers != null && modifiers.Exists(m => m.Kind == ModifierKind.SupportBlocker && !m.Mesh.Empty);
        bool hasPaintBlockers = paints != null && paints.Exists(p => p.Blocker);
        if (hasVolumeBlockers || hasPaintBlockers)
        {
            for (int i = 0; i < n; ++i)
            {
                if (output[i].Count == 0) continue;
                var block = new Paths2();
                if (hasVolumeBlockers)
                {
                    foreach (var mv in modifiers!)
                    {
                        if (mv.Kind != ModifierKind.SupportBlocker || mv.Mesh.Empty) continue;
                        block.AddRange(MeshOps.SliceAtZ(mv.Mesh, layerZ[i]).Loops);
                    }
                }
                if (hasPaintBlockers)
                {
                    foreach (var pr in paints!)
                    {
                        if (!pr.Blocker) continue;
                        foreach (var pt in pr.Points) block.Add(CirclePath(pt, Math.Max(0.5, pr.Radius)));
                    }
                }
                if (block.Count == 0) continue;
                block = Polygons.Union(block);
                output[i] = Polygons.Difference(output[i], block);
            }
        }
        return output;
    }

    private static bool PointInTriangleXY(Path2 tri, Vec2 p)
    {
        if (tri.Count < 3) return false;
        Vec2 a = tri[0], b = tri[1], c = tri[2];
        double d1 = (p.X - b.X) * (a.Y - b.Y) - (a.X - b.X) * (p.Y - b.Y);
        double d2 = (p.X - c.X) * (b.Y - c.Y) - (b.X - c.X) * (p.Y - c.Y);
        double d3 = (p.X - a.X) * (c.Y - a.Y) - (c.X - a.X) * (p.Y - a.Y);
        bool neg = d1 < 0 || d2 < 0 || d3 < 0;
        bool pos = d1 > 0 || d2 > 0 || d3 > 0;
        return !(neg && pos);
    }
}
