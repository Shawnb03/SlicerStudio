// SlicerStudio - slicing engine (layer grid with Z-axis contouring, nested perimeters with seam control,
// variable-width walls, infill patterns, solid infill with gap fill and ironing, fuzzy skin, scarf joints,
// modifiers, supports with interface layers, statistics)
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;

namespace SlicerStudio.Core;

public struct LayerInfo
{
    public int Index;
    public double Z;      // top Z of the layer
    public double Height; // layer thickness
}

public struct ToolMove
{
    public Vec3 From, To;
    public double Speed;      // mm/s
    public double Extrusion;  // mm of filament: > 0 extrude, < 0 retract, 0 no filament move
    public Feature Feature;
    public int Layer;
}

public struct FeatureStats
{
    public double TimeSeconds;
    public double FilamentMm;
}

public sealed class SliceStats
{
    public double TimeSeconds;
    public double FilamentMm;
    public double FilamentGrams;
    public int Moves;
    public int Layers;
    public FeatureStats[] ByFeature = new FeatureStats[(int)Feature.Count];
}

public sealed class SliceResult
{
    public bool Ok;
    public string Error = "";
    public List<ToolMove> Moves = new();
    public List<LayerInfo> Layers = new();
    public SliceStats Stats = new();
    public List<string> Warnings = new();
    public List<Feature> FeatureOrder = new();
    public Settings Used = new();
}

public static class Slicer
{
    public const string Version = "0.2.0";

    // ---------------------------------------------------------------------------------------
    // Z-axis contouring: layer heights along Z
    // ---------------------------------------------------------------------------------------

    /// <summary>Adaptive layer height from local surface slope at height z.</summary>
    private static double AdaptiveHeightAt(Mesh mesh, Settings s, double z)
    {
        double weightSum = 0.0, horizontalSum = 0.0;
        foreach (var t in mesh.Triangles)
        {
            Vec3 a = mesh.Vertices[t.A];
            Vec3 b = mesh.Vertices[t.B];
            Vec3 c = mesh.Vertices[t.C];
            double zmin = Math.Min(a.Z, Math.Min(b.Z, c.Z));
            double zmax = Math.Max(a.Z, Math.Max(b.Z, c.Z));
            if (z < zmin || z > zmax) continue;
            Vec3 n = (b - a).Cross(c - a);
            double len = n.Length;
            if (len < 1e-12) continue;
            n = n / len;
            // |n.z| is 1 on horizontal faces and 0 on vertical walls.
            double w = 1.0;
            weightSum += w;
            horizontalSum += w * Math.Abs(n.Z);
        }
        double minH = Math.Min(s.zContourMinHeight, s.zContourMaxHeight);
        double maxH = Math.Max(s.zContourMinHeight, s.zContourMaxHeight);
        if (weightSum <= 1e-9) return s.layerHeight;
        double f = SsMath.Clamp((horizontalSum / weightSum) * s.zContourDetail, 0.0, 1.0);
        return maxH - (maxH - minH) * f;
    }

    private static double ProfileHeightAt(List<Vec2> profile, double z, double fallback)
    {
        if (profile.Count == 0) return fallback;
        if (z <= profile[0].X) return profile[0].Y;
        if (z >= profile[^1].X) return profile[^1].Y;
        for (int i = 1; i < profile.Count; ++i)
        {
            if (z <= profile[i].X)
            {
                Vec2 a = profile[i - 1];
                Vec2 b = profile[i];
                double t = (b.X - a.X) > 1e-12 ? (z - a.X) / (b.X - a.X) : 0.0;
                return a.Y + (b.Y - a.Y) * t;
            }
        }
        return profile[^1].Y;
    }

    private static Settings EffectiveForZ(Settings baseSettings, List<ZRangeOverride> ranges, double z)
    {
        var d = new SettingsDelta();
        foreach (var r in ranges)
        {
            double lo = Math.Min(r.StartZ, r.EndZ), hi = Math.Max(r.StartZ, r.EndZ);
            if (z > lo && z <= hi)
                foreach (var kv in r.Values.Items) d[kv.Key] = kv.Value;
        }
        return d.IsEmpty ? baseSettings : SettingsOps.ApplyDelta(baseSettings, d);
    }

    /// <summary>
    /// Layer heights and Z tops for a mesh/settings pair. Z-range variable settings take part in the
    /// layer grid, so a layerHeight override inside a Z range changes the layer spacing there.
    /// Includes Z-axis contouring (automatic or manual profile).
    /// </summary>
    public static List<LayerInfo> ComputeLayers(Mesh mesh, Settings s, List<ZRangeOverride>? zRanges = null)
    {
        var layers = new List<LayerInfo>();
        if (mesh.Empty) return layers;
        Aabb bb = mesh.Bounds();
        if (!bb.Valid) return layers;
        double topZ = bb.Max.Z;
        if (topZ <= 1e-6) return layers;
        zRanges ??= new List<ZRangeOverride>();
        double maxZ = Math.Min(topZ, s.bedSizeZ);
        Settings s0 = EffectiveForZ(s, zRanges, 1e-3);
        double firstH = SsMath.Clamp(s0.firstLayerHeight, 0.02, 3.0);
        bool contour = s.GetBool("zContourEnabled");

        var heights = new List<double>();
        if (!contour)
        {
            heights.Add(firstH);
            double z = firstH;
            while (z < maxZ - 1e-6 && heights.Count < 50000)
            {
                // The layer that starts at z uses the settings of that Z position.
                Settings se = EffectiveForZ(s, zRanges, z + 1e-3);
                double h = SsMath.Clamp(se.layerHeight, 0.02, 2.0);
                heights.Add(h);
                z += h;
            }
        }
        else
        {
            // Walk Z on the nominal grid, pick an adaptive height for every layer, then smooth.
            var raw = new List<double>();
            double z = 0.0;
            int guard = 0;
            while (z < maxZ - 1e-6 && guard++ < 100000)
            {
                Settings se = EffectiveForZ(s, zRanges, z + 1e-3);
                double nom = Math.Max(0.02, Math.Min(SsMath.Clamp(se.layerHeight, 0.03, 1.0), Math.Max(0.05, se.zContourMinHeight)));
                double h;
                if (raw.Count == 0) h = SsMath.Clamp(se.firstLayerHeight, 0.02, 3.0);
                else if (se.zContourMode >= 0.5 && se.ZContourProfile.Count > 0) h = ProfileHeightAt(se.ZContourProfile, z, se.layerHeight);
                else h = AdaptiveHeightAt(mesh, se, z);
                double lo = Math.Min(se.zContourMinHeight, se.zContourMaxHeight);
                double hi = Math.Max(se.zContourMinHeight, se.zContourMaxHeight);
                h = SsMath.Clamp(h, lo, hi);
                raw.Add(h);
                z += nom;
            }
            int passes = (int)SsMath.Clamp(s.zContourSmooth, 0, 10);
            for (int p = 0; p < passes && raw.Count > 3; ++p)
            {
                var sm = new List<double>(raw);
                for (int i = 2; i + 1 < raw.Count; ++i) sm[i] = (raw[i - 1] + 2.0 * raw[i] + raw[i + 1]) * 0.25;
                raw = sm;
            }
            heights = raw;
        }

        double zz = 0.0;
        int idx = 0;
        foreach (double h in heights)
        {
            if (zz >= maxZ - 1e-6) break;
            double top = zz + h;
            if (top > maxZ) top = maxZ;
            double actual = top - zz;
            if (actual < 0.01 && idx > 0) break;
            layers.Add(new LayerInfo { Index = idx++, Z = top, Height = actual });
            zz = top;
        }
        return layers;
    }

    // ---------------------------------------------------------------------------------------
    // Toolpath builder
    // ---------------------------------------------------------------------------------------

    private sealed class Builder
    {
        private readonly Settings _s;
        private readonly List<ToolMove> _moves;
        private readonly double _filamentArea;
        public Vec3 Pos;
        public bool HasPos;
        private bool _retracted;
        public int CurLayer;
        public double CurLayerZ;
        private double _curLayerH = 0.2;
        public Vec2 LastSeam;
        public bool HasSeam;
        public readonly double[] FeatureTime = new double[(int)Feature.Count];
        public readonly double[] FeatureFilament = new double[(int)Feature.Count];

        public Builder(Settings settings, List<ToolMove> moves)
        {
            _s = settings;
            _moves = moves;
            double fd = Math.Max(0.5, settings.filamentDiameter);
            _filamentArea = SsMath.Pi * (fd * 0.5) * (fd * 0.5);
        }

        public Settings S => _s;

        public void EmitMove(Vec3 to, double speed, double extrusion, Feature feature)
        {
            double len = (to - Pos).Length;
            if (len < 1e-9 && Math.Abs(extrusion) < 1e-9) return;
            var m = new ToolMove
            {
                From = Pos,
                To = to,
                Speed = Math.Max(1.0, speed),
                Extrusion = extrusion,
                Feature = feature,
                Layer = CurLayer,
            };
            _moves.Add(m);
            double t = len > 1e-9 ? len / m.Speed : Math.Abs(extrusion) / m.Speed;
            FeatureTime[(int)feature] += t;
            if (extrusion > 0 && feature != Feature.Travel) FeatureFilament[(int)feature] += extrusion;
            Pos = to;
        }

        /// <summary>Travel with retraction and optional Z hop. Ends at (target.x, target.y, curLayerZ).</summary>
        public void TravelTo(Vec2 target)
        {
            var dst = new Vec3(target.X, target.Y, CurLayerZ);
            if (!HasPos)
            {
                EmitMove(dst, _s.travelSpeed, 0.0, Feature.Travel);
                HasPos = true;
                _retracted = false;
                return;
            }
            double dist = (new Vec2(Pos.X, Pos.Y) - target).Length;
            bool needRetract = _s.GetBool("retractEnabled") && _s.retractLength > 1e-6 && !_retracted && dist > _s.retractMinTravel;
            if (needRetract)
            {
                EmitMove(Pos, _s.retractSpeed, -_s.retractLength, Feature.Travel);
                _retracted = true;
            }
            double lift = needRetract && _s.retractLift > 1e-6 ? _s.retractLift : 0.0;
            if (lift > 0) EmitMove(new Vec3(Pos.X, Pos.Y, Pos.Z + lift), _s.travelSpeed, 0.0, Feature.Travel);
            if (dist > 1e-9) EmitMove(new Vec3(target.X, target.Y, Pos.Z), _s.travelSpeed, 0.0, Feature.Travel);
            if (Math.Abs(Pos.X - target.X) > 1e-9 || Math.Abs(Pos.Y - target.Y) > 1e-9)
                EmitMove(new Vec3(target.X, target.Y, Pos.Z), _s.travelSpeed, 0.0, Feature.Travel);
            if (Math.Abs(Pos.Z - CurLayerZ) > 1e-9)
                EmitMove(new Vec3(Pos.X, Pos.Y, CurLayerZ), _s.travelSpeed, 0.0, Feature.Travel);
            if (_retracted)
            {
                EmitMove(Pos, _s.retractSpeed, _s.retractLength, Feature.Travel);
                _retracted = false;
            }
        }

        public void BeginLayer(int layer, double z, double h)
        {
            CurLayer = layer;
            CurLayerZ = z;
            _curLayerH = h;
        }

        private double FeatureSpeed(double speed)
        {
            double sp = speed;
            if (CurLayer == 0) sp = Math.Min(sp, _s.firstLayerSpeed);
            return Math.Max(1.0, sp);
        }

        /// <summary>
        /// Emits one polyline. width = 0 uses the process line width. flowFactor scales the extrusion
        /// (ironing, scarf joint). Fuzzy skin (outer wall) and scarf joints (outer wall, closed) are
        /// applied here using the active settings.
        /// </summary>
        public void EmitPolyline(Path2 ptsIn, bool closed, Feature feature, double speed, double width = 0.0, double flowFactor = 1.0)
        {
            if (ptsIn.Count < 2) return;
            double w = width > 1e-6 ? width : _s.lineWidth;
            var pts = new List<Vec2>(ptsIn);
            if (closed) pts.Add(pts[0]);

            // Fuzzy skin: resample the outer wall and offset every other point sideways.
            if (feature == Feature.PerimeterOuter && _s.GetBool("fuzzySkin") && _s.fuzzySkinThickness > 1e-6)
            {
                double step = Math.Max(0.1, _s.fuzzySkinPointDist);
                double th = _s.fuzzySkinThickness;
                var fuzzy = new List<Vec2> { pts[0] };
                int cnt = 1;
                for (int i = 1; i < pts.Count; ++i)
                {
                    Vec2 a = pts[i - 1], b = pts[i];
                    double len = (b - a).Length;
                    if (len < 1e-9) continue;
                    int parts = Math.Max(1, (int)Math.Round(len / step));
                    Vec2 dir = (b - a) / len;
                    Vec2 nrm = dir.Perp();
                    for (int k = 1; k <= parts; ++k)
                    {
                        Vec2 p = a + (b - a) * ((double)k / parts);
                        bool lastOfAll = i == pts.Count - 1 && k == parts;
                        if (!lastOfAll)
                        {
                            double f = ((cnt % 2) == 0 ? 1.0 : -1.0) * th * 0.5;
                            p = p + nrm * f;
                            ++cnt;
                        }
                        fuzzy.Add(p);
                    }
                }
                pts = fuzzy;
            }

            TravelTo(pts[0]);
            double sp = FeatureSpeed(speed);
            double total = 0.0;
            for (int i = 1; i < pts.Count; ++i) total += (pts[i] - pts[i - 1]).Length;
            double scarfLen = 0.0;
            if (closed && feature == Feature.PerimeterOuter && _s.GetBool("scarfJoint") && _s.scarfJointLength > 1e-6)
                scarfLen = Math.Min(_s.scarfJointLength, total * 0.45);
            double travelled = 0.0;
            for (int i = 1; i < pts.Count; ++i)
            {
                double len = (pts[i] - pts[i - 1]).Length;
                if (len < 1e-9) continue;
                double flow = _s.extrusionMultiplier * flowFactor;
                if (scarfLen > 1e-6)
                {
                    // Taper the flow at the start and at the end of the loop: the seam becomes a scarf ramp.
                    if (travelled < scarfLen) flow *= 0.25 + 0.75 * (travelled / scarfLen);
                    else if (total - travelled < scarfLen) flow *= 0.25 + 0.75 * ((total - travelled) / scarfLen);
                }
                double e = len * w * _curLayerH / _filamentArea * flow;
                EmitMove(new Vec3(pts[i].X, pts[i].Y, CurLayerZ), sp, e, feature);
                travelled += len;
            }
            HasPos = true;
            _retracted = false;
        }
    }

    /// <summary>Rotates a closed loop so it starts at the seam point chosen by the seam setting or paint.</summary>
    private static Path2 RotateToSeam(Builder b, Path2 p, int loopIndex, List<Vec2>? seamPaints)
    {
        if (p.Count < 3) return p;
        Settings s = b.S;
        int best = 0;
        if (seamPaints != null && seamPaints.Count > 0)
        {
            double bd = double.MaxValue;
            foreach (var pp in seamPaints)
                for (int i = 0; i < p.Count; ++i)
                {
                    double d = (p[i] - pp).LengthSq;
                    if (d < bd) { bd = d; best = i; }
                }
        }
        else
        {
            int mode = (int)Math.Round(s.seamPosition);
            if (mode == 1 && b.HasSeam) // Aligned
            {
                double bd = double.MaxValue;
                for (int i = 0; i < p.Count; ++i)
                {
                    double d = (p[i] - b.LastSeam).LengthSq;
                    if (d < bd) { bd = d; best = i; }
                }
            }
            else if (mode == 2) // Rear: smallest Y, then nearest to X = 0
            {
                double bs = double.MaxValue;
                for (int i = 0; i < p.Count; ++i)
                {
                    double sc = p[i].Y * 1000.0 + Math.Abs(p[i].X);
                    if (sc < bs) { bs = sc; best = i; }
                }
            }
            else if (mode == 3) // Random (deterministic per layer and loop)
            {
                uint h = (uint)(b.CurLayer * 2654435761u) ^ (uint)(loopIndex * 40503 + 12345) ^ (uint)(p.Count * 97);
                h ^= h >> 13;
                h *= 0x5bd1e995u;
                h ^= h >> 15;
                best = (int)(h % (uint)p.Count);
            }
            else // Nearest (0), or Aligned without a previous seam
            {
                Vec2 cur = new(b.Pos.X, b.Pos.Y);
                double bd = double.MaxValue;
                for (int i = 0; i < p.Count; ++i)
                {
                    double d = (p[i] - cur).LengthSq;
                    if (d < bd) { bd = d; best = i; }
                }
            }
        }
        if (best == 0) return p;
        var q = new Path2(p.Count);
        for (int i = 0; i < p.Count; ++i) q.Add(p[(best + i) % p.Count]);
        return q;
    }

    private static void EmitPaths(Builder b, Paths2 pathsIn, bool closed, Feature feature, double speed,
        bool applySeam = false, List<Vec2>? seamPaints = null, double flowFactor = 1.0, double width = 0.0)
    {
        var paths = new List<Path2>(pathsIn.Count);
        foreach (var p in pathsIn)
            if (p.Count >= 2) paths.Add(p);
        if (paths.Count == 0) return;
        var cur = new Vec2(b.Pos.X, b.Pos.Y);
        var used = new bool[paths.Count];
        int loopIndex = 0;
        for (int k = 0; k < paths.Count; ++k)
        {
            int best = -1;
            double bestD = double.MaxValue;
            bool rev = false;
            for (int i = 0; i < paths.Count; ++i)
            {
                if (used[i]) continue;
                double d0 = (paths[i][0] - cur).Length;
                if (d0 < bestD) { bestD = d0; best = i; rev = false; }
                if (!closed)
                {
                    double d1 = (paths[i][^1] - cur).Length;
                    if (d1 < bestD) { bestD = d1; best = i; rev = true; }
                }
            }
            if (best < 0) break;
            used[best] = true;
            var p = new Path2(paths[best]);
            if (rev) p.Reverse();
            if (closed && applySeam)
            {
                p = RotateToSeam(b, p, loopIndex, seamPaints);
                b.LastSeam = p[0];
                b.HasSeam = true;
            }
            ++loopIndex;
            b.EmitPolyline(p, closed, feature, speed, width, flowFactor);
            cur = closed ? p[0] : p[^1];
        }
    }

    /// <summary>One set of parallel infill lines clipped to a region.</summary>
    private static Paths2 LineSet(Paths2 region, double spacing, double angleDeg)
    {
        var output = new Paths2();
        if (region.Count == 0 || spacing <= 1e-6) return output;
        if (!Polygons.Bounds(region, out Vec2 minPt, out Vec2 maxPt)) return output;
        Vec2 center = (minPt + maxPt) * 0.5;
        Paths2 rotated = Polygons.Rotate(region, center, -angleDeg);
        if (!Polygons.Bounds(rotated, out Vec2 rmin, out Vec2 rmax)) return output;
        double start = rmin.Y + spacing * 0.5;
        for (double y = start; y < rmax.Y; y += spacing)
        {
            Vec2 a = new(rmin.X - 1.0, y), c = new(rmax.X + 1.0, y);
            Paths2 clipped = Polygons.ClipLine(a, c, rotated);
            foreach (var seg in clipped) output.Add(seg);
        }
        return Polygons.Rotate(output, center, angleDeg);
    }

    /// <summary>
    /// Wavy or zigzag infill lines (used for gyroid and 3D honeycomb approximations). The wave makes
    /// the lines connect between layers: the phase moves with the layer index.
    /// </summary>
    private static Paths2 WavyLines(Paths2 region, double spacing, double amplitude, double wavelength, double angleDeg, double phase, bool zigzag)
    {
        var output = new Paths2();
        if (region.Count == 0 || spacing <= 1e-6) return output;
        if (!Polygons.Bounds(region, out Vec2 minPt, out Vec2 maxPt)) return output;
        Vec2 center = (minPt + maxPt) * 0.5;
        Paths2 rotated = Polygons.Rotate(region, center, -angleDeg);
        if (!Polygons.Bounds(rotated, out Vec2 rmin, out Vec2 rmax)) return output;
        double stepX = Math.Max(0.2, Math.Min(0.6, spacing * 0.25));
        double start = rmin.Y + spacing * 0.5;
        for (double y0 = start; y0 < rmax.Y; y0 += spacing)
        {
            Path2? cur = null;
            for (double x = rmin.X; x <= rmax.X + 1e-9; x += stepX)
            {
                double u = x / Math.Max(0.5, wavelength);
                double wave;
                if (zigzag)
                {
                    double f = u - Math.Floor(u);
                    wave = 1.0 - 4.0 * Math.Abs(f - 0.5);
                }
                else
                {
                    wave = Math.Sin(2.0 * Math.PI * u + phase);
                }
                var p = new Vec2(x, y0 + amplitude * wave);
                if (Polygons.PointInPaths(rotated, p))
                {
                    if (cur == null)
                    {
                        cur = new Path2();
                        output.Add(cur);
                    }
                    cur.Add(p);
                }
                else
                {
                    cur = null;
                }
            }
        }
        var cleaned = new Paths2();
        foreach (var p in output)
            if (p.Count >= 3) cleaned.Add(p);
        return Polygons.Rotate(cleaned, center, angleDeg);
    }

    private static Paths2 ConcentricLoops(Paths2 region, double spacing)
    {
        var output = new Paths2();
        if (region.Count == 0 || spacing <= 1e-6) return output;
        for (int k = 0; k < 2000; ++k)
        {
            Paths2 r = Polygons.Offset(region, -spacing * (k + 0.5));
            if (r.Count == 0) break;
            output.AddRange(r);
        }
        return output;
    }

    /// <summary>
    /// Sparse infill. Kinds: 0 Rectilinear, 1 Grid, 2 Triangles, 3 Concentric, 4 Gyroid (wave
    /// approximation), 5 Cubic, 6 3D honeycomb (zigzag approximation), 7 Lightning, 8 Adaptive cubic.
    /// </summary>
    private static void EmitSparseInfill(Builder b, Paths2 region, Settings eff, int layerIndex)
    {
        if (region.Count == 0) return;
        double density = SsMath.Clamp(eff.infillDensity, 0.0, 100.0);
        if (density <= 0.01) return;
        int kind = (int)SsMath.Clamp(Math.Round(eff.infillPattern), 0, 8);
        double angle = eff.infillAngle;
        if (kind == 3)
        {
            Paths2 loops = ConcentricLoops(region, eff.lineWidth / Math.Max(0.05, density / 100.0));
            EmitPaths(b, loops, true, Feature.Infill, eff.infillSpeed);
            return;
        }
        double spacing = eff.lineWidth / (density / 100.0);
        if (kind == 4)
        {
            Paths2 gy = WavyLines(region, spacing, spacing * 0.3, spacing * 4.0, angle + 45.0, layerIndex * Math.PI / 2.0, false);
            EmitPaths(b, gy, false, Feature.Infill, eff.infillSpeed);
            return;
        }
        if (kind == 6)
        {
            Paths2 hc = WavyLines(region, spacing, spacing * 0.35, spacing * 2.5, angle, layerIndex * Math.PI, true);
            EmitPaths(b, hc, false, Feature.Infill, eff.infillSpeed);
            return;
        }
        var lines = new Paths2();
        void Add(double deg, double sp)
        {
            lines.AddRange(LineSet(region, sp, deg));
        }
        switch (kind)
        {
            case 0:
                Add(angle + (layerIndex % 2 == 1 ? 90.0 : 0.0), spacing);
                break;
            case 1:
                Add(angle, spacing);
                Add(angle + 90.0, spacing);
                break;
            case 2:
                Add(angle, spacing);
                Add(angle + 60.0, spacing);
                Add(angle + 120.0, spacing);
                break;
            case 5: // Cubic: one direction per layer, turned 90 degrees on the next layer
                Add(angle + 45.0 + (layerIndex % 2) * 90.0, spacing * 0.85);
                break;
            case 7: // Lightning: very sparse single lines (approximation; no branch network)
                Add(angle + 45.0 + (layerIndex % 2) * 90.0, spacing * 2.5);
                break;
            case 8: // Adaptive cubic: cubic core with a denser band near the region boundary
            {
                double a = angle + 45.0 + (layerIndex % 2) * 90.0;
                Add(a, spacing);
                Paths2 band = Polygons.Difference(region, Polygons.Offset(region, -3.0));
                if (band.Count > 0) Add(a + 90.0, spacing * 0.5);
                break;
            }
        }
        EmitPaths(b, lines, false, Feature.Infill, eff.infillSpeed);
    }

    private static void EmitSolidInfill(Builder b, Paths2 region, Settings eff, int layerIndex)
    {
        if (region.Count == 0) return;
        double angle = 45.0 + (layerIndex % 2 == 1 ? 90.0 : 0.0);
        Paths2 lines = LineSet(region, eff.lineWidth, angle);
        EmitPaths(b, lines, false, Feature.SolidInfill, eff.solidInfillSpeed);
    }

    /// <summary>
    /// Prints the perimeters and infill of one zone (the whole model, or the part of a layer that one
    /// modifier volume covers). zs holds the settings that apply to the zone.
    /// </summary>
    private static void PrintZone(Builder b, Paths2 model, Settings zs, int layerIndex, int bottomLayers, int topLayers,
        Paths2 topSolid, Paths2 exposedHere, List<Vec2>? seamPaints)
    {
        if (model.Count == 0) return;
        double lw = zs.lineWidth;
        int per = (int)SsMath.Clamp(zs.perimeters, 0, 20);

        // Perimeters (outer wall first) with seam control.
        int kDone = 0;
        for (int k = 0; k < per; ++k)
        {
            Paths2 loops = Polygons.Offset(model, -lw * (k + 0.5));
            if (loops.Count == 0) break;
            Feature f = k == 0 ? Feature.PerimeterOuter : Feature.PerimeterInner;
            double sp = k == 0 ? zs.outerPerimeterSpeed : zs.perimeterSpeed;
            EmitPaths(b, loops, true, f, sp, f == Feature.PerimeterOuter, seamPaints);
            ++kDone;
        }

        // Variable-width walls: where fixed-width perimeters stop before reaching the requested
        // count, put a thin wall loop through the remaining core with the measured width.
        if (zs.GetBool("variableWidthWalls") && kDone < per)
        {
            Paths2 core = kDone == 0 ? new Paths2(model) : Polygons.Offset(model, -kDone * lw);
            if (core.Count > 0)
            {
                Paths2 thin = Polygons.Offset(core, -lw * 0.3);
                if (thin.Count == 0) thin = core;
                foreach (var lp in thin)
                {
                    if (lp.Count < 3) continue;
                    double area = Polygons.PathArea(lp), plen = Polygons.PathLength(lp, true);
                    double est = plen > 1e-6 ? 2.0 * area / plen : lw;
                    double w = SsMath.Clamp(est, lw * 0.5, lw * 1.5);
                    b.EmitPolyline(lp, true, Feature.PerimeterInner, zs.perimeterSpeed, w);
                }
            }
        }

        // Infill: solid top/bottom regions and sparse region.
        Paths2 region = per > 0 ? Polygons.Offset(model, -per * lw) : new Paths2(model);
        if (region.Count == 0) region = Polygons.Offset(model, -Math.Max(0.0, per - 0.5) * lw);
        if (region.Count == 0) return;
        var solidRegion = new Paths2();
        var sparseRegion = new Paths2();
        if (layerIndex < bottomLayers)
        {
            solidRegion = region;
        }
        else
        {
            if (zs.infillDensity < 100.0 && topLayers > 0 && topSolid.Count > 0)
                solidRegion = Polygons.Intersect(region, topSolid);
            if (zs.infillDensity >= 100.0) solidRegion = region;
            else if (solidRegion.Count > 0) sparseRegion = Polygons.Difference(region, solidRegion);
            else sparseRegion = region;
        }
        EmitSolidInfill(b, solidRegion, zs, layerIndex);

        // Gap fill: small slivers of the solid region that the solid lines did not cover.
        if (solidRegion.Count > 0 && zs.GetBool("gapFill"))
        {
            double solidAngle = 45.0 + (layerIndex % 2 == 1 ? 90.0 : 0.0);
            Paths2 solidLines = LineSet(solidRegion, zs.lineWidth, solidAngle);
            Paths2 covered = Polygons.OffsetOpen(solidLines, zs.lineWidth * 0.45);
            Paths2 gaps = Polygons.Difference(solidRegion, covered);
            if (gaps.Count > 0)
            {
                Paths2 fill = LineSet(gaps, Math.Max(0.1, zs.lineWidth * 0.9), solidAngle + 90.0);
                EmitPaths(b, fill, false, Feature.GapFill, zs.solidInfillSpeed);
            }
        }

        // Ironing: slow passes with a small flow over the real top surfaces.
        if (solidRegion.Count > 0 && zs.GetBool("ironingEnabled") && exposedHere.Count > 0)
        {
            Paths2 iron = Polygons.Intersect(solidRegion, exposedHere);
            if (iron.Count > 0)
            {
                double ia = 45.0 + (layerIndex % 2 == 1 ? 90.0 : 0.0);
                Paths2 il = LineSet(iron, Math.Max(0.05, zs.lineWidth * 0.9), ia);
                EmitPaths(b, il, false, Feature.Ironing, zs.ironingSpeed, false, null, SsMath.Clamp(zs.ironingFlow, 0.0, 50.0) / 100.0);
            }
        }

        EmitSparseInfill(b, sparseRegion, zs, layerIndex);
    }

    // ---------------------------------------------------------------------------------------
    // Main slicing routine
    // ---------------------------------------------------------------------------------------

    public static SliceResult SliceMesh(Mesh meshIn, Settings settingsIn, List<ZRangeOverride>? zRanges = null, Action<int, int>? progress = null,
        List<ModifierVolume>? modifiers = null, List<PaintRegion>? supportPaints = null, List<Vec2>? seamPaintWorld = null)
    {
        zRanges ??= new List<ZRangeOverride>();
        var res = new SliceResult();
        Settings baseSettings = settingsIn.Clone();
        // Sanitise inputs.
        baseSettings.layerHeight = SsMath.Clamp(baseSettings.layerHeight, 0.03, 1.0);
        baseSettings.firstLayerHeight = SsMath.Clamp(baseSettings.firstLayerHeight, 0.03, 1.5);
        baseSettings.lineWidth = SsMath.Clamp(baseSettings.lineWidth, 0.1, 3.0);
        baseSettings.perimeters = SsMath.Clamp(baseSettings.perimeters, 0, 20);
        baseSettings.infillDensity = SsMath.Clamp(baseSettings.infillDensity, 0, 100);
        baseSettings.bedSizeX = Math.Max(20.0, baseSettings.bedSizeX);
        baseSettings.bedSizeY = Math.Max(20.0, baseSettings.bedSizeY);
        baseSettings.bedSizeZ = Math.Max(10.0, baseSettings.bedSizeZ);
        baseSettings.filamentDiameter = Math.Max(0.5, baseSettings.filamentDiameter);
        res.Used = baseSettings;

        if (meshIn.Empty)
        {
            res.Error = "No mesh data to slice.";
            return res;
        }
        Aabb bb = meshIn.Bounds();
        if (bb.Max.Z > baseSettings.bedSizeZ + 0.01)
        {
            res.Warnings.Add(string.Format(CultureInfo.InvariantCulture,
                "Model is {0:0.00} mm tall, taller than the bed Z size ({1:0.0} mm). Slicing is clipped to the bed.",
                bb.Max.Z, baseSettings.bedSizeZ));
        }
        var layers = ComputeLayers(meshIn, baseSettings, zRanges);
        if (layers.Count == 0)
        {
            res.Error = "Model is flat on the bed or below it. Use 'Place on Bed' first.";
            return res;
        }
        int n = layers.Count;
        res.Layers = layers;

        var layerZ = new List<double>(n);
        var layerH = new List<double>(n);
        for (int i = 0; i < n; ++i)
        {
            layerZ.Add(layers[i].Z);
            layerH.Add(layers[i].Height);
        }

        // Pass 1: slice the model at every layer.
        var contours = new List<Paths2>(n);
        for (int i = 0; i < n; ++i)
        {
            var sl = MeshOps.SliceAtZ(meshIn, layerZ[i]);
            contours.Add(sl.Loops.Count > 0 ? Polygons.Union(sl.Loops) : new Paths2());
            progress?.Invoke(1 + (int)(40.0 * (i + 1) / n), 100);
        }

        // Pass 2: supports (mesh, layer grid, modifier volumes and painted strokes).
        List<Paths2> supportPolys = baseSettings.GetBool("supportEnabled")
            ? Supports.Generate(meshIn, baseSettings, layerZ, layerH, contours, modifiers, supportPaints)
            : EmptyPaths(n);
        progress?.Invoke(50, 100);

        // Settings modifier volumes (non-empty overrides) act on their own XY region of each layer.
        var settingsMods = new List<ModifierVolume>();
        if (modifiers != null)
            foreach (var m in modifiers)
                if (m.Kind == ModifierKind.Settings && !m.Overrides.IsEmpty && !m.Mesh.Empty) settingsMods.Add(m);

        // Pass 3: toolpaths.
        var b = new Builder(baseSettings, res.Moves);

        // Base infill regions for top-surface detection.
        var baseInfill = new List<Paths2>(n);
        for (int i = 0; i < n; ++i)
        {
            Paths2 bi;
            if (contours[i].Count == 0) bi = new Paths2();
            else
            {
                bi = baseSettings.perimeters > 0.5 ? Polygons.Offset(contours[i], -baseSettings.perimeters * baseSettings.lineWidth) : contours[i];
                if (bi.Count == 0 && baseSettings.perimeters < 1.5) bi = contours[i];
            }
            baseInfill.Add(bi);
        }
        var exposed = new List<Paths2>(n);
        for (int i = 0; i < n; ++i)
        {
            Paths2 above = i + 1 < n ? baseInfill[i + 1] : new Paths2();
            if (baseInfill[i].Count == 0) exposed.Add(new Paths2());
            else if (above.Count == 0) exposed.Add(baseInfill[i]);
            else exposed.Add(Polygons.Difference(baseInfill[i], above));
        }

        int topLayers = (int)SsMath.Clamp(baseSettings.solidTopLayers, 0, 30);
        int bottomLayers = (int)SsMath.Clamp(baseSettings.solidBottomLayers, 0, 30);

        // Support interface layers: the top N layers of every support area are dense roof layers.
        int interfaceLayers = (int)SsMath.Clamp(baseSettings.supportInterfaceLayers, 0, 10);
        var supportTop = new bool[n];
        for (int i = 0; i < n; ++i)
        {
            if (supportPolys[i].Count == 0) continue;
            if (i + 1 >= n || supportPolys[i + 1].Count == 0) { supportTop[i] = true; continue; }
            Paths2 diff = Polygons.Difference(supportPolys[i], supportPolys[i + 1]);
            if (diff.Count > 0 && Polygons.PathsArea(diff) > 0.25) supportTop[i] = true;
        }

        for (int i = 0; i < n; ++i)
        {
            b.BeginLayer(i, layerZ[i], layerH[i]);
            Settings eff = EffectiveForZ(baseSettings, zRanges, layerZ[i]);
            Paths2 model = contours[i];
            Paths2 sup = supportPolys[i];
            double lw = eff.lineWidth;

            // Skirt + brim on the first layer.
            if (i == 0)
            {
                var hull = new Paths2(model);
                if (sup.Count > 0) hull.AddRange(sup);
                if (hull.Count > 0)
                {
                    hull = Polygons.Union(hull);
                    int skirts = (int)SsMath.Clamp(eff.skirtLoops, 0, 10);
                    for (int k = 0; k < skirts; ++k)
                    {
                        Paths2 sk = Polygons.Offset(hull, eff.skirtGap + lw * (k + 0.5));
                        EmitPaths(b, sk, true, Feature.Skirt, eff.skirtSpeed);
                    }
                    double brim = Math.Max(0.0, eff.brimWidth);
                    if (brim > 0.0 && model.Count > 0)
                    {
                        int count = (int)Math.Ceiling(brim / lw);
                        for (int k = 0; k < count; ++k)
                        {
                            double total = Math.Min(brim, lw * count);
                            double d = total - lw * k - lw * 0.5;
                            if (d <= 0.0) break;
                            Paths2 br = Polygons.Offset(model, d);
                            EmitPaths(b, br, true, Feature.Brim, eff.skirtSpeed);
                        }
                    }
                }
            }

            // Model zones: whole outline with the layer settings, split by settings modifier volumes.
            Paths2 topSolid = new Paths2();
            if (topLayers > 0)
            {
                for (int j = i; j < Math.Min(n, i + topLayers); ++j)
                {
                    if (exposed[j].Count == 0) continue;
                    topSolid.AddRange(exposed[j]);
                }
                if (topSolid.Count > 0) topSolid = Polygons.Union(topSolid);
            }
            if (model.Count > 0)
            {
                if (settingsMods.Count == 0)
                {
                    PrintZone(b, model, eff, i, bottomLayers, topLayers, topSolid, exposed[i], seamPaintWorld);
                }
                else
                {
                    var zones = new List<(Paths2 Region, Settings S)>();
                    var covered = new Paths2();
                    foreach (var mz in settingsMods)
                    {
                        Paths2 mp = MeshOps.SliceAtZ(mz.Mesh, layerZ[i]).Loops;
                        if (mp.Count == 0) continue;
                        mp = Polygons.Union(mp);
                        Paths2 reg = Polygons.Intersect(model, mp);
                        if (reg.Count == 0) continue;
                        zones.Add((reg, SettingsOps.ApplyDelta(eff, mz.Overrides)));
                        covered.AddRange(mp);
                    }
                    if (zones.Count == 0)
                    {
                        PrintZone(b, model, eff, i, bottomLayers, topLayers, topSolid, exposed[i], seamPaintWorld);
                    }
                    else
                    {
                        covered = Polygons.Union(covered);
                        Paths2 rest = Polygons.Difference(model, covered);
                        if (rest.Count > 0) PrintZone(b, rest, eff, i, bottomLayers, topLayers, topSolid, exposed[i], seamPaintWorld);
                        foreach (var z in zones) PrintZone(b, z.Region, z.S, i, bottomLayers, topLayers, topSolid, exposed[i], seamPaintWorld);
                    }
                }
            }

            // Supports.
            if (sup.Count > 0)
            {
                bool tree = Supports.IsTree(eff);
                bool snug = Supports.SupportTypeIndex(eff) == 1;
                bool iface = false;
                if (interfaceLayers > 0)
                {
                    for (int t = i; t <= Math.Min(n - 1, i + interfaceLayers - 1); ++t)
                    {
                        if (supportTop[t]) { iface = true; break; }
                    }
                }
                double ifaceSpacing = lw / (SsMath.Clamp(eff.supportInterfaceDensity, 20.0, 100.0) / 100.0);

                if (tree)
                {
                    // Each support polygon is a branch cross-section; print its rings.
                    // Interface layers print dense rings to make a solid roof.
                    double ringStep = iface ? ifaceSpacing : lw;
                    Feature rf = iface ? Feature.SupportInterface : Feature.Support;
                    foreach (var loop in sup)
                    {
                        var cur = new Paths2 { loop };
                        for (int ring = 0; ring < 24; ++ring)
                        {
                            if (cur.Count == 0) break;
                            EmitPaths(b, cur, true, rf, eff.supportSpeed);
                            cur = Polygons.Offset(cur, -ringStep);
                        }
                    }
                }
                else
                {
                    Paths2 inner = Polygons.Offset(sup, -lw * 0.5);
                    if (inner.Count == 0) inner = sup;
                    if (iface)
                    {
                        EmitPaths(b, inner, true, Feature.SupportInterface, eff.supportSpeed);
                        Paths2 lines = LineSet(inner, ifaceSpacing, i % 2 == 1 ? 90.0 : 0.0);
                        EmitPaths(b, lines, false, Feature.SupportInterface, eff.supportSpeed);
                    }
                    else if (snug)
                    {
                        // Snug: solid columns, no sparse hatch.
                        EmitPaths(b, inner, true, Feature.Support, eff.supportSpeed);
                        Paths2 lines = LineSet(inner, lw, i % 2 == 1 ? 90.0 : 0.0);
                        EmitPaths(b, lines, false, Feature.Support, eff.supportSpeed);
                    }
                    else
                    {
                        EmitPaths(b, inner, true, Feature.Support, eff.supportSpeed);
                        double density = SsMath.Clamp(eff.supportDensity, 2.0, 100.0);
                        double spacing = lw / (density / 100.0);
                        Paths2 lines = LineSet(inner, spacing, i % 2 == 1 ? 90.0 : 0.0);
                        EmitPaths(b, lines, false, Feature.Support, eff.supportSpeed);
                    }
                }
            }
            progress?.Invoke(50 + (int)(50.0 * (i + 1) / n), 100);
        }

        // Feature stats.
        for (int f = 0; f < (int)Feature.Count; ++f)
        {
            res.Stats.ByFeature[f].TimeSeconds = b.FeatureTime[f];
            res.Stats.ByFeature[f].FilamentMm = b.FeatureFilament[f];
        }
        res.Stats.Moves = res.Moves.Count;
        res.Stats.Layers = n;
        // Each layer change costs a small amount of time (Z move + possible firmware wait).
        res.Stats.ByFeature[(int)Feature.Travel].TimeSeconds += 0.25 * n;
        FinalizeStats(res.Stats, baseSettings);
        for (int f = 0; f < (int)Feature.Count; ++f)
            if (res.Stats.ByFeature[f].TimeSeconds > 0.0 || res.Stats.ByFeature[f].FilamentMm > 0.0)
                res.FeatureOrder.Add((Feature)f);
        res.Ok = true;
        progress?.Invoke(100, 100);
        return res;
    }

    private static List<Paths2> EmptyPaths(int n)
    {
        var l = new List<Paths2>(n);
        for (int i = 0; i < n; ++i) l.Add(new Paths2());
        return l;
    }

    public static void FinalizeStats(SliceStats stats, Settings settings)
    {
        double totalTime = 0.0, totalFil = 0.0;
        for (int f = 0; f < (int)Feature.Count; ++f)
        {
            totalTime += stats.ByFeature[f].TimeSeconds;
            totalFil += stats.ByFeature[f].FilamentMm;
        }
        stats.TimeSeconds = totalTime;
        stats.FilamentMm = totalFil;
        double fd = Math.Max(0.5, settings.filamentDiameter);
        double areaMm2 = SsMath.Pi * (fd * 0.5) * (fd * 0.5);
        stats.FilamentGrams = totalFil * areaMm2 * 0.001 * Math.Max(0.5, settings.filamentDensity);
    }

    public static string FormatDuration(double seconds)
    {
        if (seconds < 0) seconds = 0;
        long total = (long)Math.Round(seconds);
        long h = total / 3600, m = (total % 3600) / 60, s = total % 60;
        if (h > 0) return string.Format(CultureInfo.InvariantCulture, "{0}h {1:00}m {2:00}s", h, m, s);
        if (m > 0) return string.Format(CultureInfo.InvariantCulture, "{0}m {1:00}s", m, s);
        return string.Format(CultureInfo.InvariantCulture, "{0}s", s);
    }

    public static string FormatFilament(double mm)
    {
        return mm >= 1000.0
            ? string.Format(CultureInfo.InvariantCulture, "{0:0.00} m", mm / 1000.0)
            : string.Format(CultureInfo.InvariantCulture, "{0:0.0} mm", mm);
    }
}
