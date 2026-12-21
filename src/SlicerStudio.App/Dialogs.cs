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
