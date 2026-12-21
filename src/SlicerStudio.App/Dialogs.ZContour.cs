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
