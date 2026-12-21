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

    // ---------------------------------------------------------------------------------------
    // Slicing and preview
    // ---------------------------------------------------------------------------------------

    /// <summary>Scriptable: slices all visible models with the active settings.</summary>
    public bool SliceNow()
    {
        LastError = "";
        if (!_session.SliceAll())
        {
            LastError = _session.LastError;
            return false;
        }
        return true;
    }

    public string LastSlicingSummary() => _session.SlicingSummary();

    private void StopPlay()
    {
        _playTimer.Stop();
        _updatingPlay = true;
        _playBtn.IsChecked = false;
        _updatingPlay = false;
        _playBtn.Content = "Play";
        if (_session.HasResult) _viewport.SetCurrentLayer(_currentLayer, _moveLimit);
    }

    private void SetSliderSilently(int value)
    {
        _updatingSlider = true;
        try { _layerSlider.Value = value; } finally { _updatingSlider = false; }
    }

    private bool EnterPreviewMode(bool sliceFirst)
    {
        StopPlay();
        if (sliceFirst || !_session.HasResult)
        {
            if (!SliceNow()) return false;
        }
        if (_session.Result == null || _session.Result.Layers.Count == 0) return false;
        _previewMode = true;
        _viewport.SetMode(ViewMode.Preview);
        _previewPanel.IsVisible = true;
        int maxLayer = Math.Max(0, _session.Result.Layers.Count - 1);
        _currentLayer = maxLayer;
        _moveLimit = -1;
        _updatingSlider = true;
        try
        {
            _layerSlider.Maximum = maxLayer;
            _layerSlider.Value = _currentLayer;
        }
        finally { _updatingSlider = false; }
        _viewport.SetPreview(_session.Result, _session.ActiveProcessObj.Settings);
        _viewport.SetCurrentLayer(_currentLayer, _moveLimit);
        _updatingTools = true;
        _actPreview.IsChecked = true;
        _updatingTools = false;
        UpdatePreviewLabels();
        UpdateTitle();
        return true;
    }

    private void ExitPreviewMode()
    {
        StopPlay();
        _previewMode = false;
        _viewport.SetMode(ViewMode.Prepare);
        _previewPanel.IsVisible = false;
        _updatingTools = true;
        _actPreview.IsChecked = false;
        _updatingTools = false;
        UpdateTitle();
    }

    private async void OnPreviewToggled(bool preview)
    {
        if (preview)
        {
            if (!EnterPreviewMode(true))
            {
                _updatingTools = true;
                _actPreview.IsChecked = false;
                _updatingTools = false;
                await AppDialogs.Info(this, "SlicerStudio", string.IsNullOrEmpty(LastError) ? _session.LastError : LastError);
            }
        }
        else
        {
            ExitPreviewMode();
            Status("Prepare mode.");
        }
    }

    private void TogglePreview()
    {
        _actPreview.IsChecked = _actPreview.IsChecked != true;
    }

    private async Task OnSliceAsync()
    {
        StopPlay();
        UpdateTitle();
        if (!SliceNow())
        {
            await AppDialogs.Info(this, "SlicerStudio", LastError);
            return;
        }
        if (!_previewMode)
        {
            if (!EnterPreviewMode(false))
            {
                await AppDialogs.Info(this, "SlicerStudio", string.IsNullOrEmpty(LastError) ? _session.LastError : LastError);
                return;
            }
        }
        else
        {
            _viewport.SetPreview(_session.Result, _session.ActiveProcessObj.Settings);
            ShowPreviewAtLayer(_session.LayerCount - 1);
        }
        SliceResult res = _session.Result!;
        Status(string.Format(CultureInfo.InvariantCulture, "Slicing done: {0} layers, {1} moves, about {2}, {3} of filament.",
            res.Stats.Layers, res.Stats.Moves, Slicer.FormatDuration(res.Stats.TimeSeconds), Slicer.FormatFilament(res.Stats.FilamentMm)));
        if (res.Warnings.Count > 0)
            await AppDialogs.Info(this, "Slicing Notes", string.Join("\n", res.Warnings));
    }

    /// <summary>Scriptable: switches to preview (slicing when needed) and shows the given layer.</summary>
    public void ShowPreviewAtLayer(int layer)
    {
        if (!_previewMode)
        {
            if (!_session.HasResult && !_session.SliceAll()) return;
            if (!EnterPreviewMode(false)) return;
        }
        if (_session.Result == null || _session.Result.Layers.Count == 0) return;
        int maxLayer = Math.Max(0, _session.Result.Layers.Count - 1);
        layer = Math.Max(0, Math.Min(layer, maxLayer));
        SetSliderSilently(layer);
        OnLayerSlider(layer);
    }

    private void UpdatePreviewLabels()
    {
        if (_session.Result == null || _session.Result.Layers.Count == 0) return;
        SliceResult res = _session.Result;
        int n = res.Layers.Count;
        if (_currentLayer >= 0 && _currentLayer < n)
        {
            _layerLabel.Text = string.Format(CultureInfo.InvariantCulture, "Layer {0} / {1}   Z {2:0.00} mm", _currentLayer + 1, n, res.Layers[_currentLayer].Z);
        }
        _statsLabel.Text = string.Format(CultureInfo.InvariantCulture, "Time {0}   Filament {1} ({2:0.0} g)   Layers {3}   Moves {4}",
            Slicer.FormatDuration(res.Stats.TimeSeconds), Slicer.FormatFilament(res.Stats.FilamentMm), res.Stats.FilamentGrams, n, res.Stats.Moves);
    }

    private void OnLayerSlider(int value)
    {
        if (!_previewMode || _session.Result == null || _session.Result.Layers.Count == 0) return;
        StopPlay();
        _currentLayer = Math.Max(0, Math.Min(value, _session.Result.Layers.Count - 1));
        _moveLimit = -1;
        _viewport.SetCurrentLayer(_currentLayer, _moveLimit);
        UpdatePreviewLabels();
    }

    private void OnPlayToggled(bool play)
    {
        if (play)
        {
            if (_session.Result == null || _session.Result.Layers.Count == 0 || _session.Result.Moves.Count == 0)
            {
                _updatingPlay = true;
                _playBtn.IsChecked = false;
                _updatingPlay = false;
                return;
            }
            int layers = _session.Result.Layers.Count;
            // Restart from the beginning when the preview is at the end.
            if (_currentLayer >= layers - 1 && (_moveLimit < 0 || _currentLayer == 0))
            {
                _currentLayer = 0;
                _moveLimit = 0;
                SetSliderSilently(0);
                _viewport.SetCurrentLayer(0, 0);
                UpdatePreviewLabels();
            }
            if (_moveLimit < 0) _moveLimit = 0; // start from the beginning of the current layer
            _playBtn.Content = "Pause";
            _playTimer.Start();
        }
        else
        {
            _playTimer.Stop();
            _playBtn.Content = "Play";
        }
    }

    private void OnPlayTick()
    {
        if (_session.Result == null || _session.Result.Layers.Count == 0 || _session.Result.Moves.Count == 0)
        {
            _playTimer.Stop();
            return;
        }
        var moves = _session.Result.Moves;
        int layers = _session.Result.Layers.Count;
        int FirstIndexOfLayer(int layer)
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
        if (_moveLimit < 0) _moveLimit = 0;
        _moveLimit += _movesPerTick;
        int start = FirstIndexOfLayer(_currentLayer);
        int end = _currentLayer + 1 < layers ? FirstIndexOfLayer(_currentLayer + 1) : moves.Count;
        if (start + _moveLimit >= end)
        {
            if (_currentLayer + 1 < layers)
            {
                ++_currentLayer;
                _moveLimit = 0;
                SetSliderSilently(_currentLayer);
            }
            else
            {
                _moveLimit = end - start;
                _playTimer.Stop();
                _updatingPlay = true;
                _playBtn.IsChecked = false;
                _updatingPlay = false;
                _playBtn.Content = "Play";
            }
        }
        _viewport.SetCurrentLayer(_currentLayer, _moveLimit);
        UpdatePreviewLabels();
    }

    private void OnSpeedChanged(int value)
    {
        _movesPerTick = Math.Max(1, value);
        _speedLabel.Text = $"{_movesPerTick} moves/tick";
    }

    // ---------------------------------------------------------------------------------------
    // Export and project files
    // ---------------------------------------------------------------------------------------

    public bool ExportGcode(string path)
    {
        if (!_session.HasResult && !_session.SliceAll())
        {
            LastError = _session.LastError;
            return false;
        }
        if (!_session.ExportGcode(path))
        {
            LastError = _session.LastError;
            return false;
        }
        return true;
    }

    private async Task OnExportGcodeAsync()
    {
        if (_session.Objects.Count == 0)
        {
            await AppDialogs.Info(this, "Export G-code", "Import a model first.");
            return;
        }
        string suggested = (_session.Objects.Count > 0 ? _session.Objects[0].Name : "model") + ".gcode";
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Export G-code",
            SuggestedFileName = suggested,
            DefaultExtension = "gcode",
            FileTypeChoices = new[]
            {
                new FilePickerFileType("G-code") { Patterns = new[] { "*.gcode" } },
                new FilePickerFileType("All files") { Patterns = new[] { "*" } },
            },
        });
        string? path = file?.TryGetLocalPath();
        if (path == null) return;
        if (!ExportGcode(path))
        {
            await AppDialogs.Info(this, "Export G-code", string.IsNullOrEmpty(LastError) ? "Export failed." : LastError);
            return;
        }
        Status("Saved G-code to " + path);
        await AppDialogs.Info(this, "Export G-code", $"G-code saved to:\n{path}\n\n{LastSlicingSummary()}");
    }

    public bool SaveProject(string path)
    {
        if (!_session.SaveProject(path))
        {
            LastError = _session.LastError;
            return false;
        }
        UpdateTitle();
        return true;
    }

    public bool OpenProject(string path)
    {
        if (!_session.OpenProject(path))
        {
            LastError = _session.LastError;
            return false;
        }
        if (_previewMode) ExitPreviewMode();
        _selected = _session.Objects.Count > 0 ? 0 : -1;
        _viewport.SetSelected(_selected);
        _viewport.SetObjects(_session.Objects);
        _viewport.ClearPreview();
        _viewport.ClearMeasure();
        _undoStack.Clear();
        _redoStack.Clear();
        RefreshProcessesList();
        RefreshModelsList();
        RefreshPlateLabel();
        ApplyBedFromActiveProcess();
        UpdateTransformPanel();
        _viewport.ResetView();
        _viewport.InvalidateVisual();
        UpdateTitle();
        Status(string.IsNullOrEmpty(_session.LastError) ? "Project loaded: " + Path.GetFileName(path) : "Project loaded, but some models could not be loaded: " + _session.LastError);
        return true;
    }

    private void OnNewProject()
    {
        if (_previewMode) ExitPreviewMode();
        _session.NewProject();
        _selected = -1;
        _viewport.SetSelected(-1);
        _viewport.SetObjects(_session.Objects);
        _viewport.ClearPreview();
        _viewport.ClearMeasure();
        _undoStack.Clear();
        _redoStack.Clear();
        RefreshProcessesList();
        RefreshModelsList();
        RefreshPlateLabel();
        ApplyBedFromActiveProcess();
        UpdateTransformPanel();
        _viewport.ResetView();
        _viewport.InvalidateVisual();
        UpdateTitle();
        Status("New project. Import an STL, OBJ or 3MF model to start.");
    }

    private async Task OnOpenProjectAsync()
    {
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Open Project",
            AllowMultiple = false,
            FileTypeFilter = new[]
            {
                new FilePickerFileType("SlicerStudio Project") { Patterns = new[] { "*.slicerstudio", "*.json" } },
                new FilePickerFileType("All files") { Patterns = new[] { "*" } },
            },
        });
        string? path = files.Count > 0 ? files[0].TryGetLocalPath() : null;
        if (path == null) return;
        if (!OpenProject(path)) await AppDialogs.Info(this, "Open Project", LastError);
    }

    private async Task OnSaveProjectAsync()
    {
        if (string.IsNullOrEmpty(_session.ProjectPath))
        {
            await OnSaveProjectAsAsync();
            return;
        }
        if (!SaveProject(_session.ProjectPath)) await AppDialogs.Info(this, "Save Project", LastError);
        else Status("Project saved to " + _session.ProjectPath);
    }

    private async Task OnSaveProjectAsAsync()
    {
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Save Project",
            SuggestedFileName = "Untitled.slicerstudio",
            DefaultExtension = "slicerstudio",
            FileTypeChoices = new[]
            {
                new FilePickerFileType("SlicerStudio Project") { Patterns = new[] { "*.slicerstudio" } },
                new FilePickerFileType("All files") { Patterns = new[] { "*" } },
            },
        });
        string? path = file?.TryGetLocalPath();
        if (path == null) return;
        if (!path.Contains('.')) path += ".slicerstudio";
        if (!SaveProject(path))
        {
            await AppDialogs.Info(this, "Save Project", LastError);
            return;
        }
        Status("Project saved to " + path);
    }

    // ---------------------------------------------------------------------------------------
    // Scriptable helpers
    // ---------------------------------------------------------------------------------------

    public void ApplyProcessSettings(Settings s)
    {
        _session.ActiveProcessObj.Settings = s.Clone();
        ApplyBedFromActiveProcess();
        InvalidateSlice();
    }

    /// <summary>0 = none, 1 = grid, 2 = tree organic, 3 = snug, 4 = tree slim.</summary>
    public void SetSupportsMode(int mode)
    {
        Settings s = _session.ActiveProcessObj.Settings;
        if (mode <= 0)
        {
            s.supportEnabled = 0.0;
        }
        else
        {
            s.supportEnabled = 1.0;
            s.supportType = mode switch { 1 => 0.0, 2 => 2.0, 3 => 1.0, 4 => 3.0, _ => 0.0 };
        }
        InvalidateSlice();
    }

    public void SetZContourEnabled(bool on)
    {
        _session.ActiveProcessObj.Settings.zContourEnabled = on ? 1.0 : 0.0;
        InvalidateSlice();
    }

    public void SetBedSize(double x, double y, double z)
    {
        Settings s = _session.ActiveProcessObj.Settings;
        s.bedSizeX = x;
        s.bedSizeY = y;
        s.bedSizeZ = z;
        ApplyBedFromActiveProcess();
        InvalidateSlice();
    }

    // ---------------------------------------------------------------------------------------
    // Undo / redo, plates, heatmap, paint, modifiers, repair, profiles, layout view
    // ---------------------------------------------------------------------------------------

    /// <summary>Stores a snapshot of the session before a change (undo point).</summary>
    private void PushUndo()
    {
        _undoStack.Add(_session.Snapshot());
        if (_undoStack.Count > 60) _undoStack.RemoveAt(0);
        _redoStack.Clear();
    }

    /// <summary>Scriptable: marks an undo point before a change made through the API.</summary>
    public void MarkUndoPoint() => PushUndo();

    public bool Undo()
    {
        if (_undoStack.Count == 0)
        {
            Status("Nothing to undo.");
            return false;
        }
        _redoStack.Add(_session.Snapshot());
        SessionSnapshot s = _undoStack[^1];
        _undoStack.RemoveAt(_undoStack.Count - 1);
        RestoreSnapshot(s);
        Status("Undo.");
        return true;
    }

    public bool Redo()
    {
        if (_redoStack.Count == 0)
        {
            Status("Nothing to redo.");
            return false;
        }
        _undoStack.Add(_session.Snapshot());
        SessionSnapshot s = _redoStack[^1];
        _redoStack.RemoveAt(_redoStack.Count - 1);
        RestoreSnapshot(s);
        Status("Redo.");
        return true;
    }

    private void RestoreSnapshot(SessionSnapshot s)
    {
        if (_previewMode) ExitPreviewMode();
        _session.Restore(s);
        if (_session.Objects.Count == 0) _selected = -1;
        else if (_selected < 0 || _selected >= _session.Objects.Count) _selected = _session.Objects.Count - 1;
        _viewport.SetSelected(_selected);
        _viewport.SetObjects(_session.Objects);
        _viewport.ClearPreview();
        _viewport.ClearMeasure();
        RefreshProcessesList();
        RefreshModelsList();
        RefreshPlateLabel();
        ApplyBedFromActiveProcess();
        UpdateTransformPanel();
        _viewport.InvalidateVisual();
        UpdateTitle();
    }

    private void RefreshPlateLabel()
    {
        if (_plateLabel != null) _plateLabel.Text = $"Plate {_session.ActivePlate + 1}/{_session.PlateCount}";
    }

    private void OnPrevPlate()
    {
        if (_session.ActivePlate <= 0) return;
        _session.SetActivePlate(_session.ActivePlate - 1);
        AfterPlateChange($"Active plate: {_session.ActivePlate + 1} of {_session.PlateCount}.");
    }

    private void OnNextPlate()
    {
        if (_session.ActivePlate >= _session.PlateCount - 1) return;
        _session.SetActivePlate(_session.ActivePlate + 1);
        AfterPlateChange($"Active plate: {_session.ActivePlate + 1} of {_session.PlateCount}.");
    }

    private void OnAddPlate()
    {
        PushUndo();
        int p = _session.AddPlate();
        _session.SetActivePlate(p);
        _session.Modified = true;
        AfterPlateChange($"Plate {p + 1} added and selected. Models loaded now go to this plate. Move models with 'Move to Next Plate' in the Models menu.");
    }

    private void OnRemovePlate()
    {
        if (_session.PlateCount <= 1) { Status("There is only one plate."); return; }
        PushUndo();
        _session.RemoveLastPlate();
        AfterPlateChange("Last plate removed. Its models moved to the previous plate.");
    }

    private void OnMoveToNextPlate()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) { Status("Select a model first."); return; }
        int target = (_session.Objects[_selected].PlateIndex + 1) % _session.PlateCount;
        if (_session.PlateCount <= 1) { Status("Add a plate first (Tools > Add Plate, or the + button in the Models panel)."); return; }
        PushUndo();
        _session.MoveObjectToPlate(_session.Objects[_selected], target);
        _session.Modified = true;
        _selected = -1;
        _viewport.SetSelected(-1);
        RefreshModelsList();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        UpdateTitle();
        Status($"Model moved to plate {target + 1}.");
    }

    private void AfterPlateChange(string message)
    {
        if (_previewMode) ExitPreviewMode();
        PushUndoNot();
        _selected = -1;
        _viewport.SetSelected(-1);
        _viewport.ClearPreview();
        RefreshModelsList();
        RefreshPlateLabel();
        UpdateTransformPanel();
        _viewport.SetObjects(_session.Objects);
        _viewport.InvalidateVisual();
        UpdateTitle();
        Status(message);
    }

    // The plate actions push their own undo point. This helper only clears the redo stack.
    private void PushUndoNot() { _redoStack.Clear(); }

    /// <summary>Turns the overhang heatmap in Prepare mode on or off.</summary>
    public void SetOverhangHeatmap(bool on)
    {
        _overhangHeat = on;
        _viewport.SetOverhangHeat(on, _session.ActiveProcessObj.Settings.supportThresholdAngle);
        Status(on ? "Overhang heatmap on: orange/red faces need support (flatter faces are redder)." : "Overhang heatmap off.");
    }

    private void OnPaintChanged()
    {
        _session.Modified = true;
        InvalidateSlice();
        UpdateTitle();
    }

    private void OnPaintSupport(bool blocker)
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) { Status("Select a model first."); return; }
        _viewport.PaintBlocker = blocker;
        SetTool(ViewTool.PaintSupport);
        Status(blocker
            ? "Paint support blocker: click or drag on the model. The supports under the stroke are removed. Press Esc or Select to stop."
            : "Paint support enforcer: click or drag on the model. An extra support column is added under the stroke. Press Esc or Select to stop.");
    }

    private void OnPaintSeam()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) { Status("Select a model first."); return; }
        SetTool(ViewTool.PaintSeam);
        Status("Paint seam: click the model where the outer wall seam should go. Press Esc or Select to stop.");
    }

    private void OnClearPaint()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) { Status("Select a model first."); return; }
        SceneObject o = _session.Objects[_selected];
        if (o.SupportPaints.Count == 0 && o.SeamPaints.Count == 0) { Status("The selected model has no paint strokes."); return; }
        PushUndo();
        o.SupportPaints.Clear();
        o.SeamPaints.Clear();
        _session.Modified = true;
        InvalidateSlice();
        UpdateTitle();
        Status("Support and seam paint cleared on " + o.Name + ".");
    }

    private void OnRepairMesh()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) { Status("Select a model first."); return; }
        PushUndo();
        SceneObject o = _session.Objects[_selected];
        string summary = _session.RepairObject(o);
        RefreshModelsList();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        UpdateTitle();
        Status($"Mesh repair for {o.Name}: {summary}.");
    }

    private async Task OnAddModifierAsync(ModifierKind kind)
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) { Status("Select a model first."); return; }
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = kind == ModifierKind.Settings ? "Add Settings Modifier Mesh" : (kind == ModifierKind.SupportBlocker ? "Add Support Blocker Mesh" : "Add Support Enforcer Mesh"),
            AllowMultiple = false,
            FileTypeFilter = new[]
            {
                new FilePickerFileType("3D Models") { Patterns = new[] { "*.stl", "*.obj", "*.3mf" } },
                new FilePickerFileType("All files") { Patterns = new[] { "*" } },
            },
        });
        string? path = files.Count > 0 ? files[0].TryGetLocalPath() : null;
        if (path == null) return;
        SceneObject o = _session.Objects[_selected];
        PushUndo();
        ModifierVolume? mv = _session.AddModifier(o, path, kind);
        if (mv == null)
        {
            await AppDialogs.Info(this, "Modifier", _session.LastError);
            return;
        }
        if (kind == ModifierKind.Settings)
        {
            mv.Overrides["infillDensity"] = 100.0;
            var dlg = new OverrideEditorWindow($"Settings Modifier - {mv.Name}",
                "Settings checked here apply only to the part of the model inside this modifier volume.",
                _session.ProcessFor(o).Settings, mv.Overrides);
            if (await dlg.ShowDialog<bool>(this)) mv.Overrides = dlg.Delta;
        }
        RefreshModelsList();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        UpdateTitle();
        Status(kind == ModifierKind.Settings
            ? $"Settings modifier '{mv.Name}' added to {o.Name}."
            : (kind == ModifierKind.SupportBlocker ? $"Support blocker volume '{mv.Name}' added to {o.Name}." : $"Support enforcer volume '{mv.Name}' added to {o.Name}."));
    }

    private void OnRemoveModifiers()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) return;
        SceneObject o = _session.Objects[_selected];
        if (o.Modifiers.Count == 0) { Status("The selected model has no modifiers."); return; }
        PushUndo();
        o.Modifiers.Clear();
        _session.Modified = true;
        RefreshModelsList();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        Status("Modifiers removed from " + o.Name + ".");
    }

    private async Task OnPrinterProfileAsync()
    {
        Settings s = _session.ActiveProcessObj.Settings;
        PrinterProfile cur = PrinterProfile.FromSettings(s, ProfileStore.DefaultProfile().Name, "Duet 3 6HC (SBC mode)", "PLA");
        var dlg = new PrinterProfileWindow(cur);
        if (!await dlg.ShowDialog<bool>(this)) return;
        PushUndo();
        _session.ApplyPrinterProfile(dlg.Profile);
        RefreshModelsList();
        ApplyBedFromActiveProcess();
        UpdateTransformPanel();
        _viewport.InvalidateVisual();
        UpdateTitle();
        Status(string.Format(CultureInfo.InvariantCulture, "Printer '{0}' applied: bed {1:0} x {2:0} x {3:0} mm, nozzle {4:0.00} mm, {5} G-code, {6}.",
            dlg.Profile.Name, dlg.Profile.BedX, dlg.Profile.BedY, dlg.Profile.BedZ, dlg.Profile.Nozzle, GCodeWriter.FlavorNames[dlg.Profile.Flavor], dlg.Profile.FilamentName));
    }

    private void ShowLayoutCompare()
    {
        var w = new LayoutCompareWindow();
        w.Show(this);
    }

    private async Task OnAboutAsync()
    {
        await AppDialogs.Info(this, "About SlicerStudio",
            $"SlicerStudio {Slicer.Version}\n\n" +
            "A desktop 3D printing slicer for Windows 11 (64-bit), with a Simplify3D-style layout: " +
            "model viewport, model list, process list, per-object settings, variable settings by Z range, " +
            "toolpath preview by feature and layer, measurement, cut, scale, rotate, mirror and place on bed.\n\n" +
            "Extra features: Z-axis contouring (variable layer height along Z) and tree supports (growing, merging branches).\n\n" +
            "Written in C# (.NET 10) with the Avalonia UI framework and Clipper2 (Boost Software License 1.0).\n\n" +
            "License: GNU AGPL-3.0-or-later.\n\n" +
            "SlicerStudio is an independent project. It is not affiliated with or endorsed by Simplify3D, " +
            "Prusa Research (PrusaSlicer) or the OrcaSlicer project. No code or assets from Simplify3D are used.");
    }

    protected override void OnKeyDown(KeyEventArgs e)
    {
        base.OnKeyDown(e);
        if (e.Handled) return;
        bool ctrl = e.KeyModifiers.HasFlag(KeyModifiers.Control);
        bool shift = e.KeyModifiers.HasFlag(KeyModifiers.Shift);
        if (ctrl && e.Key == Key.Z && shift) { Redo(); e.Handled = true; }
        else if (ctrl && e.Key == Key.Z) { Undo(); e.Handled = true; }
        else if (ctrl && e.Key == Key.Y) { Redo(); e.Handled = true; }
        else if (ctrl && e.Key == Key.I) { _ = OnImportModelAsync(); e.Handled = true; }
        else if (ctrl && e.Key == Key.N) { OnNewProject(); e.Handled = true; }
        else if (ctrl && e.Key == Key.O) { _ = OnOpenProjectAsync(); e.Handled = true; }
        else if (ctrl && shift && e.Key == Key.S) { _ = OnSaveProjectAsAsync(); e.Handled = true; }
        else if (ctrl && e.Key == Key.S) { _ = OnSaveProjectAsync(); e.Handled = true; }
        else if (ctrl && e.Key == Key.E) { _ = OnExportGcodeAsync(); e.Handled = true; }
        else if (ctrl && e.Key == Key.T) { OnPlaceOnBed(); e.Handled = true; }
        else if (ctrl && e.Key == Key.R) { OnCenterArrange(); e.Handled = true; }
        else if (ctrl && e.Key == Key.K) { _ = OnCutAsync(); e.Handled = true; }
        else if (ctrl && e.Key == Key.M) { OnMeasure(); e.Handled = true; }
        else if (ctrl && shift && e.Key == Key.P) { _ = OnEditProcessAsync(); e.Handled = true; }
        else if (ctrl && e.Key == Key.P) { _ = OnEditObjectOverridesAsync(); e.Handled = true; }
        else if (ctrl && e.Key == Key.D) { OnDuplicateObject(); e.Handled = true; }
        else if (e.Key == Key.F5) { TogglePreview(); e.Handled = true; }
        else if (e.Key == Key.F6) { _ = OnSliceAsync(); e.Handled = true; }
        else if (e.Key == Key.Home) { _viewport.ResetView(); e.Handled = true; }
        else if (e.Key == Key.Delete) { OnDeleteObject(); e.Handled = true; }
    }
}
