// SlicerStudio - settings editor control generated from the core settings table
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using SlicerStudio.Core;

namespace SlicerStudio.App;

/// <summary>One editor control for a setting definition. Used by all settings dialogs.</summary>
public sealed class SettingEditor
{
    public SettingDef Def { get; }
    private readonly Control _control;
    private readonly Func<double> _read;
    private readonly Action<double> _write;
    private bool _updating;

    public event Action? ValueChanged;
    public Control Control => _control;

    private static string FormatForStep(double step)
    {
        if (step >= 1.0) return "0";
        if (step >= 0.1) return "0.0";
        if (step >= 0.01) return "0.00";
        return "0.000";
    }

    public SettingEditor(SettingDef def, double value, bool boolAsCombo = false)
    {
        Def = def;
        if (def.Type == SettingType.Bool && !boolAsCombo)
        {
            var cb = new CheckBox
            {
                Content = def.Label,
                IsChecked = value > 0.5,
            };
            ToolTip.SetTip(cb, def.Tooltip);
            cb.IsCheckedChanged += (_, _) => { if (!_updating) ValueChanged?.Invoke(); };
            _control = cb;
            _read = () => cb.IsChecked == true ? 1.0 : 0.0;
            _write = v => { cb.IsChecked = v > 0.5; };
            return;
        }
        if (def.Type == SettingType.Bool || def.Type == SettingType.Enum)
        {
            string[] names = def.Type == SettingType.Bool ? new[] { "Off", "On" } : (def.EnumNames ?? Array.Empty<string>());
            var combo = new ComboBox
            {
                ItemsSource = names,
                SelectedIndex = Math.Clamp((int)Math.Round(value), 0, Math.Max(0, names.Length - 1)),
                MinWidth = 180,
            };
            ToolTip.SetTip(combo, def.Tooltip);
            combo.SelectionChanged += (_, _) => { if (!_updating) ValueChanged?.Invoke(); };
            _control = combo;
            _read = () => combo.SelectedIndex;
            _write = v => { combo.SelectedIndex = Math.Clamp((int)Math.Round(v), 0, Math.Max(0, combo.ItemCount - 1)); };
            return;
        }
        // Double or Int
        bool isInt = def.Type == SettingType.Int;
        var sp = new NumericUpDown
        {
            Minimum = (decimal)def.Min,
            Maximum = (decimal)def.Max,
            Increment = (decimal)(isInt ? Math.Max(1.0, def.Step) : def.Step),
            FormatString = isInt ? "0" : FormatForStep(def.Step),
            Value = (decimal)value,
            Width = 150,
            ClipValueToMinMax = true,
        };
        ToolTip.SetTip(sp, def.Tooltip);
        sp.ValueChanged += (_, _) => { if (!_updating) ValueChanged?.Invoke(); };
        _read = () => (double)(sp.Value ?? 0m);
        _write = v => { sp.Value = (decimal)v; };
        if (string.IsNullOrEmpty(def.Suffix))
        {
            _control = sp;
        }
        else
        {
            _control = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 6,
                Children =
                {
                    sp,
                    new TextBlock
                    {
                        Text = def.Suffix,
                        VerticalAlignment = VerticalAlignment.Center,
                        Foreground = Brushes2.From(AppColors.TextDim),
                    },
                },
            };
        }
    }

    public double Value
    {
        get => _read();
        set
        {
            _updating = true;
            try { _write(value); } finally { _updating = false; }
        }
    }
}

/// <summary>Tabbed editor for all settings, grouped as Printer, Quality, Infill, Support, Speed, Temperature, Retraction.</summary>
public sealed class SettingsView : UserControl
{
    private readonly List<SettingEditor> _fields = new();
    private Settings _settings = new();
    private bool _updating;

    public event Action? Changed;

    public SettingsView()
    {
        var tabs = new TabControl();
        var pages = new StackPanel[(int)SettingGroup.Count];
        for (int g = 0; g < (int)SettingGroup.Count; ++g)
        {
            var panel = new StackPanel { Margin = new Thickness(12), Spacing = 6 };
            pages[g] = panel;
            tabs.Items.Add(new TabItem
            {
                Header = SettingsTable.GroupName((SettingGroup)g),
                Content = new ScrollViewer { Content = panel, Padding = new Thickness(0, 8, 0, 0) },
            });
        }
        foreach (var def in SettingsTable.Defs)
        {
            var editor = new SettingEditor(def, def.Default);
            editor.ValueChanged += () => { if (!_updating) Changed?.Invoke(); };
            _fields.Add(editor);
            var panel = pages[(int)def.Group];
            if (def.Type == SettingType.Bool)
            {
                panel.Children.Add(editor.Control);
            }
            else
            {
                var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("240,*") };
                var label = new TextBlock
                {
                    Text = def.Label,
                    VerticalAlignment = VerticalAlignment.Center,
                };
                ToolTip.SetTip(label, def.Tooltip);
                Grid.SetColumn(editor.Control, 1);
                grid.Children.Add(label);
                grid.Children.Add(editor.Control);
                panel.Children.Add(grid);
            }
        }
        Content = tabs;
        SetSettings(_settings);
    }

    public void SetSettings(Settings s)
    {
        _settings = s.Clone();
        _updating = true;
        try
        {
            foreach (var f in _fields) f.Value = _settings.Get(f.Def.Key);
        }
        finally
        {
            _updating = false;
        }
    }

    public Settings GetSettings()
    {
        Settings s = _settings.Clone();
        foreach (var f in _fields) s.Set(f.Def.Key, f.Value);
        return s;
    }

    /// <summary>Reads one setting value from its editor (used by quick controls).</summary>
    public double GetValue(string key)
    {
        foreach (var f in _fields)
            if (f.Def.Key == key) return f.Value;
        return _settings.Get(key);
    }

    /// <summary>Writes one setting value into its editor without raising Changed.</summary>
    public void SetValue(string key, double value)
    {
        foreach (var f in _fields)
        {
            if (f.Def.Key != key) continue;
            _updating = true;
            try { f.Value = value; } finally { _updating = false; }
            return;
        }
    }
}
