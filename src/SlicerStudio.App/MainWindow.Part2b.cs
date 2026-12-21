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

    private bool EnterPreviewMode()
    {
        StopPlay();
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
        if (!preview)
        {
            ExitPreviewMode();
            Status("Prepare mode.");
            return;
        }
        var (ran, ok) = await SliceWithBusyAsync();
        if (!ran)
        {
            SyncPreviewToggle();
            return;
        }
        if (!ok || !EnterPreviewMode())
        {
            SyncPreviewToggle();
            await AppDialogs.Info(this, "SlicerStudio", string.IsNullOrEmpty(LastError) ? _session.LastError : LastError);
        }
    }

    /// <summary>Sets the busy state and blocks edits (menus, panels, viewport, preview controls).</summary>
    private bool BeginBusy()
    {
        if (_busy) return false;
        _busy = true;
        foreach (Control c in _busyControls) c.IsEnabled = false;
        UpdateTitle();
        return true;
    }

    /// <summary>Clears the busy state and enables the controls again.</summary>
    private void EndBusy()
    {
        if (!_busy) return;
        _busy = false;
        foreach (Control c in _busyControls) c.IsEnabled = true;
        UpdateTitle();
    }

    private void SyncPreviewToggle()
    {
        _updatingTools = true;
        _actPreview.IsChecked = _previewMode;
        _updatingTools = false;
    }

    private void TogglePreview()
    {
        _actPreview.IsChecked = _actPreview.IsChecked != true;
    }

    /// <summary>
    /// Runs the slice on a dedicated worker thread pinned to a usable CPU core (core 0 stays with
    /// Windows). The window stays responsive while the slice runs.
    /// </summary>
    private Task<bool> SliceOnWorkerAsync() => Task.Factory.StartNew(() =>
    {
        CpuAffinity.PinCurrentThread(0);
        return SliceNow();
    }, CancellationToken.None, TaskCreationOptions.LongRunning, TaskScheduler.Default);

    /// <summary>
    /// Runs one slice on the worker thread with the busy state set. Returns (Ran, Ok).
    /// Ran is false when another slice is already running.
    /// </summary>
    private async Task<(bool Ran, bool Ok)> SliceWithBusyAsync()
    {
        if (!BeginBusy()) return (false, false);
        try
        {
            StopPlay();
            Status("Slicing... " + CpuAffinity.Summary);
            return (true, await SliceOnWorkerAsync());
        }
        finally { EndBusy(); }
    }

    private async Task OnSliceAsync()
    {
        var (ran, ok) = await SliceWithBusyAsync();
        if (!ran)
        {
            Status("A slice is already running. Wait for it to finish.");
            return;
        }
        if (!ok)
        {
            await AppDialogs.Info(this, "SlicerStudio", LastError);
            return;
        }
        if (!_previewMode)
        {
            if (!EnterPreviewMode())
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
            if (!_session.HasResult && !SliceNow()) return;
            if (!EnterPreviewMode()) return;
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
        if (!_session.HasResult)
        {
            var (ran, ok) = await SliceWithBusyAsync();
            if (!ran)
            {
                await AppDialogs.Info(this, "Export G-code", "A slice is already running. Wait for it to finish.");
                return;
            }
            if (!ok)
            {
                await AppDialogs.Info(this, "Export G-code", string.IsNullOrEmpty(LastError) ? "Export failed." : LastError);
                return;
            }
        }
        if (!ExportGcode(path))
        {
            await AppDialogs.Info(this, "Export G-code", string.IsNullOrEmpty(LastError) ? "Export failed." : LastError);
            return;
        }
        Status("Saved G-code to " + path);
        string note = string.IsNullOrEmpty(_session.LastError) ? "" : "\n\nNote: " + _session.LastError;
        await AppDialogs.Info(this, "Export G-code", $"G-code saved to:\n{path}\n\n{LastSlicingSummary()}{note}");
    }

    /// <summary>Slices when needed and writes the G-code file that is sent to the Duet board.</summary>
    private async Task<(bool Ok, string PathOrError)> PrepareDuetGcodeAsync()
    {
        if (_session.Objects.Count == 0) return (false, "Import a model first.");
        if (!_session.HasResult)
        {
            var (ran, ok) = await SliceWithBusyAsync();
            if (!ran) return (false, "A slice is already running. Wait for it to finish.");
            if (!ok) return (false, string.IsNullOrEmpty(LastError) ? _session.LastError : LastError);
        }
        string dir = Path.Combine(Path.GetTempPath(), "SlicerStudio");
        Directory.CreateDirectory(dir);
        string path = Path.Combine(dir, "SlicerStudio-duet.gcode");
        if (!_session.ExportGcode(path))
            return (false, string.IsNullOrEmpty(_session.LastError) ? "Cannot write the G-code file." : _session.LastError);
        return (true, path);
    }

    private async Task OnDuetAsync()
    {
        var dlg = new DuetWindow(PrepareDuetGcodeAsync);
        await dlg.ShowDialog(this);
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

}
