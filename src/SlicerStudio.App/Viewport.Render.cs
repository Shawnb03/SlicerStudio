// SlicerStudio - 3D viewport: software-rendered model view, toolpaths, picking, tools
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Media;
using SlicerStudio.Core;

namespace SlicerStudio.App;

public sealed partial class Viewport : Control
{
    private IBrush BrushFor(Color c)
    {
        uint key = ((uint)c.A << 24) | ((uint)c.R << 16) | ((uint)c.G << 8) | c.B;
        if (!_brushCache.TryGetValue(key, out IBrush? b))
        {
            b = new SolidColorBrush(c);
            _brushCache[key] = b;
        }
        return b;
    }

    private static StreamGeometry PolygonGeometry(IReadOnlyList<Point> pts)
    {
        var g = new StreamGeometry();
        using (var ctx = g.Open())
        {
            ctx.BeginFigure(pts[0], true);
            for (int i = 1; i < pts.Count; ++i) ctx.LineTo(pts[i]);
            ctx.EndFigure(true);
        }
        return g;
    }

    private static FormattedText Text(string text, double size, IBrush brush) =>
        new(text, CultureInfo.InvariantCulture, FlowDirection.LeftToRight, Typeface.Default, size, brush);

    private IPen PenFor(Feature f, bool travel, bool emphasise = false)
    {
        var cache = travel ? _travelPens : (emphasise ? _emphPens : _solidPens);
        int i = (int)f;
        if (cache[i] == null)
        {
            Color c = FeatureColor(f);
            cache[i] = travel
                ? new Pen(BrushFor(c), 0.9, new DashStyle(new double[] { 2, 2 }, 0))
                : new Pen(BrushFor(c), emphasise ? 1.7 : 1.25);
        }
        return cache[i]!;
    }

    private static int FirstIndexOfLayer(List<ToolMove> moves, int layer)
    {
        int lo = 0, hi = moves.Count;
        while (lo < hi)
        {
            int mid = (lo + hi) / 2;
            if (moves[mid].Layer < layer) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }

    /// <summary>Projects the extrusion moves of one completed layer once and caches the geometry.</summary>
    private CachedLayer GetLayerGeom(int layer, List<ToolMove> moves)
    {
        if (_layerCache.TryGetValue(layer, out CachedLayer? cached)) return cached;
        if (_layerCache.Count >= 512) _layerCache.Clear();
        var cl = new CachedLayer();
        int lo = FirstIndexOfLayer(moves, layer);
        int hi = FirstIndexOfLayer(moves, layer + 1);
        var segs = new Dictionary<Feature, List<(Point A, Point B)>>();
        for (int i = lo; i < hi; ++i)
        {
            ToolMove mv = moves[i];
            if (mv.Feature == Feature.Travel) continue;
            if (!_featureVisible[(int)mv.Feature]) continue;
            if (mv.Extrusion <= 0.0 && Math.Abs(mv.From.X - mv.To.X) < 1e-9 && Math.Abs(mv.From.Y - mv.To.Y) < 1e-9)
                continue; // pure retract / Z move
            if (!Project(mv.From, out Point a) || !Project(mv.To, out Point b)) continue;
            if (!segs.TryGetValue(mv.Feature, out List<(Point, Point)>? list))
            {
                list = new List<(Point, Point)>();
                segs[mv.Feature] = list;
            }
            list.Add((a, b));
        }
        foreach (var kv in segs)
        {
            var g = new StreamGeometry();
            using (StreamGeometryContext c = g.Open())
            {
                c.BeginFigure(kv.Value[0].A, false);
                Point end = kv.Value[0].B;
                c.LineTo(end);
                for (int k = 1; k < kv.Value.Count; ++k)
                {
                    var s = kv.Value[k];
                    if (Math.Abs(s.A.X - end.X) + Math.Abs(s.A.Y - end.Y) > 0.5)
                    {
                        c.EndFigure(false);
                        c.BeginFigure(s.A, false);
                    }
                    c.LineTo(s.B);
                    end = s.B;
                }
                c.EndFigure(false);
            }
            cl.Parts.Add((kv.Key, g));
        }
        _layerCache[layer] = cl;
        return cl;
    }

    public override void Render(DrawingContext ctx)
    {
        UpdateCameraBasis();
        // Drop the cached layer geometry when the camera or the view size changed.
        string camSig = string.Create(CultureInfo.InvariantCulture,
            $"{W:0.##}|{H:0.##}|{_yaw:0.###}|{_pitch:0.###}|{_distance:0.###}|{_target.X:0.###}|{_target.Y:0.###}|{_target.Z:0.###}");
        if (!ReferenceEquals(_cachePreview, _preview) || camSig != _cacheCameraSig)
        {
            _layerCache.Clear();
            _cachePreview = _preview;
            _cacheCameraSig = camSig;
        }
        // Background gradient.
        var bg = new LinearGradientBrush
        {
            StartPoint = new RelativePoint(0, 0, RelativeUnit.Relative),
            EndPoint = new RelativePoint(0, 1, RelativeUnit.Relative),
            GradientStops =
            {
                new GradientStop(Color.FromRgb(30, 34, 42), 0.0),
                new GradientStop(Color.FromRgb(18, 20, 26), 1.0),
            },
        };
        ctx.FillRectangle(bg, new Rect(0, 0, W, H));

        DrawBed(ctx);
        if (_mode == ViewMode.Prepare || _showModelInPreview) DrawObjects(ctx);
        if (_mode == ViewMode.Preview && _preview != null) DrawPreview(ctx);
        DrawMeasure(ctx);
        DrawHud(ctx);
    }

    private void DrawBed(DrawingContext ctx)
    {
        double hx = _bed.X * 0.5, hy = _bed.Y * 0.5;
        var corners = new[]
        {
            new Vec3(-hx, -hy, 0), new Vec3(hx, -hy, 0), new Vec3(hx, hy, 0), new Vec3(-hx, hy, 0),
        };
        var plate = new List<Point>(4);
        foreach (var c in corners)
            if (Project(c, out Point s)) plate.Add(s);
        if (plate.Count == 4)
            ctx.DrawGeometry(BrushFor(Color.FromArgb(210, 40, 46, 58)), null, PolygonGeometry(plate));

        // Grid lines every 10 mm.
        var gridPen = new Pen(BrushFor(Color.FromArgb(150, 74, 84, 102)), 1.0);
        const double step = 10.0;
        for (double x = -hx; x <= hx + 1e-6; x += step)
            if (Project(new Vec3(x, -hy, 0), out Point a) && Project(new Vec3(x, hy, 0), out Point b))
                ctx.DrawLine(gridPen, a, b);
        for (double y = -hy; y <= hy + 1e-6; y += step)
            if (Project(new Vec3(-hx, y, 0), out Point a) && Project(new Vec3(hx, y, 0), out Point b))
                ctx.DrawLine(gridPen, a, b);

        // Border.
        if (plate.Count == 4)
            ctx.DrawGeometry(null, new Pen(BrushFor(Color.FromRgb(120, 170, 255)), 2.0), PolygonGeometry(plate));

        // Axis arrows at the bed centre (X red, Y green, Z blue).
        if (Project(new Vec3(0, 0, 0), out Point so))
        {
            var axes = new (Vec3 V, Color C, string N)[]
            {
                (new Vec3(30, 0, 0), Color.FromRgb(255, 90, 90), "X"),
                (new Vec3(0, 30, 0), Color.FromRgb(90, 220, 120), "Y"),
                (new Vec3(0, 0, 30), Color.FromRgb(90, 150, 255), "Z"),
            };
            foreach (var ax in axes)
            {
                if (!Project(ax.V, out Point sa)) continue;
                ctx.DrawLine(new Pen(BrushFor(ax.C), 2.0), so, sa);
                ctx.DrawText(Text(ax.N, 12, BrushFor(ax.C)), new Point(sa.X + 4, sa.Y - 16));
            }
        }
    }

    private void DrawObjects(DrawingContext ctx)
    {
        if (_objects == null) return;
        var tris = new List<(Geometry Geo, Color Color, double Depth)>();
        Vec3 light = new Vec3(0.35, -0.55, 0.76).Normalized();

        for (int oi = 0; oi < _objects.Count; ++oi)
        {
            SceneObject o = _objects[oi];
            if (!o.Visible || o.Mesh.Empty) continue;
            Mat4 m = o.Matrix();
            bool mirrored = m.Determinant3() < 0;
            var wv = new Vec3[o.Mesh.Vertices.Count];
            for (int i = 0; i < wv.Length; ++i) wv[i] = m.Apply(o.Mesh.Vertices[i]);
            Color baseColor = oi == _selected
                ? Color.FromRgb(255, 160, 70)
                : Color.FromRgb(o.Color.R, o.Color.G, o.Color.B);
            foreach (var t in o.Mesh.Triangles)
            {
                Vec3 a = wv[t.A];
                Vec3 b = wv[t.B];
                Vec3 c = wv[t.C];
                Vec3 n = (b - a).Cross(c - a);
                double nl = n.Length;
                if (nl < 1e-14) continue;
                n = n / nl;
                if (mirrored) n = -n;
                double diff = Math.Abs(n.Dot(light));
                double shade = 0.32 + 0.68 * diff;
                Vec3 da = a - _eye, db = b - _eye, dc = c - _eye;
                double za = da.Dot(_fwd), zb = db.Dot(_fwd), zc = dc.Dot(_fwd);
                if (za < 0.1 || zb < 0.1 || zc < 0.1) continue;
                Project(a, out Point pa);
                Project(b, out Point pb);
                Project(c, out Point pc);
                Color color;
                if (_overhangHeat)
                {
                    // Overhang heatmap: flat downward faces get hot colours (orange to red), faces
                    // within the support angle stay grey, and other faces are dimmed.
                    double cosT = Math.Cos(_heatAngle * SsMath.Pi / 180.0);
                    if (n.Z <= -cosT - 1e-9)
                    {
                        double sev = SsMath.Clamp((-n.Z - cosT) / Math.Max(1e-6, 1.0 - cosT), 0.0, 1.0);
                        byte hr = 255, hg = (byte)(170 - 150 * sev), hb = (byte)(40 - 30 * sev);
                        color = Color.FromRgb((byte)(hr * (0.55 + 0.45 * shade)), (byte)(hg * (0.55 + 0.45 * shade)), (byte)(hb * (0.55 + 0.45 * shade)));
                    }
                    else if (n.Z < 0.0)
                    {
                        color = Color.FromRgb(120, 90, 60);
                    }
                    else
                    {
                        byte g = (byte)(70 + 90 * shade);
                        color = Color.FromRgb(g, g, (byte)(g + 12));
                    }
                }
                else
                {
                    color = Color.FromRgb((byte)(baseColor.R * shade), (byte)(baseColor.G * shade), (byte)(baseColor.B * shade));
                }
                tris.Add((PolygonGeometry(new[] { pa, pb, pc }), color, (za + zb + zc) / 3.0));
            }
        }
        tris.Sort((x, y) => y.Depth.CompareTo(x.Depth));
        foreach (var t in tris)
        {
            IBrush br = BrushFor(t.Color);
            ctx.DrawGeometry(br, new Pen(br, 0.6), t.Geo);
        }

        // Bounding box of the selected object.
        if (_objects != null && _selected >= 0 && _selected < _objects.Count)
        {
            SceneObject o = _objects[_selected];
            if (o.Visible)
            {
                Aabb b = o.WorldBounds();
                if (b.Valid)
                {
                    var cs = new[]
                    {
                        new Vec3(b.Min.X, b.Min.Y, b.Min.Z), new Vec3(b.Max.X, b.Min.Y, b.Min.Z),
                        new Vec3(b.Max.X, b.Max.Y, b.Min.Z), new Vec3(b.Min.X, b.Max.Y, b.Min.Z),
                        new Vec3(b.Min.X, b.Min.Y, b.Max.Z), new Vec3(b.Max.X, b.Min.Y, b.Max.Z),
                        new Vec3(b.Max.X, b.Max.Y, b.Max.Z), new Vec3(b.Min.X, b.Max.Y, b.Max.Z),
                    };
                    int[,] edges = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
                    var pen = new Pen(BrushFor(Color.FromRgb(255, 190, 90)), 1.4, new DashStyle(new double[] { 4, 3 }, 0));
                    for (int e = 0; e < 12; ++e)
                        if (Project(cs[edges[e, 0]], out Point p1) && Project(cs[edges[e, 1]], out Point p2))
                            ctx.DrawLine(pen, p1, p2);
                }
            }
        }
    }

    private void DrawPreview(DrawingContext ctx)
    {
        if (_preview == null) return;
        var moves = _preview.Moves;
        if (moves.Count == 0) return;

        int curStart = 0, curEnd = moves.Count;
        if (_currentLayer >= 0)
        {
            curStart = FirstIndexOfLayer(moves, _currentLayer);
            curEnd = FirstIndexOfLayer(moves, _currentLayer + 1);
        }
        int curLimit = _moveLimit >= 0 ? Math.Min(curEnd, curStart + _moveLimit) : curEnd;

        // Completed layers below the current one (no travels, to keep it readable). Projected once.
        int lower = _currentLayer >= 0 ? Math.Min(_currentLayer, _preview.Layers.Count) : 0;
        for (int l = 0; l < lower; ++l)
        {
            CachedLayer cl = GetLayerGeom(l, moves);
            foreach (var (f, geo) in cl.Parts)
                ctx.DrawGeometry(null, PenFor(f, false), geo);
        }

        // Current layer: travels first, then its extrusion moves on top.
        void DrawRange(int from, int to, bool allowTravel, bool emphasise)
        {
            if (from >= to) return;
            for (int i = from; i < to; ++i)
            {
                ToolMove mv = moves[i];
                int f = (int)mv.Feature;
                if (!_featureVisible[f]) continue;
                bool isTravel = mv.Feature == Feature.Travel;
                if (isTravel && !allowTravel) continue;
                if (mv.Extrusion <= 0.0 && Math.Abs(mv.From.X - mv.To.X) < 1e-9 && Math.Abs(mv.From.Y - mv.To.Y) < 1e-9)
                    continue; // pure retract / Z move
                if (Project(mv.From, out Point a) && Project(mv.To, out Point b))
                    ctx.DrawLine(PenFor(mv.Feature, isTravel, emphasise), a, b);
            }
        }
        DrawRange(curStart, curLimit, true, false);
        DrawRange(curStart, curLimit, false, true);
    }

    private void DrawMeasure(DrawingContext ctx)
    {
        if (_measure.Count == 0) return;
        var cyan = BrushFor(Color.FromRgb(80, 230, 255));
        var pen = new Pen(cyan, 2.0);
        var pts = new List<Point>();
        foreach (var m in _measure)
            if (Project(m, out Point s)) pts.Add(s);
        if (pts.Count >= 1)
            ctx.DrawEllipse(_measure.Count >= 2 ? null : cyan, pen, pts[0], 4.0, 4.0);
        if (pts.Count == 2)
        {
            ctx.DrawEllipse(null, pen, pts[1], 4.0, 4.0);
            ctx.DrawLine(pen, pts[0], pts[1]);
            double d = (_measure[1] - _measure[0]).Length;
            string label = d.ToString("0.00", CultureInfo.InvariantCulture) + " mm";
            var ft = Text(label, 12, cyan);
            var mid = new Point((pts[0].X + pts[1].X) * 0.5, (pts[0].Y + pts[1].Y) * 0.5 - 14.0);
            var r = new Rect(mid.X - ft.Width / 2 - 6, mid.Y - ft.Height / 2 - 3, ft.Width + 12, ft.Height + 6);
            ctx.DrawRectangle(BrushFor(Color.FromArgb(220, 15, 20, 28)), null, new RoundedRect(r, 4));
            ctx.DrawText(ft, new Point(r.X + 6, r.Y + 3));
        }
    }

    private void DrawHud(DrawingContext ctx)
    {
        string title = _mode == ViewMode.Prepare ? "PREPARE" : "PREVIEW";
        var sub = "";
        if (_mode == ViewMode.Prepare)
        {
            sub = _tool switch
            {
                ViewTool.Select => "Select: click a model. Left-drag orbits, middle/shift-drag pans, wheel zooms.",
                ViewTool.Move => "Move: drag the selected model on the bed.",
                ViewTool.Measure => "Measure: click two points on the model or bed.",
                ViewTool.PaintSupport => "Paint support: click or drag on a model. Esc stops painting.",
                ViewTool.PaintSeam => "Paint seam: click the model where the outer wall seam should go. Esc stops painting.",
                _ => "Left-drag orbits, middle-drag pans, wheel zooms.",
            };
        }
        else if (_preview != null)
        {
            int li = _currentLayer;
            if (li >= 0 && li < _preview.Layers.Count)
            {
                sub = string.Format(CultureInfo.InvariantCulture, "Layer {0} / {1}   Z = {2:0.00} mm   height = {3:0.00} mm",
                    li + 1, _preview.Layers.Count, _preview.Layers[li].Z, _preview.Layers[li].Height);
            }
        }
        var titleRect = new Rect(14, 10, 110, 24);
        Color badge = _mode == ViewMode.Prepare ? Color.FromArgb(220, 52, 110, 200) : Color.FromArgb(220, 200, 120, 30);
        ctx.DrawRectangle(BrushFor(badge), null, new RoundedRect(titleRect, 4));
        var ft = Text(title, 13, Brushes.White);
        ctx.DrawText(ft, new Point(titleRect.X + (titleRect.Width - ft.Width) / 2, titleRect.Y + (titleRect.Height - ft.Height) / 2));
        if (sub.Length > 0)
            ctx.DrawText(Text(sub, 12, BrushFor(Color.FromRgb(190, 200, 214))), new Point(134, 15));
    }

}
