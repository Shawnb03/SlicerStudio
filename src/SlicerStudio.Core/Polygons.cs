// SlicerStudio - 2D polygon helpers (offsets, booleans, clipping, stitching) on top of Clipper2
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using Clipper2Lib;

namespace SlicerStudio.Core;

public sealed class Path2 : List<Vec2>
{
    public Path2() { }
    public Path2(int capacity) : base(capacity) { }
    public Path2(IEnumerable<Vec2> pts) : base(pts) { }
    public Path2(params Vec2[] pts) : base(pts) { }
}

public sealed class Paths2 : List<Path2>
{
    public Paths2() { }
    public Paths2(IEnumerable<Path2> paths) : base(paths) { }
}

public static class Polygons
{
    private const int Precision = 4; // 0.0001 mm

    private static PathD ToClipper(Path2 p)
    {
        var r = new PathD(p.Count);
        foreach (var v in p) r.Add(new PointD(v.X, v.Y));
        return r;
    }

    private static PathsD ToClipper(Paths2 ps)
    {
        var r = new PathsD();
        foreach (var p in ps)
            if (p.Count >= 3) r.Add(ToClipper(p));
        return r;
    }

    private static Paths2 FromClipper(PathsD ps)
    {
        var r = new Paths2();
        foreach (var p in ps)
        {
            if (p.Count < 3) continue;
            var q = new Path2(p.Count);
            foreach (var v in p) q.Add(new Vec2(v.x, v.y));
            r.Add(q);
        }
        return r;
    }

    public static double SignedArea(Path2 p)
    {
        double a = 0.0;
        int n = p.Count;
        for (int i = 0; i < n; ++i)
        {
            var a0 = p[i];
            var a1 = p[(i + 1) % n];
            a += a0.X * a1.Y - a1.X * a0.Y;
        }
        return a * 0.5;
    }

    public static double PathArea(Path2 p) => Math.Abs(SignedArea(p));

    public static double PathsArea(Paths2 ps)
    {
        double total = 0.0;
        foreach (var p in ps) total += SignedArea(p);
        return Math.Abs(total);
    }

    public static double PathLength(Path2 p, bool closed)
    {
        if (p.Count < 2) return 0.0;
        double len = 0.0;
        for (int i = 1; i < p.Count; ++i) len += (p[i] - p[i - 1]).Length;
        if (closed) len += (p[0] - p[^1]).Length;
        return len;
    }

    public static Paths2 Union(Paths2 input)
    {
        var subj = ToClipper(input);
        if (subj.Count == 0) return new Paths2();
        return FromClipper(Clipper.Union(subj, FillRule.NonZero));
    }

    /// <summary>Positive delta grows the outline, negative delta shrinks it.</summary>
    public static Paths2 Offset(Paths2 input, double delta, bool roundJoin = true)
    {
        var subj = ToClipper(input);
        if (subj.Count == 0) return new Paths2();
        PathsD sol = Clipper.InflatePaths(subj, delta, roundJoin ? JoinType.Round : JoinType.Miter, EndType.Polygon, 2.0, Precision, 0.01);
        if (sol.Count == 0) return new Paths2();
        PathsD cleaned = Clipper.Union(sol, FillRule.Positive);
        return FromClipper(cleaned);
    }

    /// <summary>Buffers open paths (lines) into closed outlines around the stroke, with round ends.</summary>
    public static Paths2 OffsetOpen(Paths2 input, double delta)
    {
        var subj = ToClipper(input);
        if (subj.Count == 0) return new Paths2();
        PathsD sol = Clipper.InflatePaths(subj, delta, JoinType.Round, EndType.Round, 2.0, Precision, 0.01);
        if (sol.Count == 0) return new Paths2();
        return FromClipper(Clipper.Union(sol, FillRule.Positive));
    }

    public static Paths2 Intersect(Paths2 subject, Paths2 clip)
    {
        var a = ToClipper(subject);
        var b = ToClipper(clip);
        if (a.Count == 0 || b.Count == 0) return new Paths2();
        return FromClipper(Clipper.Intersect(a, b, FillRule.NonZero, Precision));
    }

    public static Paths2 Difference(Paths2 subject, Paths2 clip)
    {
        var a = ToClipper(subject);
        if (a.Count == 0) return new Paths2();
        var b = ToClipper(clip);
        if (b.Count == 0) return Union(subject);
        return FromClipper(Clipper.Difference(a, b, FillRule.NonZero, Precision));
    }

    /// <summary>Clips a straight open line against closed outlines (even-odd rule).</summary>
    public static Paths2 ClipLine(Vec2 a, Vec2 b, Paths2 clipOutlines)
    {
        var result = new Paths2();
        if (clipOutlines.Count == 0) return result;
        var d = b - a;
        double len2 = d.LengthSq;
        if (len2 < 1e-18) return result;
        var ts = new List<double>();
        foreach (var poly in clipOutlines)
        {
            int n = poly.Count;
            for (int i = 0, j = n - 1; i < n; j = i++)
            {
                Vec2 p = poly[i];
                Vec2 q = poly[j];
                // Half-open rule on the line parameter avoids double counting shared vertices.
                double denom = (q.X - p.X) * d.Y - (q.Y - p.Y) * d.X;
                if (Math.Abs(denom) < 1e-15) continue;
                double t = ((p.X - a.X) * (q.Y - p.Y) - (p.Y - a.Y) * (q.X - p.X)) / -denom;
                double u = ((p.X - a.X) * d.Y - (p.Y - a.Y) * d.X) / -denom;
                if (u >= 0.0 && u < 1.0 && t > 0.0 && t < 1.0) ts.Add(t);
            }
        }
        if (ts.Count < 2) return result;
        ts.Sort();
        for (int k = 0; k + 1 < ts.Count; k += 2)
        {
            if (ts[k + 1] - ts[k] < 1e-12) continue;
            result.Add(new Path2(a + d * ts[k], a + d * ts[k + 1]));
        }
        return result;
    }

    public static Path2 Simplify(Path2 p, double minDist = 0.001)
    {
        var r = new Path2();
        double d2 = minDist * minDist;
        foreach (var v in p)
            if (r.Count == 0 || (v - r[^1]).LengthSq > d2) r.Add(v);
        while (r.Count > 1 && (r[0] - r[^1]).LengthSq <= d2) r.RemoveAt(r.Count - 1);
        return r;
    }

    public static Paths2 Simplify(Paths2 ps, double minDist = 0.001)
    {
        var r = new Paths2();
        foreach (var p in ps)
        {
            var s = Simplify(p, minDist);
            if (s.Count >= 3) r.Add(s);
        }
        return r;
    }

    public static Paths2 Rotate(Paths2 ps, Vec2 origin, double degrees)
    {
        double rad = degrees * SsMath.Pi / 180.0;
        double c = Math.Cos(rad), s = Math.Sin(rad);
        var r = new Paths2();
        foreach (var p in ps)
        {
            var q = new Path2(p.Count);
            foreach (var v in p)
            {
                var d = v - origin;
                q.Add(new Vec2(origin.X + d.X * c - d.Y * s, origin.Y + d.X * s + d.Y * c));
            }
            r.Add(q);
        }
        return r;
    }

    public static bool Bounds(Paths2 ps, out Vec2 minPt, out Vec2 maxPt)
    {
        bool any = false;
        minPt = new Vec2(1e300, 1e300);
        maxPt = new Vec2(-1e300, -1e300);
        foreach (var p in ps)
            foreach (var v in p)
            {
                any = true;
                minPt.X = Math.Min(minPt.X, v.X); minPt.Y = Math.Min(minPt.Y, v.Y);
                maxPt.X = Math.Max(maxPt.X, v.X); maxPt.Y = Math.Max(maxPt.Y, v.Y);
            }
        return any;
    }

    public static bool PointInPaths(Paths2 outline, Vec2 p)
    {
        int crossings = 0;
        foreach (var poly in outline)
        {
            int n = poly.Count;
            for (int i = 0, j = n - 1; i < n; j = i++)
            {
                Vec2 a = poly[i];
                Vec2 b = poly[j];
                if (((a.Y > p.Y) != (b.Y > p.Y)) && (p.X < (b.X - a.X) * (p.Y - a.Y) / (b.Y - a.Y) + a.X)) ++crossings;
            }
        }
        return (crossings & 1) != 0;
    }

    private static long Key(double x, double y)
    {
        long ix = (long)Math.Round(x * 10000.0);
        long iy = (long)Math.Round(y * 10000.0);
        return (ix << 32) ^ (iy & 0xffffffffL);
    }

    /// <summary>
    /// Joins unordered 2D segments into closed loops. Chains that do not close are dropped.
    /// </summary>
    public static Paths2 StitchSegments(IReadOnlyList<(Vec2 A, Vec2 B)> segments, double maxGap = 0.05)
    {
        var outLoops = new Paths2();
        var segs = new List<(Vec2 A, Vec2 B)>();
        foreach (var s in segments)
            if ((s.B - s.A).Length >= 1e-6) segs.Add(s);
        int n = segs.Count;
        var used = new bool[n];
        var startsAt = new Dictionary<long, List<int>>();
        var endsAt = new Dictionary<long, List<int>>();
        for (int i = 0; i < n; ++i)
        {
            long ka = Key(segs[i].A.X, segs[i].A.Y), kb = Key(segs[i].B.X, segs[i].B.Y);
            if (!startsAt.TryGetValue(ka, out var sa)) startsAt[ka] = sa = new List<int>();
            sa.Add(i);
            if (!endsAt.TryGetValue(kb, out var ea)) endsAt[kb] = ea = new List<int>();
            ea.Add(i);
        }

        for (int i = 0; i < n; ++i)
        {
            if (used[i]) continue;
            used[i] = true;
            var loop = new Path2 { segs[i].A, segs[i].B };
            Vec2 start = loop[0];
            bool closed = false;
            while (!closed)
            {
                Vec2 tail = loop[^1];
                if ((tail - start).Length < 1e-4 && loop.Count >= 3) break;
                bool found = false;
                if (startsAt.TryGetValue(Key(tail.X, tail.Y), out var cand))
                {
                    foreach (int j in cand)
                    {
                        if (used[j]) continue;
                        used[j] = true;
                        loop.Add(segs[j].B);
                        found = true;
                        break;
                    }
                }
                if (found)
                {
                    if ((loop[^1] - start).Length < 1e-4) closed = true;
                    continue;
                }
                if (endsAt.TryGetValue(Key(tail.X, tail.Y), out var cand2))
                {
                    foreach (int j in cand2)
                    {
                        if (used[j]) continue;
                        used[j] = true;
                        loop.Add(segs[j].A);
                        found = true;
                        break;
                    }
                }
                if (found) continue;
                // Nearest free endpoint within maxGap.
                double best = maxGap;
                int bestIdx = -1;
                bool bestRev = false;
                for (int j = 0; j < n; ++j)
                {
                    if (used[j]) continue;
                    double d0 = (segs[j].A - tail).Length;
                    if (d0 < best) { best = d0; bestIdx = j; bestRev = false; }
                    double d1 = (segs[j].B - tail).Length;
                    if (d1 < best) { best = d1; bestIdx = j; bestRev = true; }
                }
                if (bestIdx >= 0)
                {
                    used[bestIdx] = true;
                    loop.Add(bestRev ? segs[bestIdx].A : segs[bestIdx].B);
                }
                else
                {
                    break;
                }
            }
            if (loop.Count >= 4 && (loop[^1] - loop[0]).Length < maxGap)
            {
                loop.RemoveAt(loop.Count - 1);
                if (loop.Count >= 3) outLoops.Add(loop);
            }
        }
        return outLoops;
    }
}
