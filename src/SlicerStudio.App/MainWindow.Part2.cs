// SlicerStudio - main window, Simplify3D-style layout and workflow
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Controls.Templates;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Avalonia.VisualTree;
using SlicerStudio.Core;

namespace SlicerStudio.App;

public sealed partial class MainWindow : Window
{

    private void OnMirror(int axis)
    {
        if (_selected < 0 || _selected >= _session.Objects.Count)
        {
            Status("Select a model first.");
            return;
        }
        PushUndo();
        SceneObject o = _session.Objects[_selected];
        Vec3 c = o.LocalBounds().Center;
        Mat4 m = Mat4.Translation(c) * Mat4.Mirror(axis) * Mat4.Translation(-c);
        o.Mesh = MeshOps.Transform(o.Mesh, m);
        InvalidateSlice();
        _viewport.InvalidateVisual();
        UpdateModelInfo();
        Status($"Mirrored {o.Name} on the {"XYZ"[axis]} axis.");
        _session.Modified = true;
        UpdateTitle();
    }

    private void OnResetTransform()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) return;
        PushUndo();
        SceneObject o = _session.Objects[_selected];
        o.Rotation = new Vec3(0, 0, 0);
        o.Scale = new Vec3(1, 1, 1);
        o.PlaceOnBed();
        o.CenterOnBed();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }

    private void OnDeleteObject()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) return;
        PushUndo();
        _session.Objects.RemoveAt(_selected);
        _selected = Math.Min(_selected, _session.Objects.Count - 1);
        _viewport.SetSelected(_selected);
        RefreshModelsList();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }

    private void OnDuplicateObject()
    {
        PushUndo();
        if (_selected < 0 || _selected >= _session.Objects.Count) return;
        SceneObject orig = _session.Objects[_selected];
        SceneObject copy = orig.Clone();
        copy.Name = string.IsNullOrEmpty(copy.FilePath) ? copy.Name + " copy" : copy.Name;
        Settings s = _session.ActiveProcessObj.Settings;
        double nx = orig.Position.X + 15.0;
        copy.Position = new Vec3(nx > s.bedSizeX * 0.5 - 5.0 ? orig.Position.X : nx, orig.Position.Y, orig.Position.Z);
        double ny = orig.Position.Y + 15.0;
        copy.Position = new Vec3(copy.Position.X, ny > s.bedSizeY * 0.5 - 5.0 ? orig.Position.Y : ny, copy.Position.Z);
        _session.Objects.Add(copy);
        _selected = _session.Objects.Count - 1;
        _viewport.SetSelected(_selected);
        RefreshModelsList();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }

    private void AssignProcess(int objIndex, int procIdx)
    {
        if (objIndex < 0 || objIndex >= _session.Objects.Count) return;
        PushUndo();
        _session.Objects[objIndex].ProcessIndex = procIdx;
        _session.Modified = true;
        RefreshModelsList();
        InvalidateSlice();
        Status(procIdx < 0 ? "Model uses the active process." : $"Model assigned to process '{_session.Processes[procIdx].Name}'.");
    }

    private async Task OnEditObjectOverridesAsync()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count)
        {
            Status("Select a model first.");
            return;
        }
        SceneObject o = _session.Objects[_selected];
        Settings baseSettings = _session.ProcessFor(o).Settings;
        var dlg = new OverrideEditorWindow($"Per-Object Settings - {o.Name}", "Checked settings override the process settings for this model only. " +
            "The model is sliced with its own effective settings.", baseSettings, o.Overrides);
        if (!await dlg.ShowDialog<bool>(this)) return;
        PushUndo();
        o.Overrides = dlg.Delta;
        _session.Modified = true;
        RefreshModelsList();
        InvalidateSlice();
        UpdateModelInfo();
        UpdateTitle();
        Status(o.Overrides.IsEmpty ? "Per-object overrides cleared." : $"Per-object overrides applied to {o.Name}.");
    }

    private async Task OnCutAsync()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count)
        {
            Status("Select a model first.");
            return;
        }
        SceneObject o = _session.Objects[_selected];
        Aabb b = o.WorldBounds();
        if (!b.Valid) return;
        var dlg = new CutWindow(b.Min, b.Max);
        if (!await dlg.ShowDialog<bool>(this)) return;
        var normal = new Vec3(0, 0, 0);
        normal[dlg.Axis] = 1.0;
        var point = new Vec3(0, 0, 0);
        point[dlg.Axis] = dlg.Offset;
        Mat4 world = o.Matrix();
        Mesh wm = MeshOps.Transform(o.Mesh, world);
        Mesh partA = MeshOps.Cut(wm, point, normal, dlg.KeepPositive, out bool capOk);
        if (partA.Triangles.Count == 0)
        {
            await AppDialogs.Info(this, "Cut", "The cut plane does not cross the model. Choose a plane position inside the model.");
            return;
        }
        PushUndo();
        string oldName = o.Name;
        int procIdx = o.ProcessIndex;
        o.Mesh = partA;
        o.Position = new Vec3(0, 0, 0);
        o.Rotation = new Vec3(0, 0, 0);
        o.Scale = new Vec3(1, 1, 1);
        o.FilePath = "";
        o.Name = oldName + " (A)";
        if (dlg.KeepBoth)
        {
            Mesh partB = MeshOps.Cut(wm, point, normal, !dlg.KeepPositive, out _);
            if (partB.Triangles.Count > 0)
            {
                _session.Objects.Add(new SceneObject
                {
                    Name = oldName + " (B)",
                    Mesh = partB,
                    Position = new Vec3(0, 0, 0),
                    Color = new Rgb(210, 160, 110),
                    ProcessIndex = procIdx,
                });
            }
        }
        RefreshModelsList();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
        Status(capOk ? "Model cut and capped. Both parts stay closed." : "Model cut. Warning: the cut surface could not be capped (open mesh).");
    }

    private void OnMeasure()
    {
        SetTool(ViewTool.Measure);
        _viewport.ClearMeasure();
        Status("Measure: click two points on the model or the bed. Press Esc to clear.");
    }

    private void OnMeasureText(string text)
    {
        if (_measureLabel != null) _measureLabel.Text = string.IsNullOrEmpty(text) ? "" : text + "   ";
    }

    // ---------------------------------------------------------------------------------------
    // Processes
    // ---------------------------------------------------------------------------------------

    private void OnProcessRowChanged()
    {
        if (_updatingLists) return;
        int row = _processList.SelectedIndex;
        if (row < 0 || row >= _session.Processes.Count || row == _session.ActiveProcess) return;
        _session.ActiveProcess = row;
        ApplyBedFromActiveProcess();
        InvalidateSlice();
        Status("Active process: " + _session.Processes[row].Name);
    }

    private async Task OnEditProcessAsync()
    {
        PushUndo();
        var dlg = new ProcessSettingsWindow(_session.ActiveProcessObj);
        if (!await dlg.ShowDialog<bool>(this)) return;
        _session.Processes[_session.ActiveProcess] = dlg.Result();
        _session.Modified = true;
        RefreshProcessesList();
        RefreshModelsList();
        ApplyBedFromActiveProcess();
        InvalidateSlice();
        UpdateTitle();
        Status("Process settings updated.");
    }

    private async Task OnAddProcessAsync()
    {
        PushUndo();
        Process p = _session.ActiveProcessObj.Clone();
        p.Name = "Custom Process " + (_session.Processes.Count + 1);
        p.ZRanges.Clear();
        var dlg = new ProcessSettingsWindow(p);
        if (!await dlg.ShowDialog<bool>(this)) return;
        _session.Processes.Add(dlg.Result());
        _session.ActiveProcess = _session.Processes.Count - 1;
        _session.Modified = true;
        RefreshProcessesList();
        ApplyBedFromActiveProcess();
        InvalidateSlice();
        UpdateTitle();
    }

    private void OnDuplicateProcess()
    {
        PushUndo();
        Process p = _session.ActiveProcessObj.Clone();
        p.Name += " (copy)";
        _session.Processes.Add(p);
        _session.ActiveProcess = _session.Processes.Count - 1;
        _session.Modified = true;
        RefreshProcessesList();
        InvalidateSlice();
        UpdateTitle();
    }

    private async Task OnRemoveProcessAsync()
    {
        if (_session.Processes.Count <= 1)
        {
            await AppDialogs.Info(this, "Remove Process", "At least one process is required.");
            return;
        }
        PushUndo();
        int removed = _session.ActiveProcess;
        _session.Processes.RemoveAt(removed);
        foreach (var o in _session.Objects)
        {
            if (o.ProcessIndex == removed) o.ProcessIndex = -1;
            else if (o.ProcessIndex > removed) o.ProcessIndex -= 1;
        }
        _session.ActiveProcess = Math.Min(removed, _session.Processes.Count - 1);
        _session.Modified = true;
        RefreshProcessesList();
        RefreshModelsList();
        ApplyBedFromActiveProcess();
        InvalidateSlice();
        UpdateTitle();
    }

    private async Task OnEditZContourAsync()
    {
        var dlg = new ZContourWindow(_session.ActiveProcessObj.Settings);
        if (!await dlg.ShowDialog<bool>(this)) return;
        PushUndo();
        Settings s = dlg.Result();
        _session.ActiveProcessObj.Settings = s;
        _session.Modified = true;
        InvalidateSlice();
        UpdateTitle();
        Status(s.GetBool("zContourEnabled") ? $"Z-axis contouring enabled for '{_session.ActiveProcessObj.Name}'." : "Z-axis contouring disabled.");
    }

}
