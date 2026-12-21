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

public enum ViewTool { Select, Move, Scale, Rotate, Mirror, Cut, Measure, PaintSupport, PaintSeam }
public enum ViewMode { Prepare, Preview }

/// <summary>
/// Software 3D view (painter's algorithm) drawn with Avalonia's 2D drawing context:
/// bed grid, shaded models, selection box, toolpath preview, measurement, orbit/pan/zoom.
/// </summary>
public sealed class Viewport : Control
{
    public event Action<int>? ObjectPicked;
    public event Action? ObjectMoved;
    public event Action<string>? MeasureChanged;
    public event Action<string>? CursorPosition;
    public event Action? PaintStrokeStarting;
    public event Action? PaintChanged;

    /// <summary>Paint tool: true = support blocker stroke, false = support enforcer stroke.</summary>
    public bool PaintBlocker { get; set; }
    public double PaintRadius { get; set; } = 2.5;

    private bool _overhangHeat;
    private double _heatAngle = 45.0;
    private bool _painting;
    private SupportPaint? _paintStroke;

    private List<SceneObject>? _objects;
    private int _selected = -1;
    private ViewTool _tool = ViewTool.Select;
    private ViewMode _mode = ViewMode.Prepare;

    private Vec3 _bed = new(370, 250, 270);
    private Vec3 _target = new(0, 0, 20);
    private double _yaw = -55.0;
    private double _pitch = 27.0;
    private double _distance = 360.0;
    private const double Fov = 32.0;
    // camera basis
    private Vec3 _eye, _fwd, _right, _up;

    private SliceResult? _preview;
    private Settings _previewSettings = new();
    private int _currentLayer = -1;
    private int _moveLimit = -1;
    private bool _showModelInPreview;
    private readonly bool[] _featureVisible = new bool[(int)Feature.Count];

    // mouse state
    private bool _pressed;
    private bool _dragging;
    private bool _dragOrbit;
    private bool _dragPan;
    private bool _dragObject;
    private Point _pressPos, _lastPos;
    private double _dragPlaneZ;
    private Vec2 _dragStartHit;
    private Vec3 _dragStartObjPos;

    private readonly List<Vec3> _measure = new();

    private readonly Dictionary<uint, IBrush> _brushCache = new();

    public Viewport()
    {
        ClipToBounds = true;
        Focusable = true;
        for (int i = 0; i < (int)Feature.Count; ++i) _featureVisible[i] = i != (int)Feature.Travel;
        UpdateCameraBasis();
    }

    public static Color FeatureColor(Feature f) => f switch
    {
        Feature.Travel => Color.FromRgb(150, 156, 166),
        Feature.Skirt => Color.FromRgb(46, 196, 182),
        Feature.Brim => Color.FromRgb(27, 153, 139),
        Feature.PerimeterOuter => Color.FromRgb(255, 122, 24),
        Feature.PerimeterInner => Color.FromRgb(255, 190, 70),
        Feature.SolidInfill => Color.FromRgb(226, 70, 70),
        Feature.Infill => Color.FromRgb(240, 208, 70),
        Feature.Bridge => Color.FromRgb(70, 140, 255),
        Feature.Support => Color.FromRgb(150, 125, 255),
        Feature.SupportInterface => Color.FromRgb(185, 160, 255),
        Feature.GapFill => Color.FromRgb(90, 220, 160),
        Feature.Ironing => Color.FromRgb(120, 190, 235),
        _ => Color.FromRgb(230, 230, 230),
    };

    private double W => Bounds.Width;
    private double H => Bounds.Height;

    public void SetObjects(List<SceneObject> objects) { _objects = objects; InvalidateVisual(); }
    public void SetBed(Vec3 bed) { _bed = bed; InvalidateVisual(); }
    public void SetSelected(int index) { if (_selected != index) { _selected = index; InvalidateVisual(); } }
    public ViewTool Tool => _tool;
    public ViewMode Mode => _mode;

    public void SetTool(ViewTool t)
    {
        _tool = t;
        Cursor = new Cursor(t == ViewTool.Move ? StandardCursorType.Hand : (t == ViewTool.Measure || t == ViewTool.PaintSupport || t == ViewTool.PaintSeam ? StandardCursorType.Cross : StandardCursorType.Arrow));
        InvalidateVisual();
    }

    /// <summary>Overhang heatmap in Prepare mode: flatter downward faces turn from orange to red.</summary>
    public void SetOverhangHeat(bool on, double thresholdAngleDeg)
    {
        _overhangHeat = on;
        _heatAngle = SsMath.Clamp(thresholdAngleDeg, 1.0, 89.0);
        InvalidateVisual();
    }

    public void SetMode(ViewMode m) { _mode = m; InvalidateVisual(); }

    public void SetPreview(SliceResult? result, Settings settings)
    {
        _preview = result;
        _previewSettings = settings.Clone();
        InvalidateVisual();
    }

    public void ClearPreview() { _preview = null; InvalidateVisual(); }

    public void SetCurrentLayer(int layer, int moveLimit = -1)
    {
        _currentLayer = layer;
        _moveLimit = moveLimit;
        InvalidateVisual();
    }

    public void SetShowModelInPreview(bool v) { _showModelInPreview = v; InvalidateVisual(); }

    public void SetFeatureVisible(Feature f, bool v) { _featureVisible[(int)f] = v; InvalidateVisual(); }

    public void ClearMeasure()
    {
        _measure.Clear();
        MeasureChanged?.Invoke("");
        InvalidateVisual();
    }

    public void ResetView()
    {
        _target = new Vec3(-_bed.X * 0.05, 0, Math.Min(_bed.Z * 0.12, 45.0));
        _yaw = -55.0;
        _pitch = 27.0;
        _distance = Math.Max(_bed.X, _bed.Y) * 1.75 + 40.0;
        UpdateCameraBasis();
        InvalidateVisual();
    }

    public void FrameBounds(Aabb b)
    {
        if (!b.Valid) return;
        _target = b.Center;
        Vec3 s = b.Size;
        double r = Math.Max(s.X, Math.Max(s.Y, s.Z));
        _distance = Math.Max(40.0, r * 2.3 + 50.0);
        UpdateCameraBasis();
        InvalidateVisual();
    }

    public void ViewIso() { _yaw = -55.0; _pitch = 28.0; UpdateCameraBasis(); InvalidateVisual(); }
    public void ViewTop() { _yaw = -90.0; _pitch = 89.0; UpdateCameraBasis(); InvalidateVisual(); }
    public void ViewFront() { _yaw = -90.0; _pitch = 2.0; UpdateCameraBasis(); InvalidateVisual(); }
    public void ViewRight() { _yaw = 0.0; _pitch = 2.0; UpdateCameraBasis(); InvalidateVisual(); }

    private void UpdateCameraBasis()
    {
        double yaw = _yaw * SsMath.Pi / 180.0, pitch = _pitch * SsMath.Pi / 180.0;
        pitch = SsMath.Clamp(pitch, -1.5, 1.5533);
        var dir = new Vec3(Math.Cos(pitch) * Math.Cos(yaw), Math.Cos(pitch) * Math.Sin(yaw), Math.Sin(pitch));
        _eye = _target + dir * _distance;
        _fwd = (_target - _eye).Normalized();
        var up = new Vec3(0, 0, 1);
        if (Math.Abs(_fwd.Dot(up)) > 0.999) up = new Vec3(0, 1, 0);
        _right = _fwd.Cross(up).Normalized();
        _up = _right.Cross(_fwd).Normalized();
    }

    public bool Project(Vec3 world, out Point screen)
    {
        Vec3 d = world - _eye;
        double xc = d.Dot(_right), yc = d.Dot(_up), zc = d.Dot(_fwd);
        if (zc < 0.1)
        {
            screen = default;
            return false;
        }
        double focal = H / (2.0 * Math.Tan(Fov * SsMath.Pi / 360.0));
        screen = new Point(W * 0.5 + focal * xc / zc, H * 0.5 - focal * yc / zc);
        return true;
    }

    private void ScreenToRay(Point pos, out Vec3 origin, out Vec3 dir)
    {
        double focal = H / (2.0 * Math.Tan(Fov * SsMath.Pi / 360.0));
        double xc = (pos.X - W * 0.5) / focal;
        double yc = -(pos.Y - H * 0.5) / focal;
        origin = _eye;
        dir = (_fwd + _right * xc + _up * yc).Normalized();
    }

    private bool PickPoint(Point pos, out Vec3 hit)
    {
        ScreenToRay(pos, out Vec3 origin, out Vec3 dir);
        if (_objects != null)
        {
            double bestT = 1e300;
            bool found = false;
            Vec3 bestHit = default;
            foreach (var obj in _objects)
            {
                if (!obj.Visible || obj.Mesh.Empty) continue;
                Mesh wm = MeshOps.Transform(obj.Mesh, obj.Matrix());
                if (MeshOps.RayMesh(wm, origin, dir, out double t, out Vec3 hp, out _) && t < bestT)
                {
                    bestT = t;
                    bestHit = hp;
                    found = true;
                }
            }
            if (found)
            {
                hit = bestHit;
                return true;
            }
        }
        // Fall back to the bed plane z = 0.
        if (Math.Abs(dir.Z) > 1e-6)
        {
            double t = -origin.Z / dir.Z;
            if (t > 0)
            {
                hit = origin + dir * t;
                return true;
            }
        }
        hit = default;
        return false;
    }

    private bool PickObjectSurface(Point pos, out int index, out Vec3 hitPoint)
    {
        index = -1;
        hitPoint = default;
        ScreenToRay(pos, out Vec3 origin, out Vec3 dir);
        double bestT = 1e300;
        if (_objects != null)
        {
            for (int i = 0; i < _objects.Count; ++i)
            {
                SceneObject o = _objects[i];
                if (!o.Visible || o.Mesh.Empty) continue;
                Mesh wm = MeshOps.Transform(o.Mesh, o.Matrix());
                if (MeshOps.RayMesh(wm, origin, dir, out double t, out Vec3 hp, out _) && t < bestT)
                {
                    bestT = t;
                    index = i;
                    hitPoint = hp;
                }
            }
        }
        return index >= 0;
    }

    /// <summary>
    /// Paint tool: adds a dab at the surface point under the cursor. Support paint strokes are stored
    /// in the object's local XY plane; seam paint points are stored as local XY points.
    /// </summary>
    private void PaintAt(Point pos)
    {
        if (!PickObjectSurface(pos, out int index, out Vec3 hp) || _objects == null) return;
        SceneObject o = _objects[index];
        Mat4 inv = o.Matrix().InvertAffine();
        Vec3 lp = inv.Apply(hp);
        var p2 = new Vec2(lp.X, lp.Y);
        if (_tool == ViewTool.PaintSeam)
        {
            foreach (var q in o.SeamPaints)
                if ((q - p2).Length < 0.5) return;
            o.SeamPaints.Add(p2);
        }
        else
        {
            if (_paintStroke == null)
            {
                _paintStroke = new SupportPaint { Blocker = PaintBlocker, Radius = PaintRadius };
                o.SupportPaints.Add(_paintStroke);
            }
            if (_paintStroke.Points.Count == 0 || (_paintStroke.Points[^1] - p2).Length >= Math.Max(0.3, PaintRadius * 0.35))
                _paintStroke.Points.Add(p2);
            else
                return;
        }
        PaintChanged?.Invoke();
        InvalidateVisual();
    }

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

    public override void Render(DrawingContext ctx)
    {
        UpdateCameraBasis();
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
            // First index with layer >= current.
            int lo = 0, hi = moves.Count;
            while (lo < hi)
            {
                int mid = (lo + hi) / 2;
                if (moves[mid].Layer < _currentLayer) lo = mid + 1;
                else hi = mid;
            }
            curStart = lo;
            int lo2 = curStart, hi2 = moves.Count;
            while (lo2 < hi2)
            {
                int mid = (lo2 + hi2) / 2;
                if (moves[mid].Layer <= _currentLayer) lo2 = mid + 1;
                else hi2 = mid;
            }
            curEnd = lo2;
        }
        int curLimit = _moveLimit >= 0 ? Math.Min(curEnd, curStart + _moveLimit) : curEnd;

        void DrawRange(int from, int to, bool allowTravel, bool emphasise)
        {
            if (from >= to) return;
            int lastF = -1;
            IPen? pen = null;
            for (int i = from; i < to; ++i)
            {
                ToolMove mv = moves[i];
                int f = (int)mv.Feature;
                if (!_featureVisible[f]) continue;
                bool isTravel = mv.Feature == Feature.Travel;
                if (isTravel && !allowTravel) continue;
                if (mv.Extrusion <= 0.0 && Math.Abs(mv.From.X - mv.To.X) < 1e-9 && Math.Abs(mv.From.Y - mv.To.Y) < 1e-9)
                    continue; // pure retract / Z move
                if (pen == null || f != lastF)
                {
                    Color c = FeatureColor(mv.Feature);
                    pen = isTravel
                        ? new Pen(BrushFor(c), 0.9, new DashStyle(new double[] { 2, 2 }, 0))
                        : new Pen(BrushFor(c), emphasise ? 1.7 : 1.25);
                    lastF = f;
                }
                if (Project(mv.From, out Point a) && Project(mv.To, out Point b)) ctx.DrawLine(pen, a, b);
            }
        }

        // Completed layers below the current one (no travels, to keep it readable).
        DrawRange(0, curStart, false, false);
        // Travels of the current layer, then its extrusion moves on top.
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

    // ---------------------------------------------------------------------------------------
    // Input
    // ---------------------------------------------------------------------------------------

    protected override void OnPointerPressed(PointerPressedEventArgs e)
    {
        base.OnPointerPressed(e);
        Focus();
        var pt = e.GetCurrentPoint(this);
        Point pos = pt.Position;
        _pressed = true;
        _dragging = false;
        _dragOrbit = false;
        _dragPan = false;
        _dragObject = false;
        _pressPos = pos;
        _lastPos = pos;
        bool shift = e.KeyModifiers.HasFlag(KeyModifiers.Shift);

        if (pt.Properties.IsMiddleButtonPressed || (pt.Properties.IsLeftButtonPressed && shift))
        {
            _dragPan = true;
        }
        else if (pt.Properties.IsLeftButtonPressed)
        {
            if ((_tool == ViewTool.PaintSupport || _tool == ViewTool.PaintSeam) && _mode == ViewMode.Prepare && _objects != null)
            {
                // Start a paint stroke. One press = one undo step.
                _painting = true;
                _paintStroke = null;
                PaintStrokeStarting?.Invoke();
                PaintAt(pos);
                e.Pointer.Capture(this);
                e.Handled = true;
                return;
            }
            if (_tool == ViewTool.Move && _mode == ViewMode.Prepare && _objects != null && _selected >= 0 && _selected < _objects.Count)
            {
                // Start dragging the selected object when the click lands on it.
                ScreenToRay(pos, out Vec3 origin, out Vec3 dir);
                SceneObject o = _objects[_selected];
                Mesh wm = MeshOps.Transform(o.Mesh, o.Matrix());
                if (o.Visible && MeshOps.RayMesh(wm, origin, dir, out double _, out _, out _))
                {
                    // One drag = one undo step. The snapshot is taken before the object moves.
                    PaintStrokeStarting?.Invoke();
                    _dragObject = true;
                    _dragStartObjPos = o.Position;
                    _dragPlaneZ = o.WorldBounds().Min.Z;
                    if (Math.Abs(dir.Z) > 1e-6)
                    {
                        double tt = (_dragPlaneZ - origin.Z) / dir.Z;
                        Vec3 hp = origin + dir * tt;
                        _dragStartHit = new Vec2(hp.X, hp.Y);
                    }
                    else
                    {
                        _dragStartHit = new Vec2(o.Position.X, o.Position.Y);
                    }
                    Cursor = new Cursor(StandardCursorType.SizeAll);
                }
            }
            if (!_dragObject) _dragOrbit = true;
        }
        e.Pointer.Capture(this);
        e.Handled = true;
        InvalidateVisual();
    }

    protected override void OnPointerMoved(PointerEventArgs e)
    {
        base.OnPointerMoved(e);
        Point pos = e.GetPosition(this);
        if (_pressed && _painting)
        {
            PaintAt(pos);
            _lastPos = pos;
            return;
        }
        if (_pressed)
        {
            double dx = pos.X - _lastPos.X, dy = pos.Y - _lastPos.Y;
            if (Math.Abs(pos.X - _pressPos.X) + Math.Abs(pos.Y - _pressPos.Y) > 3) _dragging = true;
            if (_dragPan)
            {
                double scale = _distance * Math.Tan(Fov * SsMath.Pi / 360.0) * 2.0 / Math.Max(1, H);
                _target = _target - _right * (dx * scale) + _up * (dy * scale);
                UpdateCameraBasis();
            }
            else if (_dragOrbit && _dragging)
            {
                _yaw -= dx * 0.4;
                _pitch += dy * 0.35;
                _pitch = SsMath.Clamp(_pitch, -20.0, 89.5);
                UpdateCameraBasis();
            }
            else if (_dragObject && _objects != null && _selected >= 0 && _selected < _objects.Count)
            {
                ScreenToRay(pos, out Vec3 origin, out Vec3 dir);
                if (Math.Abs(dir.Z) > 1e-6)
                {
                    double tt = (_dragPlaneZ - origin.Z) / dir.Z;
                    Vec3 hp = origin + dir * tt;
                    SceneObject o = _objects[_selected];
                    o.Position = new Vec3(
                        _dragStartObjPos.X + (hp.X - _dragStartHit.X),
                        _dragStartObjPos.Y + (hp.Y - _dragStartHit.Y),
                        o.Position.Z);
                    ObjectMoved?.Invoke();
                }
            }
            _lastPos = pos;
            InvalidateVisual();
        }
        else
        {
            // Hover: report bed coordinates.
            ScreenToRay(pos, out Vec3 origin, out Vec3 dir);
            if (Math.Abs(dir.Z) > 1e-6)
            {
                double tt = -origin.Z / dir.Z;
                if (tt > 0)
                {
                    Vec3 hp = origin + dir * tt;
                    CursorPosition?.Invoke(string.Format(CultureInfo.InvariantCulture, "X {0:0.0}  Y {1:0.0} mm", hp.X, hp.Y));
                }
            }
        }
    }

    protected override void OnPointerReleased(PointerReleasedEventArgs e)
    {
        base.OnPointerReleased(e);
        if (_painting)
        {
            _painting = false;
            _paintStroke = null;
            _pressed = false;
            _dragging = false;
            e.Pointer.Capture(null);
            PaintChanged?.Invoke();
            InvalidateVisual();
            return;
        }
        bool wasDragging = _dragging;
        bool wasObject = _dragObject;
        _pressed = false;
        _dragging = false;
        _dragOrbit = _dragPan = _dragObject = false;
        e.Pointer.Capture(null);
        if (wasObject)
        {
            Cursor = new Cursor(StandardCursorType.Hand);
            ObjectMoved?.Invoke();
            InvalidateVisual();
            return;
        }
        if (e.InitialPressMouseButton != MouseButton.Left || wasDragging) return;

        Point pos = e.GetPosition(this);
        if (_mode != ViewMode.Prepare) return;
        if (_tool == ViewTool.Measure)
        {
            if (PickPoint(pos, out Vec3 hit))
            {
                if (_measure.Count >= 2) _measure.Clear();
                _measure.Add(hit);
                if (_measure.Count == 2)
                {
                    Vec3 d = _measure[1] - _measure[0];
                    MeasureChanged?.Invoke(string.Format(CultureInfo.InvariantCulture,
                        "Distance: {0:0.00} mm   (dX {1:0.00}, dY {2:0.00}, dZ {3:0.00})", d.Length, d.X, d.Y, d.Z));
                }
                else
                {
                    MeasureChanged?.Invoke(string.Format(CultureInfo.InvariantCulture,
                        "First point: X {0:0.00}  Y {1:0.00}  Z {2:0.00} mm. Click a second point.", hit.X, hit.Y, hit.Z));
                }
                InvalidateVisual();
            }
            return;
        }
        // Pick an object.
        if (_objects != null)
        {
            ScreenToRay(pos, out Vec3 origin, out Vec3 dir);
            double bestT = 1e300;
            int best = -1;
            for (int i = 0; i < _objects.Count; ++i)
            {
                SceneObject o = _objects[i];
                if (!o.Visible || o.Mesh.Empty) continue;
                Mesh wm = MeshOps.Transform(o.Mesh, o.Matrix());
                if (MeshOps.RayMesh(wm, origin, dir, out double t, out _, out _) && t < bestT)
                {
                    bestT = t;
                    best = i;
                }
            }
            _selected = best;
            ObjectPicked?.Invoke(best);
            InvalidateVisual();
        }
    }

    protected override void OnPointerWheelChanged(PointerWheelEventArgs e)
    {
        base.OnPointerWheelChanged(e);
        double steps = e.Delta.Y;
        _distance *= Math.Pow(0.88, steps);
        _distance = SsMath.Clamp(_distance, 20.0, 5000.0);
        UpdateCameraBasis();
        InvalidateVisual();
        e.Handled = true;
    }

    protected override void OnKeyDown(KeyEventArgs e)
    {
        base.OnKeyDown(e);
        if (e.Key == Key.Escape)
        {
            if (_tool == ViewTool.Measure) ClearMeasure();
            else ObjectPicked?.Invoke(-1);
            e.Handled = true;
        }
    }
}
