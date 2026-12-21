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

internal static class Ui
{
    public static Button Btn(string text, Action onClick, double minWidth = 84)
    {
        var b = new Button { Content = text, MinWidth = minWidth };
        b.Click += (_, _) => onClick();
        return b;
    }

    public static TextBlock Hint(string text) => new()
    {
        Text = text,
        TextWrapping = TextWrapping.Wrap,
        Foreground = Brushes2.From(AppColors.Text),
        Margin = new Thickness(0, 0, 0, 10),
    };
}

/// <summary>Simple message and question windows.</summary>
public static class AppDialogs
{
    public static async Task Info(Window owner, string title, string text)
    {
        var w = new Window
        {
            Title = title,
            Width = 480,
            SizeToContent = SizeToContent.Height,
            CanResize = false,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
        };
        var ok = new Button { Content = "OK", MinWidth = 84, IsDefault = true, HorizontalAlignment = HorizontalAlignment.Right };
        ok.Click += (_, _) => w.Close();
        w.Content = new StackPanel
        {
            Margin = new Thickness(18),
            Spacing = 14,
            Children =
            {
                new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap },
                ok,
            },
        };
        await w.ShowDialog(owner);
    }

    public static async Task<bool> Confirm(Window owner, string title, string text, string okText = "OK")
    {
        var w = new Window
        {
            Title = title,
            Width = 460,
            SizeToContent = SizeToContent.Height,
            CanResize = false,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
        };
        var ok = new Button { Content = okText, MinWidth = 84, IsDefault = true };
        var cancel = new Button { Content = "Cancel", MinWidth = 84, IsCancel = true };
        ok.Click += (_, _) => w.Close(true);
        cancel.Click += (_, _) => w.Close(false);
        w.Content = new StackPanel
        {
            Margin = new Thickness(18),
            Spacing = 14,
            Children =
            {
                new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap },
                new StackPanel
                {
                    Orientation = Orientation.Horizontal,
                    HorizontalAlignment = HorizontalAlignment.Right,
                    Spacing = 8,
                    Children = { cancel, ok },
                },
            },
        };
        return await w.ShowDialog<bool>(owner);
    }
}

/// <summary>Editor for a settings delta (per-object settings or a Z-range override).</summary>
public sealed class OverrideEditorWindow : Window
{
    private readonly List<(SettingDef Def, CheckBox Check, SettingEditor Editor)> _rows = new();

    public SettingsDelta Delta
    {
        get
        {
            var d = new SettingsDelta();
            foreach (var (def, check, editor) in _rows)
                if (check.IsChecked == true) d[def.Key] = editor.Value;
            return d;
        }
    }

    public OverrideEditorWindow(string title, string hint, Settings baseSettings, SettingsDelta current)
    {
        Title = title;
        Width = 640;
        Height = 700;
        MinWidth = 520;
        MinHeight = 420;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        var root = new DockPanel { Margin = new Thickness(14) };
        if (!string.IsNullOrEmpty(hint))
        {
            var lbl = Ui.Hint(hint);
            DockPanel.SetDock(lbl, Dock.Top);
            root.Children.Add(lbl);
        }

        var clearBtn = new Button { Content = "Clear All", MinWidth = 84 };
        var cancelBtn = new Button { Content = "Cancel", MinWidth = 84, IsCancel = true };
        var okBtn = new Button { Content = "OK", MinWidth = 84, IsDefault = true };
        cancelBtn.Click += (_, _) => Close(false);
        okBtn.Click += (_, _) => Close(true);
        var buttonRow = new Grid { Margin = new Thickness(0, 12, 0, 0), ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto,Auto") };
        Grid.SetColumn(okBtn, 3);
        Grid.SetColumn(cancelBtn, 2);
        cancelBtn.Margin = new Thickness(0, 0, 8, 0);
        buttonRow.Children.Add(clearBtn);
        buttonRow.Children.Add(cancelBtn);
        buttonRow.Children.Add(okBtn);
        DockPanel.SetDock(buttonRow, Dock.Bottom);
        root.Children.Add(buttonRow);

        var panel = new StackPanel { Spacing = 6 };
        var header = new Grid { ColumnDefinitions = new ColumnDefinitions("36,220,*"), Margin = new Thickness(0, 0, 0, 4) };
        header.Children.Add(new TextBlock { Text = "Override", Foreground = Brushes2.From(AppColors.TextDim) });
        var hSetting = new TextBlock { Text = "Setting", Foreground = Brushes2.From(AppColors.TextDim) };
        Grid.SetColumn(hSetting, 1);
        header.Children.Add(hSetting);
        var hValue = new TextBlock { Text = "Value", Foreground = Brushes2.From(AppColors.TextDim) };
        Grid.SetColumn(hValue, 2);
        header.Children.Add(hValue);
        panel.Children.Add(header);

        foreach (string key in SettingsTable.OverrideKeys)
        {
            SettingDef? def = SettingsTable.Find(key);
            if (def == null) continue;
            bool has = current.Contains(key);
            double value = has ? current.Get(key) : baseSettings.Get(def.Key);
            var check = new CheckBox { IsChecked = has, VerticalAlignment = VerticalAlignment.Center, MinWidth = 0 };
            var label = new TextBlock
            {
                Text = def.Label,
                VerticalAlignment = VerticalAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis,
            };
            ToolTip.SetTip(label, def.Tooltip);
            var editor = new SettingEditor(def, value, boolAsCombo: true);
            editor.ValueChanged += () => { check.IsChecked = true; };
            var row = new Grid { ColumnDefinitions = new ColumnDefinitions("36,220,*") };
            Grid.SetColumn(label, 1);
            Grid.SetColumn(editor.Control, 2);
            editor.Control.HorizontalAlignment = HorizontalAlignment.Left;
            row.Children.Add(check);
            row.Children.Add(label);
            row.Children.Add(editor.Control);
            panel.Children.Add(row);
            _rows.Add((def, check, editor));
        }
        clearBtn.Click += (_, _) => { foreach (var r in _rows) r.Check.IsChecked = false; };

        root.Children.Add(new ScrollViewer { Content = panel });
        Content = root;
    }
}

/// <summary>Small dialog for a Z band (start Z, end Z).</summary>
public sealed class ZRangeWindow : Window
{
    private readonly NumericUpDown _start;
    private readonly NumericUpDown _end;

    public double StartZ => (double)(_start.Value ?? 0m);
    public double EndZ => (double)(_end.Value ?? 0m);

    public ZRangeWindow(double startZ, double endZ)
    {
        Title = "Z Range";
        Width = 380;
        SizeToContent = SizeToContent.Height;
        CanResize = false;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        _start = new NumericUpDown { Minimum = 0m, Maximum = 100000m, Increment = 0.5m, FormatString = "0.00", Value = (decimal)startZ, Width = 140 };
        _end = new NumericUpDown { Minimum = 0m, Maximum = 100000m, Increment = 0.5m, FormatString = "0.00", Value = (decimal)endZ, Width = 140 };
        var ok = new Button { Content = "OK", MinWidth = 84, IsDefault = true };
        var cancel = new Button { Content = "Cancel", MinWidth = 84, IsCancel = true };
        ok.Click += (_, _) => Close(true);
        cancel.Click += (_, _) => Close(false);
        Content = new StackPanel
        {
            Margin = new Thickness(18),
            Spacing = 10,
            Children =
            {
                Row("Start Z:", _start, "mm"),
                Row("End Z:", _end, "mm"),
                new TextBlock { Text = "The overrides apply to layers above Start Z and up to End Z.", TextWrapping = TextWrapping.Wrap, Foreground = Brushes2.From(AppColors.TextDim), FontSize = 12 },
                new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Spacing = 8, Children = { cancel, ok } },
            },
        };
    }

    private static Control Row(string label, Control editor, string suffix)
    {
        var g = new Grid { ColumnDefinitions = new ColumnDefinitions("80,*,Auto") };
        g.Children.Add(new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center });
        Grid.SetColumn(editor, 1);
        editor.HorizontalAlignment = HorizontalAlignment.Left;
        g.Children.Add(editor);
        var s = new TextBlock { Text = suffix, VerticalAlignment = VerticalAlignment.Center, Foreground = Brushes2.From(AppColors.TextDim), Margin = new Thickness(6, 0, 0, 0) };
        Grid.SetColumn(s, 2);
        g.Children.Add(s);
        return g;
    }
}

/// <summary>Process settings: name, all settings tabs, and variable settings (Z ranges).</summary>
public sealed class ProcessSettingsWindow : Window
{
    private readonly Process _process;
    private readonly TextBox _nameBox;
    private readonly SettingsView _settingsView = new();
    private readonly ListBox _rangeList = new();

    public Process Result()
    {
        Process p = _process.Clone();
        string name = (_nameBox.Text ?? "").Trim();
        if (name.Length > 0) p.Name = name;
        p.Settings = _settingsView.GetSettings();
        return p;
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
        _nameBox = new TextBox { Text = _process.Name, Width = 380 };
        nameRow.Children.Add(_nameBox);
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
public sealed class ZProfileRowWindow : Window
{
    private readonly NumericUpDown _z;
    private readonly NumericUpDown _h;
    public double Z => (double)(_z.Value ?? 0m);
    public double H => (double)(_h.Value ?? 0.2m);

    public ZProfileRowWindow(double z, double h)
    {
        Title = "Profile Row";
        Width = 360;
        SizeToContent = SizeToContent.Height;
        CanResize = false;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        _z = new NumericUpDown { Minimum = 0m, Maximum = 5000m, Increment = 1m, FormatString = "0.00", Value = (decimal)z, Width = 140 };
        _h = new NumericUpDown { Minimum = 0.03m, Maximum = 1.0m, Increment = 0.01m, FormatString = "0.00", Value = (decimal)h, Width = 140 };
        var ok = new Button { Content = "OK", MinWidth = 84, IsDefault = true };
        var cancel = new Button { Content = "Cancel", MinWidth = 84, IsCancel = true };
        ok.Click += (_, _) => Close(true);
        cancel.Click += (_, _) => Close(false);
        Control Row(string label, Control editor)
        {
            var g = new Grid { ColumnDefinitions = new ColumnDefinitions("130,*") };
            g.Children.Add(new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center });
            Grid.SetColumn(editor, 1);
            editor.HorizontalAlignment = HorizontalAlignment.Left;
            g.Children.Add(editor);
            return g;
        }
        Content = new StackPanel
        {
            Margin = new Thickness(18),
            Spacing = 10,
            Children =
            {
                Row("Z position (mm):", _z),
                Row("Layer height (mm):", _h),
                new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Spacing = 8, Children = { cancel, ok } },
            },
        };
    }
}

/// <summary>Z-axis contouring: enable, mode, limits and the manual layer-height profile along Z.</summary>
public sealed class ZContourWindow : Window
{
    private readonly Settings _base;
    private readonly CheckBox _enable;
    private readonly ComboBox _mode;
    private readonly NumericUpDown _minH;
    private readonly NumericUpDown _maxH;
    private readonly NumericUpDown _detail;
    private readonly ListBox _profileList = new();
    private readonly List<(double Z, double H)> _rows = new();

    public ZContourWindow(Settings settings)
    {
        _base = settings.Clone();
        Title = "Z-Axis Contouring";
        Width = 680;
        Height = 640;
        MinWidth = 520;
        MinHeight = 460;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        var root = new DockPanel { Margin = new Thickness(16) };

        var intro = Ui.Hint("Z-axis contouring changes the layer height along the Z axis. Thin layers are used on sloped and " +
                            "overhanging areas (less visible stair-stepping); thick layers are used on straight walls (faster prints). " +
                            "Automatic mode follows the model geometry. Manual profile mode follows the table below: layer height as a function of Z.");
        DockPanel.SetDock(intro, Dock.Top);
        root.Children.Add(intro);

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

        var form = new StackPanel { Spacing = 8 };
        _enable = new CheckBox { Content = "Enable Z-axis contouring", IsChecked = settings.GetBool("zContourEnabled") };
        form.Children.Add(_enable);
        Control FormRow(string label, Control editor)
        {
            var g = new Grid { ColumnDefinitions = new ColumnDefinitions("230,*") };
            g.Children.Add(new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center });
            Grid.SetColumn(editor, 1);
            editor.HorizontalAlignment = HorizontalAlignment.Left;
            g.Children.Add(editor);
            return g;
        }
        _mode = new ComboBox
        {
            ItemsSource = new[] { "Automatic (follow model geometry)", "Manual profile (table below)" },
            SelectedIndex = settings.zContourMode >= 0.5 ? 1 : 0,
            Width = 300,
        };
        form.Children.Add(FormRow("Mode:", _mode));
        _minH = new NumericUpDown { Minimum = 0.03m, Maximum = 0.6m, Increment = 0.01m, FormatString = "0.00", Value = (decimal)settings.zContourMinHeight, Width = 150 };
        form.Children.Add(FormRow("Minimum layer height (mm):", _minH));
        _maxH = new NumericUpDown { Minimum = 0.05m, Maximum = 0.8m, Increment = 0.01m, FormatString = "0.00", Value = (decimal)settings.zContourMaxHeight, Width = 150 };
        form.Children.Add(FormRow("Maximum layer height (mm):", _maxH));
        _detail = new NumericUpDown { Minimum = 0.1m, Maximum = 3.0m, Increment = 0.05m, FormatString = "0.00", Value = (decimal)settings.zContourDetail, Width = 150 };
        form.Children.Add(FormRow("Detail strength (automatic):", _detail));
        DockPanel.SetDock(form, Dock.Top);
        root.Children.Add(form);

        var profTitle = new TextBlock
        {
            Text = "Manual profile (Z in mm -> layer height in mm). The height is interpolated between rows:",
            TextWrapping = TextWrapping.Wrap,
            Margin = new Thickness(0, 12, 0, 6),
        };
        DockPanel.SetDock(profTitle, Dock.Top);
        root.Children.Add(profTitle);

        var addBtn = new Button { Content = "Add Row" };
        var remBtn = new Button { Content = "Remove Row" };
        var fillBtn = new Button { Content = "Fill Default Profile" };
        addBtn.Click += async (_, _) => await AddRowAsync();
        remBtn.Click += (_, _) =>
        {
            int i = _profileList.SelectedIndex;
            if (i >= 0 && i < _rows.Count)
            {
                _rows.RemoveAt(i);
                RefreshRows();
            }
        };
        fillBtn.Click += (_, _) =>
        {
            _rows.Clear();
            _rows.AddRange(new[] { (0.0, 0.28), (8.0, 0.12), (16.0, 0.2), (30.0, 0.28) });
            RefreshRows();
        };
        var rowButtons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(0, 8, 0, 0), Children = { addBtn, remBtn, fillBtn } };
        DockPanel.SetDock(rowButtons, Dock.Bottom);
        root.Children.Add(rowButtons);
        _profileList.DoubleTapped += async (_, _) => await EditRowAsync();
        root.Children.Add(_profileList);

        if (settings.ZContourProfile.Count > 0)
            foreach (var v in settings.ZContourProfile) _rows.Add((v.X, v.Y));
        else
            _rows.AddRange(new[] { (0.0, 0.25), (5.0, 0.12), (15.0, 0.25) });
        RefreshRows();

        Content = root;
    }

    private void RefreshRows()
    {
        _profileList.ItemsSource = _rows.Select(r => $"Z {r.Z:0.00} mm  ->  layer height {r.H:0.00} mm").ToList();
    }

    private async Task AddRowAsync()
    {
        double z = 0.0, h = 0.15;
        if (_rows.Count > 0)
        {
            z = _rows[^1].Z + 5.0;
            h = _rows[^1].H;
        }
        var dlg = new ZProfileRowWindow(z, h);
        if (!await dlg.ShowDialog<bool>(this)) return;
        _rows.Add((dlg.Z, dlg.H));
        RefreshRows();
    }

    private async Task EditRowAsync()
    {
        int i = _profileList.SelectedIndex;
        if (i < 0 || i >= _rows.Count) return;
        var dlg = new ZProfileRowWindow(_rows[i].Z, _rows[i].H);
        if (!await dlg.ShowDialog<bool>(this)) return;
        _rows[i] = (dlg.Z, dlg.H);
        RefreshRows();
    }

    public Settings Result()
    {
        Settings s = _base.Clone();
        s.zContourEnabled = _enable.IsChecked == true ? 1.0 : 0.0;
        s.zContourMode = _mode.SelectedIndex;
        s.zContourMinHeight = Math.Min((double)(_minH.Value ?? 0m), (double)(_maxH.Value ?? 0m));
        s.zContourMaxHeight = Math.Max((double)(_minH.Value ?? 0m), (double)(_maxH.Value ?? 0m));
        s.zContourDetail = (double)(_detail.Value ?? 1m);
        var profile = new List<Vec2>();
        foreach (var (z, h) in _rows) profile.Add(new Vec2(Math.Max(0.0, z), SsMath.Clamp(h, 0.03, 1.0)));
        profile.Sort((a, b) => a.X.CompareTo(b.X));
        s.ZContourProfile = profile;
        return s;
    }
}

/// <summary>Cut a model with a plane along X, Y or Z.</summary>
public sealed class CutWindow : Window
{
    private readonly Vec3 _min, _max;
    private readonly ComboBox _axisBox;
    private readonly NumericUpDown _offsetBox;
    private readonly ComboBox _keepBox;
    private readonly CheckBox _bothBox;

    /// <summary>0 = X, 1 = Y, 2 = Z.</summary>
    public int Axis { get; private set; } = 2;
    public double Offset => (double)(_offsetBox.Value ?? 0m);
    public bool KeepPositive => _keepBox.SelectedIndex == 0;
    public bool KeepBoth => _bothBox.IsChecked == true;

    public CutWindow(Vec3 worldMin, Vec3 worldMax)
    {
        _min = worldMin;
        _max = worldMax;
        Title = "Cut Model";
        Width = 500;
        SizeToContent = SizeToContent.Height;
        CanResize = false;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        var root = new StackPanel { Margin = new Thickness(16), Spacing = 10 };
        root.Children.Add(Ui.Hint("Cuts the selected model with a plane. The cut is capped so the new model stays solid."));

        Control Row(string label, Control editor)
        {
            var g = new Grid { ColumnDefinitions = new ColumnDefinitions("150,*") };
            g.Children.Add(new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center });
            Grid.SetColumn(editor, 1);
            editor.HorizontalAlignment = HorizontalAlignment.Left;
            g.Children.Add(editor);
            return g;
        }

        _axisBox = new ComboBox
        {
            ItemsSource = new[] { "Z (horizontal cut)", "X (vertical cut)", "Y (vertical cut)" },
            SelectedIndex = 0,
            Width = 220,
        };
        _offsetBox = new NumericUpDown { Minimum = -100000m, Maximum = 100000m, Increment = 0.5m, FormatString = "0.00", Width = 150 };
        _keepBox = new ComboBox
        {
            ItemsSource = new[] { "Keep the positive side (above / +X / +Y)", "Keep the negative side (below / -X / -Y)" },
            SelectedIndex = 0,
            Width = 340,
        };
        _bothBox = new CheckBox { Content = "Keep both parts as two models" };

        void UpdateRange()
        {
            Axis = _axisBox.SelectedIndex == 0 ? 2 : (_axisBox.SelectedIndex == 1 ? 0 : 1);
            double lo = Axis == 0 ? _min.X : (Axis == 1 ? _min.Y : _min.Z);
            double hi = Axis == 0 ? _max.X : (Axis == 1 ? _max.Y : _max.Z);
            _offsetBox.Minimum = (decimal)lo;
            _offsetBox.Maximum = (decimal)hi;
            _offsetBox.Value = (decimal)((lo + hi) * 0.5);
        }
        _axisBox.SelectionChanged += (_, _) => UpdateRange();

        root.Children.Add(Row("Cut plane normal:", _axisBox));
        root.Children.Add(Row("Plane position:", _offsetBox));
        root.Children.Add(Row("Keep:", _keepBox));
        root.Children.Add(_bothBox);

        var cancelBtn = new Button { Content = "Cancel", MinWidth = 84, IsCancel = true };
        var okBtn = new Button { Content = "OK", MinWidth = 84, IsDefault = true };
        cancelBtn.Click += (_, _) => Close(false);
        okBtn.Click += (_, _) => Close(true);
        root.Children.Add(new StackPanel
        {
            Orientation = Orientation.Horizontal,
            HorizontalAlignment = HorizontalAlignment.Right,
            Spacing = 8,
            Margin = new Thickness(0, 8, 0, 0),
            Children = { cancelBtn, okBtn },
        });

        Content = root;
        UpdateRange();
    }
}
