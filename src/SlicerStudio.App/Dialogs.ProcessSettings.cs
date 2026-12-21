// SlicerStudio - dialogs: process settings, variable settings, per-object overrides,
// Z-axis contour profile, cut plane, message boxes
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using SlicerStudio.Core;

namespace SlicerStudio.App;

public sealed class ProcessSettingsWindow : Window
{
    private readonly Process _process;
    private readonly TextBox _nameBox;
    private readonly SettingsView _settingsView = new();
    private readonly ListBox _rangeList = new();
    private readonly NumericUpDown _quickLayerHeight;
    private readonly NumericUpDown _quickFirstLayerHeight;
    private readonly TextBox _startScript = new();
    private readonly TextBox _layerScript = new();
    private readonly TextBox _retractScript = new();
    private readonly TextBox _toolScript = new();
    private readonly TextBox _processScript = new();
    private readonly TextBox _endScript = new();
    private readonly TextBox _postScript = new();
    private bool _syncingQuick;

    public Process Result()
    {
        Process p = _process.Clone();
        string name = (_nameBox.Text ?? "").Trim();
        if (name.Length > 0) p.Name = name;
        p.Settings = _settingsView.GetSettings();
        p.Scripts.Start = _startScript.Text ?? "";
        p.Scripts.LayerChange = _layerScript.Text ?? "";
        p.Scripts.Retraction = _retractScript.Text ?? "";
        p.Scripts.ToolChange = _toolScript.Text ?? "";
        p.Scripts.ProcessChange = _processScript.Text ?? "";
        p.Scripts.End = _endScript.Text ?? "";
        p.Scripts.PostProcess = _postScript.Text ?? "";
        return p;
    }

    private void SyncQuickFromSettings()
    {
        if (_syncingQuick) return;
        _syncingQuick = true;
        try
        {
            _quickLayerHeight.Value = (decimal)_settingsView.GetValue("layerHeight");
            _quickFirstLayerHeight.Value = (decimal)_settingsView.GetValue("firstLayerHeight");
        }
        finally { _syncingQuick = false; }
    }

    public ProcessSettingsWindow(Process process)
    {
        _process = process.Clone();
        Title = "Process Settings - " + process.Name;
        Width = 920;
        Height = 720;
        MinWidth = 700;
        MinHeight = 480;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        var root = new DockPanel { Margin = new Thickness(14) };

        var nameRow = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(0, 0, 0, 10) };
        nameRow.Children.Add(new TextBlock { Text = "Process name:", VerticalAlignment = VerticalAlignment.Center });
        _nameBox = new TextBox { Text = _process.Name, Width = 230 };
        nameRow.Children.Add(_nameBox);
        nameRow.Children.Add(new TextBlock { Text = "Layer height:", VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(10, 0, 0, 0) });
        _quickLayerHeight = new NumericUpDown
        {
            Minimum = 0.04m, Maximum = 1.0m, Increment = 0.01m, FormatString = "0.00",
            Value = (decimal)_process.Settings.layerHeight, Width = 110, ClipValueToMinMax = true,
        };
        ToolTip.SetTip(_quickLayerHeight, "Layer height in millimetres for the whole print (same as Quality > Layer height).");
        nameRow.Children.Add(_quickLayerHeight);
        nameRow.Children.Add(new TextBlock { Text = "mm  First layer:", VerticalAlignment = VerticalAlignment.Center });
        _quickFirstLayerHeight = new NumericUpDown
        {
            Minimum = 0.04m, Maximum = 1.2m, Increment = 0.01m, FormatString = "0.00",
            Value = (decimal)_process.Settings.firstLayerHeight, Width = 110, ClipValueToMinMax = true,
        };
        ToolTip.SetTip(_quickFirstLayerHeight, "First layer height in millimetres (same as Quality > First layer height).");
        nameRow.Children.Add(_quickFirstLayerHeight);
        nameRow.Children.Add(new TextBlock { Text = "mm", VerticalAlignment = VerticalAlignment.Center });
        DockPanel.SetDock(nameRow, Dock.Top);
        root.Children.Add(nameRow);

        var cancelBtn = new Button { Content = "Cancel", MinWidth = 84, IsCancel = true };
        var okBtn = new Button { Content = "OK", MinWidth = 84, IsDefault = true };
        cancelBtn.Click += (_, _) => Close(false);
        okBtn.Click += (_, _) => Close(true);
        var buttonRow = new StackPanel
        {
            Orientation = Orientation.Horizontal,
            HorizontalAlignment = HorizontalAlignment.Right,
            Spacing = 8,
            Margin = new Thickness(0, 12, 0, 0),
            Children = { cancelBtn, okBtn },
        };
        DockPanel.SetDock(buttonRow, Dock.Bottom);
        root.Children.Add(buttonRow);

        var tabs = new TabControl();
        _settingsView.SetSettings(_process.Settings);
        _settingsView.Changed += SyncQuickFromSettings;
        _quickLayerHeight.ValueChanged += (_, _) =>
        {
            if (_syncingQuick) return;
            _settingsView.SetValue("layerHeight", (double)(_quickLayerHeight.Value ?? 0.2m));
        };
        _quickFirstLayerHeight.ValueChanged += (_, _) =>
        {
            if (_syncingQuick) return;
            _settingsView.SetValue("firstLayerHeight", (double)(_quickFirstLayerHeight.Value ?? 0.25m));
        };
        SyncQuickFromSettings();
        tabs.Items.Add(new TabItem { Header = "Settings", Content = _settingsView });

        // Variable settings (Z-range overrides) tab.
        var varPage = new DockPanel { Margin = new Thickness(10) };
        var hint = Ui.Hint("Variable settings override the process settings inside a Z interval (like Simplify3D variable settings). " +
                           "Use it for a different infill density or layer height in part of a model.");
        DockPanel.SetDock(hint, Dock.Top);
        varPage.Children.Add(hint);
        var addBtn = new Button { Content = "Add Range..." };
        var editBtn = new Button { Content = "Edit Overrides..." };
        var removeBtn = new Button { Content = "Remove" };
        addBtn.Click += async (_, _) => await AddRangeAsync();
        editBtn.Click += async (_, _) => await EditRangeAsync();
        removeBtn.Click += (_, _) => RemoveRange();
        var rangeButtons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(0, 8, 0, 0), Children = { addBtn, editBtn, removeBtn } };
        DockPanel.SetDock(rangeButtons, Dock.Bottom);
        varPage.Children.Add(rangeButtons);
        _rangeList.DoubleTapped += async (_, _) => await EditRangeAsync();
        varPage.Children.Add(_rangeList);
        tabs.Items.Add(new TabItem { Header = "Variable Settings", Content = varPage });

        // Scripts tab (Simplify3D-style): start, layer change, retraction, tool change,
        // process change, end and post-processing. Empty = built-in script.
        var scriptPage = new StackPanel { Margin = new Thickness(12), Spacing = 6 };
        scriptPage.Children.Add(Ui.Hint("Scripts run at fixed points of the print. Leave a box empty to use the built-in script. " +
            "Tokens: {nozzleTemp}, {nozzleTempFirstLayer}, {bedTemp}, {bedTempFirstLayer}, {fanSpeed}, {layerHeight}, {model}, {layer}, {z}. " +
            "Post-processing is an external command that runs after Export G-code; {file} is the saved G-code path (the path is added as the last argument when {file} is not used)."));
        void AddScript(string label, string tip, TextBox box, string text)
        {
            scriptPage.Children.Add(new TextBlock { Text = label, FontWeight = FontWeight.SemiBold, Margin = new Thickness(0, 6, 0, 0) });
            box.Text = text;
            box.AcceptsReturn = true;
            box.TextWrapping = TextWrapping.NoWrap;
            box.MinHeight = 74;
            box.FontFamily = new FontFamily("Consolas, Menlo, monospace");
            ToolTip.SetTip(box, tip);
            scriptPage.Children.Add(box);
        }
        AddScript("Starting script (replaces the built-in start block)", "Runs once at the start of the print. Use M140/M104/G28/M190/M109 and so on.", _startScript, _process.Scripts.Start);
        AddScript("Layer change script", "Runs at every layer change, after the ;LAYER tag and temperatures.", _layerScript, _process.Scripts.LayerChange);
        AddScript("Retraction script", "Runs after every retract move (negative extrusion).", _retractScript, _process.Scripts.Retraction);
        AddScript("Tool change script", "Runs once after the start script for the initial tool selection (single extruder, tool 0).", _toolScript, _process.Scripts.ToolChange);
        AddScript("Process change script", "Runs on the first layer above every Z-range start (Variable Settings).", _processScript, _process.Scripts.ProcessChange);
        AddScript("Ending script (replaces the built-in end block)", "Runs once at the end of the print. Use M104 S0/M140 S0/M107/M84 and so on.", _endScript, _process.Scripts.End);
        AddScript("Post-processing command", "External command that runs after the G-code file is saved. {file} is replaced by the quoted path.", _postScript, _process.Scripts.PostProcess);
        tabs.Items.Add(new TabItem { Header = "Scripts", Content = new ScrollViewer { Content = scriptPage, Padding = new Thickness(0, 8, 0, 0) } });

        root.Children.Add(tabs);
        Content = root;
        RefreshRanges();
    }

    private static string DeltaSummary(SettingsDelta d)
    {
        var parts = new List<string>();
        foreach (var kv in d.Items)
        {
            SettingDef? def = SettingsTable.Find(kv.Key);
            string label = def?.Label ?? kv.Key;
            string val = kv.Value.ToString("0.##", CultureInfo.InvariantCulture);
            if (def != null && !string.IsNullOrEmpty(def.Suffix)) val += " " + def.Suffix;
            parts.Add(label + " = " + val);
        }
        return string.Join(", ", parts);
    }

    private void RefreshRanges()
    {
        var items = new List<string>();
        foreach (var r in _process.ZRanges)
            items.Add($"Z {r.StartZ:0.00} - {r.EndZ:0.00} mm: {DeltaSummary(r.Values)}");
        _rangeList.ItemsSource = items;
    }

    private async Task AddRangeAsync()
    {
        var dlg = new OverrideEditorWindow("Variable Settings Overrides", "Pick the settings to change inside the Z range.", _settingsView.GetSettings(), new SettingsDelta());
        if (!await dlg.ShowDialog<bool>(this)) return;
        SettingsDelta d = dlg.Delta;
        if (d.IsEmpty) return;
        var band = new ZRangeWindow(0.0, 10.0);
        if (!await band.ShowDialog<bool>(this)) return;
        _process.ZRanges.Add(new ZRangeOverride { StartZ = band.StartZ, EndZ = band.EndZ, Values = d });
        RefreshRanges();
        _rangeList.SelectedIndex = _process.ZRanges.Count - 1;
    }

    private async Task EditRangeAsync()
    {
        int row = _rangeList.SelectedIndex;
        if (row < 0 || row >= _process.ZRanges.Count) return;
        ZRangeOverride r = _process.ZRanges[row];
        var dlg = new OverrideEditorWindow("Variable Settings Overrides", "Pick the settings to change inside the Z range.", _settingsView.GetSettings(), r.Values);
        if (!await dlg.ShowDialog<bool>(this)) return;
        SettingsDelta d = dlg.Delta;
        if (d.IsEmpty)
        {
            _process.ZRanges.RemoveAt(row);
            RefreshRanges();
            return;
        }
        var band = new ZRangeWindow(r.StartZ, r.EndZ);
        if (await band.ShowDialog<bool>(this))
        {
            r.StartZ = band.StartZ;
            r.EndZ = band.EndZ;
        }
        r.Values = d;
        RefreshRanges();
    }

    private void RemoveRange()
    {
        int row = _rangeList.SelectedIndex;
        if (row < 0 || row >= _process.ZRanges.Count) return;
        _process.ZRanges.RemoveAt(row);
        RefreshRanges();
    }
}

/// <summary>Small dialog for one row of the manual Z contour profile.</summary>
