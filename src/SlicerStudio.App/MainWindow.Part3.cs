// SlicerStudio - main window, Simplify3D-style layout and workflow
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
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
    private void RecheckIfActive(ToggleButton btn, ViewTool tool)
    {
        if (_viewport.Tool != tool) return;
        _updatingTools = true;
        btn.IsChecked = true;
        _updatingTools = false;
    }

    private void RefreshModelsList()
    {
        _updatingLists = true;
        // Clear the selection first: the list is bound to _modelRows, so clearing the
        // rows while an index is selected makes Avalonia throw on Windows.
        _modelsList.SelectedIndex = -1;
        _modelsList.SelectedItems?.Clear();
        _modelRows.Clear();
        foreach (var o in _session.Objects)
        {
            string procName = o.ProcessIndex >= 0 && o.ProcessIndex < _session.Processes.Count
                ? _session.Processes[o.ProcessIndex].Name
                : "active process";
            _modelRows.Add(new ModelRow
            {
                Visible = o.Visible,
                Text = $"{o.Name}  [{procName}]{(o.Overrides.IsEmpty ? "" : " *")}{(o.Modifiers.Count > 0 ? $" +{o.Modifiers.Count} mod" : "")}",
                Tip = string.IsNullOrEmpty(o.FilePath) ? o.Name : o.FilePath,
            });
        }
        _modelsList.ItemsSource = null;
        _modelsList.ItemsSource = _modelRows;
        _modelsList.SelectedIndex = _selected >= 0 && _selected < _modelRows.Count ? _selected : -1;
        _updatingLists = false;
    }

    private void RefreshProcessesList()
    {
        _updatingLists = true;
        _processList.SelectedIndex = -1;
        _processList.SelectedItems?.Clear();
        _processList.ItemsSource = null;
        _processList.ItemsSource = _session.Processes.Select(p => p.Name).ToList();
        _processList.SelectedIndex = _session.ActiveProcess >= 0 && _session.ActiveProcess < _session.Processes.Count ? _session.ActiveProcess : -1;
        _updatingLists = false;
    }

    private void UpdateTransformPanel()
    {
        _updatingPanel = true;
        bool has = _selected >= 0 && _selected < _session.Objects.Count;
        if (has)
        {
            SceneObject o = _session.Objects[_selected];
            for (int k = 0; k < 3; ++k)
            {
                _pos[k].Value = (decimal)o.Position[k];
                _rot[k].Value = (decimal)o.Rotation[k];
                _scale[k].Value = (decimal)(o.Scale[k] * 100.0);
                _pos[k].IsEnabled = true;
                _rot[k].IsEnabled = true;
                _scale[k].IsEnabled = true;
            }
            _overridesBtn.IsEnabled = true;
        }
        else
        {
            for (int k = 0; k < 3; ++k)
            {
                _pos[k].IsEnabled = false;
                _rot[k].IsEnabled = false;
                _scale[k].IsEnabled = false;
            }
            _overridesBtn.IsEnabled = false;
        }
        _updatingPanel = false;
        UpdateModelInfo();
    }

    private void UpdateModelInfo()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count)
        {
            _modelInfo.Text = "No model selected.";
            return;
        }
        SceneObject o = _session.Objects[_selected];
        Vec3 sz = o.WorldBounds().Size;
        string text = string.Format(CultureInfo.InvariantCulture, "{0}\nSize: {1:0.0} x {2:0.0} x {3:0.0} mm   Triangles: {4}",
            o.Name, sz.X, sz.Y, sz.Z, o.Mesh.Triangles.Count);
        if (!o.Overrides.IsEmpty) text += $"\nPer-object overrides: {o.Overrides.Count} setting(s)";
        _modelInfo.Text = text;
    }

    private void ApplyBedFromActiveProcess()
    {
        Settings s = _session.ActiveProcessObj.Settings;
        _viewport.SetBed(new Vec3(s.bedSizeX, s.bedSizeY, s.bedSizeZ));
    }

    private void SyncViewportFeatures()
    {
        _updatingLegend = true;
        int ci = 0;
        for (int f = 0; f < (int)Feature.Count; ++f)
        {
            bool on = ci < _legendChecks.Count && _legendChecks[ci].IsChecked == true;
            _viewport.SetFeatureVisible((Feature)f, on);
            ++ci;
        }
        _updatingLegend = false;
    }

    private void InvalidateSlice()
    {
        if (_session.HasResult || _previewMode)
        {
            _session.Result = null;
            if (_previewMode)
            {
                ExitPreviewMode();
                Status("Model or settings changed. Press Slice (F6) to refresh the preview.");
            }
        }
        UpdateTitle();
    }

    private void UpdateTitle()
    {
        string name = string.IsNullOrEmpty(_session.ProjectPath) ? "Untitled" : Path.GetFileName(_session.ProjectPath);
        string title = $"SlicerStudio {Slicer.Version} - {name}{(_session.Modified ? " *" : "")}";
        if (_previewMode) title += " [Preview]";
        if (_busy) title += " [Slicing...]";
        Title = title;
    }

    // ---------------------------------------------------------------------------------------
    // Model operations
    // ---------------------------------------------------------------------------------------

    /// <summary>Scriptable: loads a model and selects it.</summary>
    public bool LoadModel(string path, bool select = true)
    {
        LastError = "";
        PushUndo();
        bool repair = _session.ActiveProcessObj.Settings.GetBool("repairOnImport");
        SceneObject? o = _session.LoadModel(path, repair);
        if (o == null)
        {
            LastError = _session.LastError;
            return false;
        }
        if (select)
        {
            _selected = _session.Objects.Count - 1;
            _viewport.SetSelected(_selected);
        }
        if (_session.Objects.Count == 1) _viewport.FrameBounds(o.WorldBounds());
        RefreshModelsList();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();

        Settings s = _session.ActiveProcessObj.Settings;
        Aabb b = o.Mesh.Bounds();
        Vec3 sz = b.Size;
        if (sz.X > s.bedSizeX || sz.Y > s.bedSizeY || sz.Z > s.bedSizeZ)
        {
            Status(string.Format(CultureInfo.InvariantCulture,
                "Loaded {0}. Note: the model ({1:0.0} x {2:0.0} x {3:0.0} mm) is larger than the bed ({4:0} x {5:0} x {6:0} mm). Use Scale or Cut to fit it.",
                Path.GetFileName(path), sz.X, sz.Y, sz.Z, s.bedSizeX, s.bedSizeY, s.bedSizeZ));
        }
        else
        {
            Status(string.Format(CultureInfo.InvariantCulture, "Loaded {0} ({1} triangles, {2:0.0} x {3:0.0} x {4:0.0} mm).",
                Path.GetFileName(path), o.Mesh.Triangles.Count, sz.X, sz.Y, sz.Z));
        }
        return true;
    }

    private async Task OnImportModelAsync()
    {
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Import Model",
            AllowMultiple = true,
            FileTypeFilter = new[]
            {
                new FilePickerFileType("3D Models") { Patterns = new[] { "*.stl", "*.obj", "*.3mf" } },
                new FilePickerFileType("STL") { Patterns = new[] { "*.stl" } },
                new FilePickerFileType("OBJ") { Patterns = new[] { "*.obj" } },
                new FilePickerFileType("3MF") { Patterns = new[] { "*.3mf" } },
                new FilePickerFileType("All files") { Patterns = new[] { "*" } },
            },
        });
        foreach (var f in files)
        {
            string? path = f.TryGetLocalPath();
            if (path == null) continue;
            if (!LoadModel(path)) await AppDialogs.Info(this, "Import Model", LastError);
        }
    }

    private void OnObjectPicked(int index)
    {
        if (index < 0 || index >= _session.Objects.Count)
        {
            _selected = -1;
            _viewport.SetSelected(-1);
            _updatingLists = true;
            _modelsList.SelectedIndex = -1;
            _updatingLists = false;
            UpdateTransformPanel();
            return;
        }
        _selected = index;
        _viewport.SetSelected(index);
        _updatingLists = true;
        _modelsList.SelectedIndex = index;
        _updatingLists = false;
        UpdateTransformPanel();
    }

    private void OnModelRowChanged()
    {
        if (_updatingLists) return;
        int row = _modelsList.SelectedIndex;
        _selected = row >= 0 && row < _session.Objects.Count ? row : -1;
        _viewport.SetSelected(_selected);
        UpdateTransformPanel();
    }

    private void OnObjectMovedByDrag()
    {
        UpdateTransformPanel();
        InvalidateSlice();
        UpdateModelInfo();
    }

    private void OnTransformEdited()
    {
        if (_updatingPanel || _selected < 0 || _selected >= _session.Objects.Count) return;
        PushUndo();
        SceneObject o = _session.Objects[_selected];
        o.Position = new Vec3((double)(_pos[0].Value ?? 0m), (double)(_pos[1].Value ?? 0m), (double)(_pos[2].Value ?? 0m));
        o.Rotation = new Vec3((double)(_rot[0].Value ?? 0m), (double)(_rot[1].Value ?? 0m), (double)(_rot[2].Value ?? 0m));
        Vec3 oldScale = o.Scale;
        var ns = new Vec3(
            (double)(_scale[0].Value ?? 100m) / 100.0,
            (double)(_scale[1].Value ?? 100m) / 100.0,
            (double)(_scale[2].Value ?? 100m) / 100.0);
        if (_uniform.IsChecked == true && _lastScaleEdited >= 0 && oldScale[_lastScaleEdited] > 1e-9)
        {
            double factor = ns[_lastScaleEdited] / oldScale[_lastScaleEdited];
            ns = new Vec3(oldScale.X * factor, oldScale.Y * factor, oldScale.Z * factor);
            ns[_lastScaleEdited] = (double)(_scale[_lastScaleEdited].Value ?? 100m) / 100.0;
        }
        o.Scale = ns;
        _updatingPanel = true;
        for (int k = 0; k < 3; ++k) _scale[k].Value = (decimal)(ns[k] * 100.0);
        _updatingPanel = false;
        InvalidateSlice();
        UpdateModelInfo();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }

    private void OnPlaceOnBed()
    {
        PushUndo();
        if (_selected >= 0 && _selected < _session.Objects.Count)
        {
            _session.Objects[_selected].PlaceOnBed();
        }
        else
        {
            foreach (var o in _session.Objects) o.PlaceOnBed();
        }
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
        Status("Placed on bed.");
    }

    private void OnCenterOnBed()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) return;
        PushUndo();
        _session.Objects[_selected].CenterOnBed();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }

    private void OnCenterArrange()
    {
        var vis = new List<SceneObject>();
        foreach (var o in _session.Objects)
            if (o.Visible && o.PlateIndex == _session.ActivePlate) vis.Add(o);
        if (vis.Count == 0) return;
        PushUndo();
        foreach (var o in vis) o.PlaceOnBed();
        if (vis.Count == 1)
        {
            vis[0].CenterOnBed();
            Status("Centred the model on the bed.");
        }
        else
        {
            // Real nesting: rotation (0/90/180/270) and shelf packing (see Arranger).
            List<Arranger.Placement> placed = _session.ArrangeObjects(5.0);
            Status("Nested " + Arranger.Describe(placed, _session.ActiveProcessObj.Settings.bedSizeX, _session.ActiveProcessObj.Settings.bedSizeY) + ".");
        }
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }
}
