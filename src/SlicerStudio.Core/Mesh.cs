// SlicerStudio - triangle mesh and mesh operations (bounds, ray cast, slicing, cut with cap)
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using Clipper2Lib;

namespace SlicerStudio.Core;

public struct Triangle
{
    public int A, B, C;
    public Triangle(int a, int b, int c) { A = a; B = b; C = c; }
    public int this[int i] => i == 0 ? A : (i == 1 ? B : C);
}

public sealed class Mesh
{
    public List<Vec3> Vertices = new();
    public List<Triangle> Triangles = new();

    public bool Empty => Triangles.Count == 0;
    public int TriangleCount => Triangles.Count;

    public Aabb Bounds()
    {
        var b = Aabb.Empty;
        foreach (var v in Vertices) b.Expand(v);
        return b;
    }

    public void Append(Mesh other)
    {
        int baseIndex = Vertices.Count;
        Vertices.AddRange(other.Vertices);
        foreach (var t in other.Triangles) Triangles.Add(new Triangle(t.A + baseIndex, t.B + baseIndex, t.C + baseIndex));
    }

    public void AppendTransformed(Mesh other, Mat4 m)
    {
        int baseIndex = Vertices.Count;
        foreach (var v in other.Vertices) Vertices.Add(m.Apply(v));
        foreach (var t in other.Triangles) Triangles.Add(new Triangle(t.A + baseIndex, t.B + baseIndex, t.C + baseIndex));
    }

    public Mesh Clone()
    {
        var r = new Mesh();
        r.Vertices.AddRange(Vertices);
        r.Triangles.AddRange(Triangles);
        return r;
    }
}

public static class MeshOps
{
    public static Mesh Transform(Mesh mesh, Mat4 m)
    {
        var r = new Mesh { Vertices = new List<Vec3>(mesh.Vertices.Count) };
        foreach (var v in mesh.Vertices) r.Vertices.Add(m.Apply(v));
        r.Triangles = new List<Triangle>(mesh.Triangles);
        // A mirroring transform flips triangle orientation; restore outward winding.
        if (m.Determinant3() < 0)
            for (int i = 0; i < r.Triangles.Count; ++i)
            {
                var t = r.Triangles[i];
                r.Triangles[i] = new Triangle(t.A, t.C, t.B);
            }
        return r;
    }

    public static bool RayMesh(Mesh mesh, Vec3 origin, Vec3 dir, out double t, out Vec3 hitPoint, out int hitTriangle)
    {
        bool hit = false;
        double best = 1e300;
        int bestTri = 0;
        for (int ti = 0; ti < mesh.Triangles.Count; ++ti)
        {
            var tri = mesh.Triangles[ti];
            Vec3 v0 = mesh.Vertices[tri.A];
            Vec3 v1 = mesh.Vertices[tri.B];
            Vec3 v2 = mesh.Vertices[tri.C];
            Vec3 e1 = v1 - v0, e2 = v2 - v0;
            Vec3 pv = dir.Cross(e2);
            double det = e1.Dot(pv);
            if (Math.Abs(det) < 1e-12) continue;
            double inv = 1.0 / det;
            Vec3 tv = origin - v0;
            double u = tv.Dot(pv) * inv;
            if (u < -1e-9 || u > 1.0 + 1e-9) continue;
            Vec3 qv = tv.Cross(e1);
            double v = dir.Dot(qv) * inv;
            if (v < -1e-9 || u + v > 1.0 + 1e-9) continue;
            double tt = e2.Dot(qv) * inv;
            if (tt > 1e-9 && tt < best)
            {
                best = tt;
                bestTri = ti;
                hit = true;
            }
        }
        if (hit)
        {
            t = best;
            hitPoint = origin + dir * best;
            hitTriangle = bestTri;
            return true;
        }
        t = 0; hitPoint = default; hitTriangle = -1;
        return false;
    }

    public static double SignedVolume(Mesh mesh)
    {
        double v = 0.0;
        foreach (var t in mesh.Triangles)
        {
            Vec3 a = mesh.Vertices[t.A];
            Vec3 b = mesh.Vertices[t.B];
            Vec3 c = mesh.Vertices[t.C];
            v += a.Dot(b.Cross(c)) / 6.0;
        }
        return v;
    }

    public static bool IsWatertight(Mesh mesh)
    {
        var edges = new Dictionary<(long, long), int>();
        static long Key(Vec3 v)
        {
            long x = (long)Math.Round(v.X * 1000.0) & 0x1fffffL;
            long y = (long)Math.Round(v.Y * 1000.0) & 0x1fffffL;
            long z = (long)Math.Round(v.Z * 1000.0) & 0x1fffffL;
            return (x << 42) | (y << 21) | z;
        }
        foreach (var t in mesh.Triangles)
        {
            long k0 = Key(mesh.Vertices[t.A]), k1 = Key(mesh.Vertices[t.B]), k2 = Key(mesh.Vertices[t.C]);
            long[] k = { k0, k1, k2 };
            for (int e = 0; e < 3; ++e)
            {
                long a = k[e], b = k[(e + 1) % 3];
                if (a == b) continue;
                if (a > b) (a, b) = (b, a);
                edges.TryGetValue((a, b), out int cnt);
                edges[(a, b)] = cnt + 1;
            }
        }
        foreach (var kv in edges)
            if (kv.Value != 2) return false;
        return mesh.Triangles.Count > 0;
    }

    public sealed class Slice2D
    {
        public List<(Vec2 A, Vec2 B)> Segments = new();
        public Paths2 Loops = new();
    }

    public static Slice2D SliceAtZ(Mesh mesh, double z, bool onlyDownwardFaces = false, double minNormalZ = 0.0)
    {
        var output = new Slice2D();
        foreach (var tri in mesh.Triangles)
        {
            Vec3 a = mesh.Vertices[tri.A];
            Vec3 b = mesh.Vertices[tri.B];
            Vec3 c = mesh.Vertices[tri.C];
            if (onlyDownwardFaces)
            {
                Vec3 n = (b - a).Cross(c - a);
                double len = n.Length;
                if (len < 1e-15) continue;
                double nz = n.Z / len;
                if (Math.Abs(nz) < minNormalZ) continue;
                if (nz >= 0) continue;
            }
            double da = a.Z - z, db = b.Z - z, dc = c.Z - z;
            bool aboveA = da >= 0, aboveB = db >= 0, aboveC = dc >= 0;
            if (aboveA == aboveB && aboveB == aboveC) continue;
            Vec2[] pts = new Vec2[2];
            int np = 0;
            Vec3[] vs = { a, b, c };
            double[] ds = { da, db, dc };
            bool[] above = { aboveA, aboveB, aboveC };
            for (int e = 0; e < 3 && np < 2; ++e)
            {
                int f = (e + 1) % 3;
                if (above[e] == above[f]) continue;
                double t = ds[e] / (ds[e] - ds[f]);
                Vec3 p = vs[e] + (vs[f] - vs[e]) * t;
                pts[np++] = new Vec2(p.X, p.Y);
            }
            if (np == 2) output.Segments.Add((pts[0], pts[1]));
        }
        output.Loops = Polygons.StitchSegments(output.Segments, 0.05);
        return output;
    }

    /// <summary>
    /// Cuts the mesh with a plane and keeps the side the normal points to (keepPositive) or the other
    /// side. The cut is capped so the result stays closed where the input was closed.
    /// </summary>
    public static Mesh Cut(Mesh mesh, Vec3 planePoint, Vec3 planeNormal, bool keepPositive, out bool capOk)
    {
        capOk = false;
        var output = new Mesh();
        Vec3 N = planeNormal.Normalized();
        double side = keepPositive ? 1.0 : -1.0;

        // Orthonormal basis (U, V, N) on the plane.
        Vec3 U = Math.Abs(N.Z) < 0.9 ? new Vec3(0, 0, 1).Cross(N).Normalized() : new Vec3(1, 0, 0).Cross(N).Normalized();
        Vec3 V = N.Cross(U);
        Vec3 origin = planePoint;

        Vec2 To2(Vec3 p)
        {
            Vec3 d = p - origin;
            return new Vec2(d.Dot(U), d.Dot(V));
        }
        Vec3 To3(Vec2 p) => origin + U * p.X + V * p.Y;

        var cutSegs = new List<(Vec2 A, Vec2 B)>();

        // Clip every triangle to the kept half-space.
        Vec3[] p = new Vec3[3];
        double[] d = new double[3];
        foreach (var tri in mesh.Triangles)
        {
            p[0] = mesh.Vertices[tri.A]; p[1] = mesh.Vertices[tri.B]; p[2] = mesh.Vertices[tri.C];
            for (int k = 0; k < 3; ++k) d[k] = side * (p[k] - origin).Dot(N);
            var poly = new List<Vec3>(4);
            bool[] inside = { d[0] >= 0, d[1] >= 0, d[2] >= 0 };
            for (int k = 0; k < 3; ++k)
            {
                int f = (k + 1) % 3;
                if (inside[k]) poly.Add(p[k]);
                if (inside[k] != inside[f])
                {
                    double t = d[k] / (d[k] - d[f]);
                    poly.Add(p[k] + (p[f] - p[k]) * t);
                }
            }
            for (int k = 1; k + 1 < poly.Count; ++k)
            {
                int baseIndex = output.Vertices.Count;
                output.Vertices.Add(poly[0]);
                output.Vertices.Add(poly[k]);
                output.Vertices.Add(poly[k + 1]);
                output.Triangles.Add(new Triangle(baseIndex, baseIndex + 1, baseIndex + 2));
            }
        }

        // The two points where the plane crosses a triangle's edges form one segment of the cut outline.
        foreach (var tri in mesh.Triangles)
        {
            p[0] = mesh.Vertices[tri.A]; p[1] = mesh.Vertices[tri.B]; p[2] = mesh.Vertices[tri.C];
            for (int k = 0; k < 3; ++k) d[k] = side * (p[k] - origin).Dot(N);
            Vec2[] pts = new Vec2[2];
            int np = 0;
            for (int k = 0; k < 3 && np < 2; ++k)
            {
                int f = (k + 1) % 3;
                bool a = d[k] >= 0, b = d[f] >= 0;
                if (a == b) continue;
                double t = d[k] / (d[k] - d[f]);
                Vec3 ip = p[k] + (p[f] - p[k]) * t;
                pts[np++] = To2(ip);
            }
            if (np == 2 && (pts[1] - pts[0]).Length > 1e-7) cutSegs.Add((pts[0], pts[1]));
        }

        const long Scale = 10000; // 0.0001 mm, same precision as the polygon helpers
        long Sx(double x) => (long)Math.Round(x * Scale);
        long Sy(double y) => (long)Math.Round(y * Scale);

        bool TriangulateLoops(Paths2 loops, out Paths2 solution)
        {
            solution = new Paths2();
            var input = new PathsD();
            foreach (var lp in loops)
            {
                if (lp.Count < 3) continue;
                var pd = new PathD(lp.Count);
                foreach (var v in lp) pd.Add(new PointD((double)Sx(v.X) / Scale, (double)Sy(v.Y) / Scale));
                input.Add(pd);
            }
            if (input.Count == 0) return false;
            var result = Clipper.Triangulate(input, 4, out PathsD sol, false);
            if (result != TriangulateResult.success || sol.Count == 0) return false;
            foreach (var tp in sol)
            {
                if (tp.Count < 3) continue;
                var q = new Path2(tp.Count);
                foreach (var v in tp) q.Add(new Vec2(v.x, v.y));
                solution.Add(q);
            }
            return solution.Count > 0;
        }

        Paths2 loops = Polygons.StitchSegments(cutSegs, 0.05);
        bool triOk = TriangulateLoops(loops, out Paths2 sol);
        if (!triOk)
        {
            loops = Polygons.Union(loops);
            triOk = TriangulateLoops(loops, out sol);
        }
        if (loops.Count > 0 && triOk)
        {
            // Cap faces the removed side: normal = -side * N.
            Vec3 wantNormal = N * (-side);
            var extraSet = new HashSet<(long, long)>();
            foreach (var lp in loops)
                foreach (var v in lp) extraSet.Add((Sx(v.X), Sy(v.Y)));
            var extra = new List<(long X, long Y)>();
            foreach (var e in extraSet) extra.Add(e);

            void AddCapTri((long X, long Y) ia, (long X, long Y) ib, (long X, long Y) ic)
            {
                if (ia == ib || ib == ic || ia == ic) return;
                long crossv = (ib.X - ia.X) * (ic.Y - ia.Y) - (ib.Y - ia.Y) * (ic.X - ia.X);
                if (crossv == 0) return;
                int baseIndex = output.Vertices.Count;
                output.Vertices.Add(To3(new Vec2((double)ia.X / Scale, (double)ia.Y / Scale)));
                output.Vertices.Add(To3(new Vec2((double)ib.X / Scale, (double)ib.Y / Scale)));
                output.Vertices.Add(To3(new Vec2((double)ic.X / Scale, (double)ic.Y / Scale)));
                Vec3 a = output.Vertices[baseIndex], b = output.Vertices[baseIndex + 1], c = output.Vertices[baseIndex + 2];
                Vec3 gn = (b - a).Cross(c - a);
                if (gn.Dot(wantNormal) < 0)
                {
                    (output.Vertices[baseIndex + 1], output.Vertices[baseIndex + 2]) = (output.Vertices[baseIndex + 2], output.Vertices[baseIndex + 1]);
                }
                output.Triangles.Add(new Triangle(baseIndex, baseIndex + 1, baseIndex + 2));
            }

            // Extra cut points that lie on edge p-q, sorted along p->q. Clipper's triangulator
            // drops collinear points; the fan below puts them back so the cap stays watertight.
            void EdgePoints((long X, long Y) pa, (long X, long Y) qa, List<(long X, long Y)> outPts)
            {
                double dx = qa.X - pa.X, dy = qa.Y - pa.Y;
                double len2 = dx * dx + dy * dy;
                if (len2 < 1.0) return;
                var items = new List<(double T, (long X, long Y) Pt)>();
                foreach (var e in extra)
                {
                    if (e == pa || e == qa) continue;
                    double ex = e.X - pa.X, ey = e.Y - pa.Y;
                    double t = (ex * dx + ey * dy) / len2;
                    if (t <= 1e-9 || t >= 1.0 - 1e-9) continue;
                    double perp = Math.Abs(ex * dy - ey * dx) / Math.Sqrt(len2);
                    if (perp > 1.5) continue;
                    items.Add((t, e));
                }
                items.Sort((x, y) => x.T.CompareTo(y.T));
                foreach (var it in items) outPts.Add(it.Pt);
            }

            foreach (var tp in sol)
            {
                if (tp.Count < 3) continue;
                var a = (X: Sx(tp[0].X), Y: Sy(tp[0].Y));
                var b = (X: Sx(tp[1].X), Y: Sy(tp[1].Y));
                var c = (X: Sx(tp[2].X), Y: Sy(tp[2].Y));
                var poly = new List<(long X, long Y)>();
                poly.Add(a);
                EdgePoints(a, b, poly);
                poly.Add(b);
                EdgePoints(b, c, poly);
                poly.Add(c);
                EdgePoints(c, a, poly);
                var mid = (X: (a.X + b.X + c.X) / 3, Y: (a.Y + b.Y + c.Y) / 3);
                for (int i = 0; i < poly.Count; ++i) AddCapTri(mid, poly[i], poly[(i + 1) % poly.Count]);
            }
            capOk = true;
        }
        return output;
    }
}
