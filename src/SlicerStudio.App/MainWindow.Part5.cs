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

    private MenuFlyout BuildProcessContextMenu()
    {
        var flyout = new MenuFlyout();
        flyout.Items.Add(Mi("Edit Process Settings...", null, () => _ = OnEditProcessAsync()));
        flyout.Items.Add(Mi("Z-Axis Contouring...", null, () => _ = OnEditZContourAsync()));
        flyout.Items.Add(Sep());
        flyout.Items.Add(Mi("Add Process...", null, () => _ = OnAddProcessAsync()));
        flyout.Items.Add(Mi("Duplicate Process", null, OnDuplicateProcess));
        flyout.Items.Add(Mi("Remove Process", null, () => _ = OnRemoveProcessAsync()));
        return flyout;
    }

    private MenuFlyout BuildModelsContextMenu()
    {
        var assignItems = new List<MenuItem> { Mi("Active process", null, () => AssignProcess(_selected, -1)) };
        for (int i = 0; i < _session.Processes.Count; ++i)
        {
            int idx = i;
            assignItems.Add(Mi(_session.Processes[i].Name, null, () => AssignProcess(_selected, idx)));
        }
        var flyout = new MenuFlyout();
        flyout.Items.Add(new MenuItem { Header = "Assign Process", ItemsSource = assignItems });
        flyout.Items.Add(Sep());
        flyout.Items.Add(Mi("Per-Object Settings...", null, () => _ = OnEditObjectOverridesAsync()));
        flyout.Items.Add(Mi("Place on Bed", null, OnPlaceOnBed));
        flyout.Items.Add(Mi("Mirror X", null, () => OnMirror(0)));
        flyout.Items.Add(Mi("Mirror Y", null, () => OnMirror(1)));
        flyout.Items.Add(Mi("Mirror Z", null, () => OnMirror(2)));
        flyout.Items.Add(Mi("Cut...", null, () => _ = OnCutAsync()));
        flyout.Items.Add(Mi("Repair Mesh", null, OnRepairMesh));
        flyout.Items.Add(Mi("Add Settings Modifier...", null, () => _ = OnAddModifierAsync(ModifierKind.Settings)));
        flyout.Items.Add(Mi("Add Support Blocker Volume...", null, () => _ = OnAddModifierAsync(ModifierKind.SupportBlocker)));
        flyout.Items.Add(Mi("Add Support Enforcer Volume...", null, () => _ = OnAddModifierAsync(ModifierKind.SupportEnforcer)));
        flyout.Items.Add(Mi("Remove Modifiers", null, OnRemoveModifiers));
        flyout.Items.Add(Mi("Move to Next Plate", null, OnMoveToNextPlate));
        flyout.Items.Add(Mi("Duplicate", null, OnDuplicateObject));
        flyout.Items.Add(Mi("Delete", null, OnDeleteObject));
        return flyout;
    }

    private static NumericUpDown MakeSpin(double lo, double hi, double inc, string fmt, double value, string tip)
    {
        var sp = new NumericUpDown
        {
            Minimum = (decimal)lo,
            Maximum = (decimal)hi,
            Increment = (decimal)inc,
            FormatString = fmt,
            Value = (decimal)value,
            Width = 72,
            ShowButtonSpinner = false,
            ClipValueToMinMax = true,
        };
        ToolTip.SetTip(sp, tip);
        return sp;
    }

    private Control BuildRightPanel()
    {
        var panel = new StackPanel { Margin = new Thickness(10), Spacing = 8 };
        panel.Children.Add(SectionTitle("Model Settings"));

        Control MakeTransformRow(string label, NumericUpDown[] spins, double lo, double hi, double inc, string fmt, string suffix, double initial, bool isScale)
        {
            var g = new Grid { ColumnDefinitions = new ColumnDefinitions("54,Auto,*,Auto,*,Auto,*"), ColumnSpacing = 3 };
            g.Children.Add(new TextBlock { Text = label, FontSize = 12, VerticalAlignment = VerticalAlignment.Center, Foreground = Brushes2.From(AppColors.TextDim) });
            string[] names = { "X", "Y", "Z" };
            for (int k = 0; k < 3; ++k)
            {
                var l = new TextBlock { Text = names[k], FontSize = 11, VerticalAlignment = VerticalAlignment.Center, Foreground = Brushes2.From(AppColors.TextDim) };
                Grid.SetColumn(l, k * 2 + 1);
                g.Children.Add(l);
                var sp = MakeSpin(lo, hi, inc, fmt, initial, $"{label} {names[k]} ({suffix})");
                Grid.SetColumn(sp, k * 2 + 2);
                int spinIndex = k;
                sp.ValueChanged += (_, _) =>
                {
                    if (_updatingPanel) return;
                    if (isScale) _lastScaleEdited = spinIndex;
                    OnTransformEdited();
                };
                spins[k] = sp;
                g.Children.Add(sp);
            }
            return g;
        }

        panel.Children.Add(MakeTransformRow("Position", _pos, -2000, 2000, 0.5, "0.00", "mm", 0, false));
        panel.Children.Add(MakeTransformRow("Rotation", _rot, -360, 360, 5, "0.0", "deg", 0, false));
        panel.Children.Add(MakeTransformRow("Scale", _scale, 1, 5000, 1, "0.0", "%", 100, true));

        _uniform = new CheckBox { Content = "Lock aspect ratio (uniform scale)", IsChecked = true, FontSize = 12 };
        panel.Children.Add(_uniform);

        _modelInfo = new TextBlock { Text = "No model selected.", TextWrapping = TextWrapping.Wrap, MinHeight = 46, Foreground = Brushes2.From(AppColors.Text) };
        panel.Children.Add(_modelInfo);

        Button PanelBtn(string text, Action onClick, string? tip = null)
        {
            var b = new Button { Content = text, FontSize = 12, Padding = new Thickness(6, 5), HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Center };
            if (tip != null) ToolTip.SetTip(b, tip);
            b.Click += (_, _) => onClick();
            return b;
        }
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*"), RowDefinitions = new RowDefinitions("Auto,Auto,Auto,Auto,Auto"), ColumnSpacing = 5, RowSpacing = 5 };
        void Place(Control c, int row, int col, int span = 1)
        {
            Grid.SetRow(c, row);
            Grid.SetColumn(c, col);
            Grid.SetColumnSpan(c, span);
            grid.Children.Add(c);
        }
        Place(PanelBtn("Place on Bed", OnPlaceOnBed, "Drop the selected model to the bed (Ctrl+T)"), 0, 0);
        Place(PanelBtn("Center on Bed", OnCenterOnBed), 0, 1);
        Place(PanelBtn("Reset Transform", OnResetTransform), 1, 0);
        Place(PanelBtn("Cut...", () => _ = OnCutAsync()), 1, 1);
        Place(PanelBtn("Mirror X", () => OnMirror(0)), 2, 0);
        Place(PanelBtn("Mirror Y", () => OnMirror(1)), 2, 1);
        Place(PanelBtn("Mirror Z", () => OnMirror(2)), 3, 0);
        Place(PanelBtn("Measure", OnMeasure), 3, 1);
        _overridesBtn = PanelBtn("Object Settings...", () => _ = OnEditObjectOverridesAsync());
        Place(_overridesBtn, 4, 0, 2);
        panel.Children.Add(grid);

        panel.Children.Add(new TextBlock
        {
            Text = "Left-drag: orbit. Middle-drag or Shift+drag: pan. Wheel: zoom.\nClick a model to select it. Use the Process buttons on the left to change settings.",
            TextWrapping = TextWrapping.Wrap,
            Foreground = Brushes2.From(AppColors.TextDim),
            FontSize = 11,
            Margin = new Thickness(0, 4, 0, 0),
        });

        return new Border
        {
            Width = 322,
            Background = Brushes2.From(AppColors.Panel),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(1, 0, 0, 0),
            Child = new ScrollViewer { Content = panel },
        };
    }

    // Lists, panels, helpers
    // ---------------------------------------------------------------------------------------

    private void Status(string msg) => _statusText.Text = msg;

    private void SetTool(ViewTool tool)
    {
        _viewport.SetTool(tool);
        _updatingTools = true;
        _actSelect.IsChecked = tool == ViewTool.Select;
        _actMove.IsChecked = tool == ViewTool.Move;
        _actMeasure.IsChecked = tool == ViewTool.Measure;
        _updatingTools = false;
    }
}
