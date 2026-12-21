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

public sealed partial class Viewport : Control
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

    // Preview cache: completed layers are projected once and kept as geometries, so playback and
    // slider drags do not re-project every move of every lower layer on each frame.
    private sealed class CachedLayer
    {
        public readonly List<(Feature F, StreamGeometry Geo)> Parts = new();
    }
    private readonly Dictionary<int, CachedLayer> _layerCache = new();
    private SliceResult? _cachePreview;
    private string _cacheCameraSig = "";
    private readonly IPen?[] _solidPens = new IPen?[(int)Feature.Count];
    private readonly IPen?[] _travelPens = new IPen?[(int)Feature.Count];
    private readonly IPen?[] _emphPens = new IPen?[(int)Feature.Count];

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

    private void InvalidatePreviewCache()
    {
        _layerCache.Clear();
        _cacheCameraSig = "";
    }

    public void SetPreview(SliceResult? result, Settings settings)
    {
        _preview = result;
        _previewSettings = settings.Clone();
        InvalidatePreviewCache();
        InvalidateVisual();
    }

    public void ClearPreview() { _preview = null; InvalidatePreviewCache(); InvalidateVisual(); }

    public void SetCurrentLayer(int layer, int moveLimit = -1)
    {
        _currentLayer = layer;
        _moveLimit = moveLimit;
        InvalidateVisual();
    }

    public void SetShowModelInPreview(bool v) { _showModelInPreview = v; InvalidatePreviewCache(); InvalidateVisual(); }

    public void SetFeatureVisible(Feature f, bool v)
    {
        if (_featureVisible[(int)f] == v) return;
        _featureVisible[(int)f] = v;
        InvalidatePreviewCache();
        InvalidateVisual();
    }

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

}
