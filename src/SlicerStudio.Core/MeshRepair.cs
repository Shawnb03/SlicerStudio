// SlicerStudio - mesh repair: weld vertices, fix flipped / inconsistent triangles, fill holes
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using Clipper2Lib;

namespace SlicerStudio.Core;

public sealed class RepairReport
{
    public int WeldedVertices;
    public int RemovedTriangles;
    public int FlippedTriangles;
    public int HolesFilled;
    public int AddedTriangles;

    public bool Changed => WeldedVertices > 0 || RemovedTriangles > 0 || FlippedTriangles > 0 || HolesFilled > 0;

    public string Summary()
    {
        if (!Changed) return "mesh already clean";
        return string.Format(CultureInfo.InvariantCulture,
            "welded {0} vertices, removed {1} bad triangles, flipped {2} triangles, filled {3} holes (+{4} triangles)",
            WeldedVertices, RemovedTriangles, FlippedTriangles, HolesFilled, AddedTriangles);
    }
}

public static class MeshRepair
{
    private static (long X, long Y, long Z) VKey(Vec3 v) =>
        ((long)Math.Round(v.X * 1000.0), (long)Math.Round(v.Y * 1000.0), (long)Math.Round(v.Z * 1000.0));

    private static (long, long) EdgeKey(int a, int b) => a < b ? ((long)a, (long)b) : ((long)b, (long)a);

    /// <summary>
    /// Repairs a mesh: welds vertices that are closer than 0.001 mm, removes degenerate triangles,
    /// makes triangle winding consistent inside each connected part, flips parts with negative volume
    /// and fills closed boundary loops (holes) with a planar triangulated cap.
    /// </summary>
    public static Mesh Repair(Mesh input, out RepairReport report)
    {
        report = new RepairReport();
        var mesh = new Mesh();
        // 1. Weld vertices.
        var map = new Dictionary<(long, long, long), int>();
        var remap = new int[input.Vertices.Count];
        for (int i = 0; i < input.Vertices.Count; ++i)
        {
            var k = VKey(input.Vertices[i]);
            if (!map.TryGetValue(k, out int ni))
            {
                ni = mesh.Vertices.Count;
                map[k] = ni;
                mesh.Vertices.Add(input.Vertices[i]);
            }
            else
            {
                report.WeldedVertices++;
            }
            remap[i] = ni;
        }
        // 2. Drop degenerate triangles.
        foreach (var t in input.Triangles)
        {
            int a = remap[t.A], b = remap[t.B], c = remap[t.C];
            if (a == b || b == c || a == c)
            {
                report.RemovedTriangles++;
                continue;
            }
            Vec3 pa = mesh.Vertices[a], pb = mesh.Vertices[b], pc = mesh.Vertices[c];
            if ((pb - pa).Cross(pc - pa).Length < 1e-12)
            {
                report.RemovedTriangles++;
                continue;
            }
            mesh.Triangles.Add(new Triangle(a, b, c));
        }

        int nt = mesh.Triangles.Count;
        if (nt == 0) return mesh;

        // 3. Consistent winding per connected part (BFS across shared edges).
        var edgeTris = new Dictionary<(long, long), List<int>>();
        for (int ti = 0; ti < nt; ++ti)
        {
            var t = mesh.Triangles[ti];
            for (int e = 0; e < 3; ++e)
            {
                var k = EdgeKey(t[e], t[(e + 1) % 3]);
                if (!edgeTris.TryGetValue(k, out var l)) edgeTris[k] = l = new List<int>();
                l.Add(ti);
            }
        }
        bool SameDir(Triangle t, int a, int b)
        {
            for (int e = 0; e < 3; ++e)
                if (t[e] == a && t[(e + 1) % 3] == b) return true;
            return false;
        }
        var comp = new int[nt];
        Array.Fill(comp, -1);
        var comps = new List<List<int>>();
        for (int start = 0; start < nt; ++start)
        {
            if (comp[start] >= 0) continue;
            int cid = comps.Count;
            var list = new List<int>();
            comps.Add(list);
            var queue = new Queue<int>();
            queue.Enqueue(start);
            comp[start] = cid;
            bool flippedHere = false;
            while (queue.Count > 0)
            {
                int ti = queue.Dequeue();
                list.Add(ti);
                var t = mesh.Triangles[ti];
                for (int e = 0; e < 3; ++e)
                {
                    int a = t[e], b = t[(e + 1) % 3];
                    if (!edgeTris.TryGetValue(EdgeKey(a, b), out var nb)) continue;
                    foreach (int tj in nb)
                    {
                        if (tj == ti) continue;
                        var u = mesh.Triangles[tj];
                        bool same = SameDir(u, a, b);
                        if (comp[tj] < 0)
                        {
                            if (same)
                            {
                                mesh.Triangles[tj] = new Triangle(u.A, u.C, u.B);
                                if (!flippedHere) { flippedHere = true; }
                                report.FlippedTriangles++;
                            }
                            comp[tj] = cid;
                            queue.Enqueue(tj);
                        }
                    }
                }
            }
        }
        // 4. Flip whole parts that are inside-out (negative signed volume).
        foreach (var list in comps)
        {
            double vol = 0.0;
            foreach (int ti in list)
            {
                var t = mesh.Triangles[ti];
                vol += mesh.Vertices[t.A].Dot(mesh.Vertices[t.B].Cross(mesh.Vertices[t.C])) / 6.0;
            }
            if (vol < 0.0)
            {
                foreach (int ti in list)
                {
                    var t = mesh.Triangles[ti];
                    mesh.Triangles[ti] = new Triangle(t.A, t.C, t.B);
                }
                report.FlippedTriangles += list.Count;
            }
        }

        // 5. Fill holes: boundary edges form directed loops.
        var edgeUse = new Dictionary<(long, long), List<(int A, int B)>>();
        for (int ti = 0; ti < mesh.Triangles.Count; ++ti)
        {
            var t = mesh.Triangles[ti];
            for (int e = 0; e < 3; ++e)
            {
                int a = t[e], b = t[(e + 1) % 3];
                var k = EdgeKey(a, b);
                if (!edgeUse.TryGetValue(k, out var l)) edgeUse[k] = l = new List<(int, int)>();
                l.Add((a, b));
            }
        }
        var next = new Dictionary<int, List<int>>();
        foreach (var kv in edgeUse)
        {
            if (kv.Value.Count != 1) continue;
            int a = kv.Value[0].A, b = kv.Value[0].B;
            if (!next.TryGetValue(b, out var l)) next[b] = l = new List<int>();
            l.Add(a);
        }
        var usedStart = new HashSet<(int, int)>();
        foreach (var kv in next)
        {
            int from = kv.Key;
            foreach (int to0 in kv.Value)
            {
                if (usedStart.Contains((from, to0))) continue;
                var loop = new List<int> { from, to0 };
                usedStart.Add((from, to0));
                int cur = to0;
                int guard = 0;
                while (guard++ < 100000)
                {
                    if (!next.TryGetValue(cur, out var cand)) break;
                    int nxtIdx = -1;
                    for (int i = 0; i < cand.Count; ++i)
                    {
                        if (usedStart.Contains((cur, cand[i]))) continue;
                        // Prefer a vertex that is not already in the loop, then any.
                        if (!loop.Contains(cand[i]) || cand[i] == loop[^1]) { nxtIdx = i; break; }
                        if (nxtIdx < 0) nxtIdx = i;
                    }
                    if (nxtIdx < 0) break;
                    int nxt = cand[nxtIdx];
                    usedStart.Add((cur, nxt));
                    cur = nxt;
                    if (cur == loop[^1]) break;
                    loop.Add(cur);
                    if (cur == loop[0]) break;
                }
                // loop as built: [b, a, ...] walks against the boundary direction, which is the cap direction.
                if (loop.Count >= 3 && loop[0] == loop[^1]) loop.RemoveAt(loop.Count - 1);
                if (loop.Count >= 3 && FillHole(mesh, loop, report)) report.HolesFilled++;
            }
        }
        return mesh;
    }

    private static bool FillHole(Mesh mesh, List<int> loop, RepairReport report)
    {
        // Remove repeats while keeping the first occurrence.
        var seen = new HashSet<int>();
        var pts = new List<int>();
        foreach (int i in loop)
        {
            if (seen.Add(i)) pts.Add(i);
        }
        if (pts.Count < 3) return false;
        // Newell normal.
        Vec3 n = new(0, 0, 0);
        for (int i = 0; i < pts.Count; ++i)
        {
            Vec3 a = mesh.Vertices[pts[i]], b = mesh.Vertices[pts[(i + 1) % pts.Count]];
            n.X += (a.Y - b.Y) * (a.Z + b.Z);
            n.Y += (a.Z - b.Z) * (a.X + b.X);
            n.Z += (a.X - b.X) * (a.Y + b.Y);
        }
        if (n.Length < 1e-12) return false;
        n = n.Normalized();
        Vec3 center = new(0, 0, 0);
        foreach (int i in pts) center = center + mesh.Vertices[i];
        center = center / pts.Count;
        // Orthonormal basis on the hole plane.
        Vec3 helper = Math.Abs(n.Z) < 0.9 ? new Vec3(0, 0, 1) : new Vec3(1, 0, 0);
        Vec3 u = helper.Cross(n).Normalized();
        Vec3 v = n.Cross(u);

        Vec3[] p3 = new Vec3[pts.Count];
        Vec2[] p2 = new Vec2[pts.Count];
        for (int i = 0; i < pts.Count; ++i)
        {
            p3[i] = mesh.Vertices[pts[i]];
            Vec3 d = p3[i] - center;
            p2[i] = new Vec2(d.Dot(u), d.Dot(v));
        }
        // Project onto the dominant axis if the loop is not planar enough for Clipper's triangulator
        // (the 2D points are already a projection; build the polygon and triangulate).
        var pathD = new PathD(pts.Count);
        foreach (var q in p2) pathD.Add(new PointD(q.X, q.Y));
        var input = new PathsD { pathD };
        var result = Clipper.Triangulate(input, 4, out PathsD sol, false);
        if (result != TriangulateResult.success || sol.Count == 0)
        {
            // Fallback: fan triangulation around the loop centroid is not watertight; use ear clipping fan.
            return false;
        }
        foreach (var tri in sol)
        {
            if (tri.Count < 3) continue;
            int ia = NearestIndex(p2, tri[0]), ib = NearestIndex(p2, tri[1]), ic = NearestIndex(p2, tri[2]);
            if (ia == ib || ib == ic || ia == ic) continue;
            Vec3 a = p3[ia], b = p3[ib], c = p3[ic];
            Vec3 gn = (b - a).Cross(c - a);
            if (gn.Dot(n) < 0)
            {
                (ib, ic) = (ic, ib);
            }
            int baseIndex = mesh.Vertices.Count;
            mesh.Vertices.Add(p3[ia]);
            mesh.Vertices.Add(p3[ib]);
            mesh.Vertices.Add(p3[ic]);
            mesh.Triangles.Add(new Triangle(baseIndex, baseIndex + 1, baseIndex + 2));
            report.AddedTriangles++;
        }
        return true;
    }

    private static int NearestIndex(Vec2[] pts, PointD q)
    {
        int best = 0;
        double bd = double.MaxValue;
        for (int i = 0; i < pts.Length; ++i)
        {
            double d = (pts[i].X - q.x) * (pts[i].X - q.x) + (pts[i].Y - q.y) * (pts[i].Y - q.y);
            if (d < bd) { bd = d; best = i; }
        }
        return best;
    }
}
