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
        if (_busy) { e.Handled = true; return; }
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
