// SlicerStudio - printer and filament settings window with profile save / load
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using SlicerStudio.Core;

namespace SlicerStudio.App;

/// <summary>Printer and filament settings editor. Saved profiles are JSON files (see ProfileStore).</summary>
public sealed class PrinterProfileWindow : Window
{
    private readonly PrinterProfile _profile;
    private readonly NumericUpDown[] _bed = new NumericUpDown[3];
    private readonly NumericUpDown[] _temps = new NumericUpDown[4];
    private readonly NumericUpDown _nozzle, _filDia, _filDen;
    private readonly TextBox _name, _printer, _filament;
    private readonly ComboBox _flavor, _saved;
    private readonly TextBlock _status;
    private readonly string _dir;

    public PrinterProfile Profile => _profile;

    public PrinterProfileWindow(PrinterProfile profile, string? profileDirectory = null)
    {
        _profile = profile.Clone();
        _dir = string.IsNullOrEmpty(profileDirectory) ? ProfileStore.DefaultDirectory() : profileDirectory;
        Title = "Printer & Filament Settings";
        Width = 560;
        Height = 640;
        MinWidth = 460;
        MinHeight = 520;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        Background = Brushes2.From(AppColors.Panel);
        ShowInTaskbar = false;

        _name = new TextBox { Text = _profile.Name };
        _printer = new TextBox { Text = _profile.Printer };
        _filament = new TextBox { Text = _profile.FilamentName };
        for (int i = 0; i < 3; ++i)
            _bed[i] = Spin(50, 2000, 1, "0", _profile.BedX);
        _bed[1].Value = (decimal)_profile.BedY;
        _bed[2].Value = (decimal)_profile.BedZ;
        _nozzle = Spin(0.1, 2.0, 0.05, "0.00", _profile.Nozzle);
        _filDia = Spin(1.0, 3.0, 0.01, "0.00", _profile.FilamentDiameter);
        _filDen = Spin(0.5, 20.0, 0.01, "0.00", _profile.FilamentDensity);
        double[] tvals = { _profile.NozzleTemp, _profile.NozzleTempFirstLayer, _profile.BedTemp, _profile.BedTempFirstLayer };
        for (int i = 0; i < 4; ++i) _temps[i] = Spin(0, 350, 5, "0", tvals[i]);
        _flavor = new ComboBox { ItemsSource = GCodeWriter.FlavorNames, SelectedIndex = Math.Clamp(_profile.Flavor, 0, GCodeWriter.FlavorNames.Length - 1), MinWidth = 180 };
        _saved = new ComboBox { MinWidth = 220, PlaceholderText = "Saved profiles" };
        _status = new TextBlock { Foreground = Brushes2.From(AppColors.TextDim), TextWrapping = TextWrapping.Wrap, FontSize = 12 };

        var panel = new StackPanel { Margin = new Thickness(16), Spacing = 6 };
        panel.Children.Add(new TextBlock { Text = "Printer", FontWeight = FontWeight.Bold, FontSize = 14 });
        panel.Children.Add(Row("Profile name", _name));
        panel.Children.Add(Row("Printer", _printer));
        panel.Children.Add(Row("Bed size X / Y / Z (mm)", Row3(_bed[0], _bed[1], _bed[2])));
        panel.Children.Add(Row("Nozzle diameter (mm)", _nozzle));
        panel.Children.Add(Row("G-code flavour", _flavor));

        panel.Children.Add(new TextBlock { Text = "Filament", FontWeight = FontWeight.Bold, FontSize = 14, Margin = new Thickness(0, 8, 0, 0) });
        panel.Children.Add(Row("Filament name", _filament));
        panel.Children.Add(Row("Filament diameter (mm)", _filDia));
        panel.Children.Add(Row("Filament density (g/cm3)", _filDen));
        panel.Children.Add(Row("Nozzle temp / first layer (C)", Row2(_temps[0], _temps[1])));
        panel.Children.Add(Row("Bed temp / first layer (C)", Row2(_temps[2], _temps[3])));

        panel.Children.Add(new TextBlock { Text = "Profiles", FontWeight = FontWeight.Bold, FontSize = 14, Margin = new Thickness(0, 8, 0, 0) });
        var loadRow = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
        var loadBtn = new Button { Content = "Load" };
        loadBtn.Click += (_, _) => OnLoadProfile();
        var saveBtn = new Button { Content = "Save Profile" };
        saveBtn.Click += (_, _) => OnSaveProfile();
        var openDirBtn = new Button { Content = "Profiles Folder..." };
        ToolTip.SetTip(openDirBtn, "The folder that holds the saved profiles: " + _dir);
        openDirBtn.Click += (_, _) => _status.Text = "Profiles folder: " + _dir;
        loadRow.Children.Add(_saved);
        loadRow.Children.Add(loadBtn);
        loadRow.Children.Add(saveBtn);
        panel.Children.Add(loadRow);
        panel.Children.Add(openDirBtn);
        panel.Children.Add(_status);

        var ok = new Button { Content = "OK", MinWidth = 90 };
        ok.Click += (_, _) => { if (ReadFields()) Close(true); };
        var cancel = new Button { Content = "Cancel", MinWidth = 90 };
        cancel.Click += (_, _) => Close(false);
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Spacing = 8, Margin = new Thickness(0, 10, 0, 0) };
        buttons.Children.Add(cancel);
        buttons.Children.Add(ok);
        panel.Children.Add(buttons);

        Content = new ScrollViewer { Content = panel };
        ProfileStore.EnsureDefaultProfile(_dir);
        RefreshSaved(_profile.Name);
        _status.Text = "Saved profiles: " + _dir;
    }

    private static NumericUpDown Spin(double lo, double hi, double inc, string fmt, double val) => new()
    {
        Minimum = (decimal)lo,
        Maximum = (decimal)hi,
        Increment = (decimal)inc,
        FormatString = fmt,
        Value = (decimal)val,
        Width = 96,
        ShowButtonSpinner = false,
        ClipValueToMinMax = true,
    };

    private static Control Row(string label, Control editor)
    {
        var g = new Grid { ColumnDefinitions = new ColumnDefinitions("240,*") };
        g.Children.Add(new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center, Foreground = Brushes2.From(AppColors.TextDim), FontSize = 12 });
        Grid.SetColumn(editor, 1);
        g.Children.Add(editor);
        return g;
    }

    private static Control Row3(NumericUpDown a, NumericUpDown b, NumericUpDown c)
    {
        var s = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 4 };
        s.Children.Add(a); s.Children.Add(b); s.Children.Add(c);
        return s;
    }

    private static Control Row2(NumericUpDown a, NumericUpDown b)
    {
        var s = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 4 };
        s.Children.Add(a); s.Children.Add(b);
        return s;
    }

    private void RefreshSaved(string? selectName)
    {
        List<PrinterProfile> list = ProfileStore.LoadAll(_dir);
        var names = new List<string>();
        foreach (var p in list) names.Add(p.Name);
        _saved.ItemsSource = names;
        if (names.Count == 0) { _saved.SelectedIndex = -1; return; }
        int idx = selectName != null ? names.IndexOf(selectName) : -1;
        _saved.SelectedIndex = idx >= 0 ? idx : 0;
    }

    private bool ReadFields()
    {
        _profile.Name = string.IsNullOrWhiteSpace(_name.Text) ? "Profile" : _name.Text!.Trim();
        _profile.Printer = _printer.Text ?? "";
        _profile.BedX = (double)(_bed[0].Value ?? 370m);
        _profile.BedY = (double)(_bed[1].Value ?? 250m);
        _profile.BedZ = (double)(_bed[2].Value ?? 270m);
        _profile.Nozzle = (double)(_nozzle.Value ?? 0.4m);
        _profile.Flavor = Math.Clamp(_flavor.SelectedIndex, 0, GCodeWriter.FlavorNames.Length - 1);
        _profile.FilamentName = string.IsNullOrWhiteSpace(_filament.Text) ? "PLA" : _filament.Text!.Trim();
        _profile.FilamentDiameter = (double)(_filDia.Value ?? 1.75m);
        _profile.FilamentDensity = (double)(_filDen.Value ?? 1.24m);
        _profile.NozzleTemp = (double)(_temps[0].Value ?? 210m);
        _profile.NozzleTempFirstLayer = (double)(_temps[1].Value ?? 210m);
        _profile.BedTemp = (double)(_temps[2].Value ?? 60m);
        _profile.BedTempFirstLayer = (double)(_temps[3].Value ?? 60m);
        if (_profile.BedX < 50 || _profile.BedY < 50 || _profile.BedZ < 20)
        {
            _status.Text = "Bed size is too small. Minimum is 50 x 50 x 20 mm.";
            return false;
        }
        return true;
    }

    private void WriteFields(PrinterProfile p)
    {
        _name.Text = p.Name;
        _printer.Text = p.Printer;
        _bed[0].Value = (decimal)p.BedX;
        _bed[1].Value = (decimal)p.BedY;
        _bed[2].Value = (decimal)p.BedZ;
        _nozzle.Value = (decimal)p.Nozzle;
        _flavor.SelectedIndex = Math.Clamp(p.Flavor, 0, GCodeWriter.FlavorNames.Length - 1);
        _filament.Text = p.FilamentName;
        _filDia.Value = (decimal)p.FilamentDiameter;
        _filDen.Value = (decimal)p.FilamentDensity;
        _temps[0].Value = (decimal)p.NozzleTemp;
        _temps[1].Value = (decimal)p.NozzleTempFirstLayer;
        _temps[2].Value = (decimal)p.BedTemp;
        _temps[3].Value = (decimal)p.BedTempFirstLayer;
    }

    private void OnLoadProfile()
    {
        List<PrinterProfile> list = ProfileStore.LoadAll(_dir);
        int idx = _saved.SelectedIndex;
        if (idx < 0 || idx >= list.Count)
        {
            _status.Text = "No saved profile selected. Save a profile first.";
            return;
        }
        PrinterProfile p = list[idx];
        WriteFields(p);
        _profile.Name = p.Name;
        _profile.Printer = p.Printer;
        _profile.BedX = p.BedX; _profile.BedY = p.BedY; _profile.BedZ = p.BedZ;
        _profile.Nozzle = p.Nozzle; _profile.Flavor = p.Flavor;
        _profile.FilamentName = p.FilamentName; _profile.FilamentDiameter = p.FilamentDiameter; _profile.FilamentDensity = p.FilamentDensity;
        _profile.NozzleTemp = p.NozzleTemp; _profile.NozzleTempFirstLayer = p.NozzleTempFirstLayer;
        _profile.BedTemp = p.BedTemp; _profile.BedTempFirstLayer = p.BedTempFirstLayer;
        _status.Text = string.Format(CultureInfo.InvariantCulture, "Loaded profile '{0}': bed {1:0} x {2:0} x {3:0} mm, nozzle {4:0.00} mm, {5}, {6}.",
            p.Name, p.BedX, p.BedY, p.BedZ, p.Nozzle, GCodeWriter.FlavorNames[p.Flavor], p.FilamentName);
    }

    private void OnSaveProfile()
    {
        if (!ReadFields()) return;
        if (ProfileStore.Save(_profile, _dir, out string path))
        {
            RefreshSaved(_profile.Name);
            _status.Text = "Profile saved: " + path;
        }
        else
        {
            _status.Text = "Cannot save the profile to " + _dir;
        }
    }
}
