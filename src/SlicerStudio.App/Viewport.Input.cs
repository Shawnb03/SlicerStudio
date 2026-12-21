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
