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
    private Button MakeToolButton(string label, string icon, string tip, Action onClick)
    {
        var content = new StackPanel
        {
            Spacing = 3,
            HorizontalAlignment = HorizontalAlignment.Center,
            Children =
            {
                Icons.Make(icon, 24),
                new TextBlock { Text = label, FontSize = 11, HorizontalAlignment = HorizontalAlignment.Center, TextAlignment = TextAlignment.Center, Foreground = Brushes2.From(AppColors.Text) },
            },
        };
        var b = new Button { Content = content, Width = 84, Padding = new Thickness(4, 7), Margin = new Thickness(0, 2), HorizontalAlignment = HorizontalAlignment.Center, HorizontalContentAlignment = HorizontalAlignment.Center };
        ToolTip.SetTip(b, tip);
        b.Click += (_, _) => onClick();
        return b;
    }

    private ToggleButton MakeToolToggle(string label, string icon, string tip, Action<bool> onToggled)
    {
        var content = new StackPanel
        {
            Spacing = 3,
            HorizontalAlignment = HorizontalAlignment.Center,
            Children =
            {
                Icons.Make(icon, 24),
                new TextBlock { Text = label, FontSize = 11, HorizontalAlignment = HorizontalAlignment.Center, TextAlignment = TextAlignment.Center, Foreground = Brushes2.From(AppColors.Text) },
            },
        };
        var b = new ToggleButton { Content = content, Width = 84, Padding = new Thickness(4, 7), Margin = new Thickness(0, 2), HorizontalAlignment = HorizontalAlignment.Center, HorizontalContentAlignment = HorizontalAlignment.Center };
        ToolTip.SetTip(b, tip);
        b.IsCheckedChanged += (_, _) => { if (!_updatingTools) onToggled(b.IsChecked == true); };
        return b;
    }

    private Control BuildToolBar()
    {
        var bar = new StackPanel { Margin = new Thickness(4, 6), Spacing = 0 };
        Control SepLine() => new Border { Height = 1, Background = Brushes2.From(AppColors.Border), Margin = new Thickness(10, 6) };

        bar.Children.Add(MakeToolButton("Import", "import", "Import an STL, OBJ or 3MF model (Ctrl+I).", () => _ = OnImportModelAsync()));
        bar.Children.Add(SepLine());
        _actSelect = MakeToolToggle("Select", "select", "Select a model. Drag to orbit the view.", on =>
        {
            if (on) SetTool(ViewTool.Select);
            else RecheckIfActive(_actSelect, ViewTool.Select);
        });
        bar.Children.Add(_actSelect);
        _actMove = MakeToolToggle("Move", "move", "Drag the selected model on the bed.", on =>
        {
            if (on) { SetTool(ViewTool.Move); Status("Move: drag the selected model on the bed."); }
            else RecheckIfActive(_actMove, ViewTool.Move);
        });
        bar.Children.Add(_actMove);
        bar.Children.Add(MakeToolButton("Scale", "scale", "Edit the scale in the Model Settings panel.", () => { SetTool(ViewTool.Select); _scale[0].Focus(); }));
        bar.Children.Add(MakeToolButton("Rotate", "rotate", "Edit the rotation in the Model Settings panel.", () => { SetTool(ViewTool.Select); _rot[0].Focus(); }));
        bar.Children.Add(MakeToolButton("Mirror X", "mirror", "Mirror the selected model on the X axis.", () => OnMirror(0)));
        bar.Children.Add(MakeToolButton("Cut", "cut", "Cut the selected model with a plane.", () => _ = OnCutAsync()));
        bar.Children.Add(MakeToolButton("Place on Bed", "bed", "Drop the selected model to the bed (Ctrl+T).", OnPlaceOnBed));
        _actMeasure = MakeToolToggle("Measure", "measure", "Click two points on the model or the bed.", on =>
        {
            if (on) OnMeasure();
            else RecheckIfActive(_actMeasure, ViewTool.Measure);
        });
        bar.Children.Add(_actMeasure);
        bar.Children.Add(SepLine());
        bar.Children.Add(MakeToolButton("Slice", "slice", "Slice all visible models with the active process (F6).", () => _ = OnSliceAsync()));
        _actPreview = MakeToolToggle("Preview", "preview", "Show the toolpath preview (F5).", OnPreviewToggled);
        bar.Children.Add(_actPreview);
        bar.Children.Add(MakeToolButton("Export", "export", "Export the sliced G-code file (Ctrl+E).", () => _ = OnExportGcodeAsync()));

        return new Border
        {
            Width = 96,
            Background = Brushes2.From(AppColors.Panel),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(1, 0, 0, 0),
            Child = new ScrollViewer { Content = bar, VerticalScrollBarVisibility = ScrollBarVisibility.Auto, HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled },
        };
    }

    private Control BuildPreviewPanel()
    {
        var outer = new StackPanel { Margin = new Thickness(12, 6, 12, 8), Spacing = 5 };

        var row1 = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,Auto,*,Auto,Auto,110,Auto,Auto"), ColumnSpacing = 8 };
        _playBtn = new ToggleButton { Content = "Play", Width = 84, Padding = new Thickness(8, 4) };
        _playBtn.IsCheckedChanged += (_, _) => { if (!_updatingPlay) OnPlayToggled(_playBtn.IsChecked == true); };
        row1.Children.Add(_playBtn);
        var layerLbl = new TextBlock { Text = "Layer:", VerticalAlignment = VerticalAlignment.Center };
        Grid.SetColumn(layerLbl, 1);
        row1.Children.Add(layerLbl);
        _layerSlider = new Slider { Minimum = 0, Maximum = 0, Value = 0, IsSnapToTickEnabled = true, TickFrequency = 1, VerticalAlignment = VerticalAlignment.Center };
        _layerSlider.ValueChanged += (_, e) => { if (!_updatingSlider) OnLayerSlider((int)e.NewValue); };
        Grid.SetColumn(_layerSlider, 2);
        row1.Children.Add(_layerSlider);
        _layerLabel = new TextBlock { Text = "Layer 0 / 0", VerticalAlignment = VerticalAlignment.Center, MinWidth = 170 };
        Grid.SetColumn(_layerLabel, 3);
        row1.Children.Add(_layerLabel);
        var speedLbl = new TextBlock { Text = "Speed:", VerticalAlignment = VerticalAlignment.Center };
        Grid.SetColumn(speedLbl, 4);
        row1.Children.Add(speedLbl);
        _speedSlider = new Slider { Minimum = 1, Maximum = 100, Value = 10, IsSnapToTickEnabled = true, TickFrequency = 1, VerticalAlignment = VerticalAlignment.Center };
        ToolTip.SetTip(_speedSlider, "Simulation speed: toolpath moves shown per frame.");
        _speedSlider.ValueChanged += (_, e) => OnSpeedChanged((int)e.NewValue);
        Grid.SetColumn(_speedSlider, 5);
        row1.Children.Add(_speedSlider);
        _speedLabel = new TextBlock { Text = "10 moves/tick", VerticalAlignment = VerticalAlignment.Center, MinWidth = 96 };
        Grid.SetColumn(_speedLabel, 6);
        row1.Children.Add(_speedLabel);
        _showModelCheck = new CheckBox { Content = "Show model", VerticalAlignment = VerticalAlignment.Center };
        ToolTip.SetTip(_showModelCheck, "Show the solid model as a ghost behind the toolpaths.");
        _showModelCheck.IsCheckedChanged += (_, _) => _viewport.SetShowModelInPreview(_showModelCheck.IsChecked == true);
        Grid.SetColumn(_showModelCheck, 7);
        row1.Children.Add(_showModelCheck);
        outer.Children.Add(row1);

        _statsLabel = new TextBlock { Text = "" };
        outer.Children.Add(_statsLabel);

        // Feature legend on its own row so long labels are never squeezed.
        var row3 = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10, Margin = new Thickness(0, 2, 0, 0) };
        row3.Children.Add(new TextBlock { Text = "Show:", VerticalAlignment = VerticalAlignment.Center, Foreground = Brushes2.From(AppColors.TextDim) });
        string[] shortNames = { "Travel", "Skirt", "Brim", "Outer wall", "Inner wall", "Solid", "Infill", "Bridge", "Support", "Support iface", "Gap fill", "Ironing" };
        for (int f = 0; f < (int)Feature.Count; ++f)
        {
            Feature feat = (Feature)f;
            Color col = Viewport.FeatureColor(feat);
            var swatch = new Border
            {
                Width = 11,
                Height = 11,
                Background = new SolidColorBrush(col),
                CornerRadius = new CornerRadius(2),
                VerticalAlignment = VerticalAlignment.Center,
                Margin = new Thickness(0, 0, 5, 0),
            };
            var cb = new CheckBox
            {
                IsChecked = feat != Feature.Travel,
                MinWidth = 0,
                Padding = new Thickness(0),
                Content = new StackPanel { Orientation = Orientation.Horizontal, Children = { swatch, new TextBlock { Text = shortNames[f], FontSize = 12, VerticalAlignment = VerticalAlignment.Center } } },
            };
            ToolTip.SetTip(cb, SettingsTable.FeatureName(feat));
            cb.IsCheckedChanged += (_, _) => { if (!_updatingLegend) SyncViewportFeatures(); };
            _legendChecks.Add(cb);
            row3.Children.Add(cb);
        }
        outer.Children.Add(row3);
        SyncViewportFeatures();

        return new Border
        {
            Background = Brushes2.From(AppColors.Panel),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(0, 1, 0, 0),
            Child = outer,
        };
    }

    // ---------------------------------------------------------------------------------------
}
