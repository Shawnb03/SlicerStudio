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

    private Control BuildMenuBar()
    {
        var file = new[]
        {
            Mi("Import Model...", "Ctrl+I", () => _ = OnImportModelAsync()),
            Sep(),
            Mi("New Project", "Ctrl+N", OnNewProject),
            Mi("Open Project...", "Ctrl+O", () => _ = OnOpenProjectAsync()),
            Mi("Save Project", "Ctrl+S", () => _ = OnSaveProjectAsync()),
            Mi("Save Project As...", "Ctrl+Shift+S", () => _ = OnSaveProjectAsAsync()),
            Sep(),
            Mi("Export G-code...", "Ctrl+E", () => _ = OnExportGcodeAsync()),
            Mi("Send G-code to Duet 3 6HC...", null, () => _ = OnDuetAsync()),
            Sep(),
            Mi("Exit", "Alt+F4", Close),
        };
        var edit = new[]
        {
            Mi("Undo", "Ctrl+Z", () => Undo()),
            Mi("Redo", "Ctrl+Y", () => Redo()),
            Sep(),
            Mi("Duplicate Model", "Ctrl+D", OnDuplicateObject),
            Mi("Delete Model", "Delete", OnDeleteObject),
            Sep(),
            Mi("Per-Object Settings...", "Ctrl+P", () => _ = OnEditObjectOverridesAsync()),
        };
        var view = new[]
        {
            Mi("Reset View", "Home", () => _viewport.ResetView()),
            Mi("Iso", null, () => _viewport.ViewIso()),
            Mi("Top", null, () => _viewport.ViewTop()),
            Mi("Front", null, () => _viewport.ViewFront()),
            Mi("Right", null, () => _viewport.ViewRight()),
            Sep(),
            Mi("Overhang Heatmap", null, () => SetOverhangHeatmap(!_overhangHeat)),
            Mi("Compare Reference Layouts...", null, ShowLayoutCompare),
        };
        var mesh = new[]
        {
            Mi("Place on Bed", "Ctrl+T", OnPlaceOnBed),
            Mi("Center and Arrange", "Ctrl+R", OnCenterArrange),
            Sep(),
            Mi("Mirror X", null, () => OnMirror(0)),
            Mi("Mirror Y", null, () => OnMirror(1)),
            Mi("Mirror Z", null, () => OnMirror(2)),
            Mi("Reset Transform", null, OnResetTransform),
            Sep(),
            Mi("Cut...", "Ctrl+K", () => _ = OnCutAsync()),
            Mi("Measure...", "Ctrl+M", OnMeasure),
            Sep(),
            Mi("Repair Mesh (fix normals and holes)", null, OnRepairMesh),
            Mi("Add Settings Modifier...", null, () => _ = OnAddModifierAsync(ModifierKind.Settings)),
            Mi("Add Support Blocker Volume...", null, () => _ = OnAddModifierAsync(ModifierKind.SupportBlocker)),
            Mi("Add Support Enforcer Volume...", null, () => _ = OnAddModifierAsync(ModifierKind.SupportEnforcer)),
            Mi("Remove Modifiers", null, OnRemoveModifiers),
        };
        var tools = new[]
        {
            Mi("Printer & Filament Settings...", null, () => _ = OnPrinterProfileAsync()),
            Mi("Duet 3 6HC (SBC) Connection...", null, () => _ = OnDuetAsync()),
            Sep(),
            Mi("Process Settings...", "Ctrl+Shift+P", () => _ = OnEditProcessAsync()),
            Mi("Z-Axis Contouring...", null, () => _ = OnEditZContourAsync()),
            Mi("Variable Settings (Z ranges)...", null, () => _ = OnEditProcessAsync()),
            Sep(),
            Mi("Paint Support Enforcer", null, () => OnPaintSupport(false)),
            Mi("Paint Support Blocker", null, () => OnPaintSupport(true)),
            Mi("Paint Seam", null, OnPaintSeam),
            Mi("Clear Paint on Selected Model", null, OnClearPaint),
            Sep(),
            Mi("Add Plate", null, OnAddPlate),
            Mi("Remove Last Plate", null, OnRemovePlate),
            Sep(),
            Mi("Slice", "F6", () => _ = OnSliceAsync()),
            Mi("Preview", "F5", TogglePreview),
        };
        var help = new[]
        {
            Mi("About SlicerStudio", null, () => _ = OnAboutAsync()),
        };

        var bar = new StackPanel { Orientation = Orientation.Horizontal };
        bar.Children.Add(MenuButton("File", file));
        bar.Children.Add(MenuButton("Edit", edit));
        bar.Children.Add(MenuButton("View", view));
        bar.Children.Add(MenuButton("Mesh", mesh));
        bar.Children.Add(MenuButton("Tools", tools));
        bar.Children.Add(MenuButton("Help", help));
        return new Border { Background = Brushes2.From(AppColors.Panel), BorderBrush = Brushes2.From(AppColors.Border), BorderThickness = new Thickness(0, 0, 0, 1), Child = bar };
    }

    private Control BuildStatusBar()
    {
        _statusText = new TextBlock { VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
        _measureLabel = new TextBlock { VerticalAlignment = VerticalAlignment.Center, Foreground = Brushes2.From("#50e6ff"), Margin = new Thickness(8, 0, 0, 0) };
        _cursorLabel = new TextBlock { VerticalAlignment = VerticalAlignment.Center, Foreground = Brushes2.From(AppColors.TextDim), Margin = new Thickness(10, 0, 4, 0) };
        var g = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto,Auto") };
        Grid.SetColumn(_measureLabel, 1);
        Grid.SetColumn(_cursorLabel, 2);
        g.Children.Add(_statusText);
        g.Children.Add(_measureLabel);
        g.Children.Add(_cursorLabel);
        return new Border
        {
            Background = Brushes2.From("#22262e"),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(0, 1, 0, 0),
            Padding = new Thickness(10, 5),
            Child = g,
        };
    }

    private static TextBlock SectionTitle(string text) => new()
    {
        Text = text,
        FontWeight = FontWeight.Bold,
        FontSize = 13,
        Margin = new Thickness(0, 0, 0, 4),
    };

    private Control BuildLeftPanel()
    {
        var grid = new Grid
        {
            RowDefinitions = new RowDefinitions("Auto,Auto,*,Auto,Auto,Auto,*,Auto"),
            Margin = new Thickness(8),
            RowSpacing = 5,
        };
        var title = SectionTitle("Models & Processes");
        grid.Children.Add(title);

        var modelsLabel = new TextBlock { Text = "Models", FontWeight = FontWeight.SemiBold };
        Grid.SetRow(modelsLabel, 1);
        grid.Children.Add(modelsLabel);

        _modelsList = new ListBox
        {
            Background = Brushes2.From(AppColors.PanelAlt),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(1),
            MinHeight = 140,
        };
        _modelsList.ItemTemplate = new FuncDataTemplate<ModelRow>((row, _) =>
        {
            // Avalonia can call the template with null data while it recycles containers.
            if (row == null) return new Panel();
            var cb = new CheckBox { IsChecked = row.Visible, MinWidth = 0, Padding = new Thickness(0), Margin = new Thickness(0, 0, 4, 0), VerticalAlignment = VerticalAlignment.Center };
            cb.IsCheckedChanged += (_, _) =>
            {
                if (_updatingLists || row.Visible == (cb.IsChecked == true)) return;
                row.Visible = cb.IsChecked == true;
                int idx = _modelRows.IndexOf(row);
                if (idx >= 0 && idx < _session.Objects.Count)
                {
                    _session.Objects[idx].Visible = row.Visible;
                    _session.Modified = true;
                    InvalidateSlice();
                    UpdateTitle();
                    _viewport.InvalidateVisual();
                }
            };
            var tb = new TextBlock { Text = row.Text, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
            ToolTip.SetTip(tb, row.Tip);
            return new StackPanel { Orientation = Orientation.Horizontal, Spacing = 4, Children = { cb, tb } };
        });
        _modelsList.SelectionChanged += (_, _) => OnModelRowChanged();
        _modelsList.ContextFlyout = BuildModelsContextMenu();
        _modelsList.ContextRequested += (s, e) =>
        {
            if (e.TryGetPosition(_modelsList, out Point pos))
            {
                var hit = _modelsList.InputHitTest(pos) as Visual;
                var item = hit?.FindAncestorOfType<ListBoxItem>(includeSelf: true);
                if (item != null)
                {
                    int idx = _modelsList.IndexFromContainer(item);
                    if (idx >= 0) _modelsList.SelectedIndex = idx;
                }
            }
        };
        Grid.SetRow(_modelsList, 2);
        grid.Children.Add(_modelsList);

        Button SmallBtn(string text, Action onClick, double fontSize = 12)
        {
            var b = new Button { Content = text, FontSize = fontSize, Padding = new Thickness(6, 5), HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Center };
            b.Click += (_, _) => onClick();
            return b;
        }
        var modelBtns = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*"), RowDefinitions = new RowDefinitions("Auto,Auto"), ColumnSpacing = 5, RowSpacing = 5 };
        var importBtn = SmallBtn("Import...", () => _ = OnImportModelAsync());
        var dupBtn = SmallBtn("Duplicate", OnDuplicateObject);
        var delBtn = SmallBtn("Delete", OnDeleteObject);
        var objSetBtn = SmallBtn("Object Settings...", () => _ = OnEditObjectOverridesAsync());
        Grid.SetColumn(dupBtn, 1);
        Grid.SetRow(delBtn, 1);
        Grid.SetRow(objSetBtn, 1);
        Grid.SetColumn(objSetBtn, 1);
        modelBtns.Children.Add(importBtn);
        modelBtns.Children.Add(dupBtn);
        modelBtns.Children.Add(delBtn);
        modelBtns.Children.Add(objSetBtn);
        Grid.SetRow(modelBtns, 3);
        grid.Children.Add(modelBtns);

        // Plate selector (multi-plate projects).
        var plateBar = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto,Auto,Auto"), ColumnSpacing = 4, Margin = new Thickness(0, 4, 0, 0) };
        var prevPlate = SmallBtn("<", OnPrevPlate);
        ToolTip.SetTip(prevPlate, "Previous plate");
        _plateLabel = new TextBlock { Text = "Plate 1/1", VerticalAlignment = VerticalAlignment.Center, HorizontalAlignment = HorizontalAlignment.Center, FontSize = 12 };
        var nextPlate = SmallBtn(">", OnNextPlate);
        ToolTip.SetTip(nextPlate, "Next plate");
        var addPlate = SmallBtn("+", OnAddPlate);
        ToolTip.SetTip(addPlate, "Add a plate. New models go to the active plate.");
        var delPlate = SmallBtn("-", OnRemovePlate);
        ToolTip.SetTip(delPlate, "Remove the last plate. Its models move to the previous plate.");
        Grid.SetColumn(_plateLabel, 1);
        Grid.SetColumn(nextPlate, 2);
        Grid.SetColumn(addPlate, 3);
        Grid.SetColumn(delPlate, 4);
        plateBar.Children.Add(prevPlate);
        plateBar.Children.Add(_plateLabel);
        plateBar.Children.Add(nextPlate);
        plateBar.Children.Add(addPlate);
        plateBar.Children.Add(delPlate);
        Grid.SetRow(plateBar, 4);
        grid.Children.Add(plateBar);

        var procLabel = new TextBlock { Text = "Processes", FontWeight = FontWeight.SemiBold, Margin = new Thickness(0, 4, 0, 0) };
        Grid.SetRow(procLabel, 5);
        grid.Children.Add(procLabel);

        _processList = new ListBox
        {
            Background = Brushes2.From(AppColors.PanelAlt),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(1),
            MinHeight = 100,
        };
        _processList.SelectionChanged += (_, _) => OnProcessRowChanged();
        _processList.DoubleTapped += (_, _) => _ = OnEditProcessAsync();
        _processList.ContextFlyout = BuildProcessContextMenu();
        _processList.ContextRequested += (s, e) =>
        {
            if (e.TryGetPosition(_processList, out Point pos))
            {
                var hit = _processList.InputHitTest(pos) as Visual;
                var item = hit?.FindAncestorOfType<ListBoxItem>(includeSelf: true);
                if (item != null)
                {
                    int idx = _processList.IndexFromContainer(item);
                    if (idx >= 0) _processList.SelectedIndex = idx;
                }
            }
        };
        Grid.SetRow(_processList, 6);
        grid.Children.Add(_processList);

        var procBtns = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*"), RowDefinitions = new RowDefinitions("Auto,Auto,Auto"), ColumnSpacing = 5, RowSpacing = 5 };
        var addProcBtn = SmallBtn("Add...", () => _ = OnAddProcessAsync());
        var dupProcBtn = SmallBtn("Duplicate", OnDuplicateProcess);
        var remProcBtn = SmallBtn("Remove", () => _ = OnRemoveProcessAsync());
        var editProcBtn = SmallBtn("Edit Process...", () => _ = OnEditProcessAsync());
        var zBtn = SmallBtn("Z-Contour...", () => _ = OnEditZContourAsync());
        Grid.SetColumn(dupProcBtn, 1);
        Grid.SetRow(remProcBtn, 1);
        Grid.SetRow(editProcBtn, 1);
        Grid.SetColumn(editProcBtn, 1);
        Grid.SetRow(zBtn, 2);
        Grid.SetColumnSpan(zBtn, 2);
        procBtns.Children.Add(addProcBtn);
        procBtns.Children.Add(dupProcBtn);
        procBtns.Children.Add(remProcBtn);
        procBtns.Children.Add(editProcBtn);
        procBtns.Children.Add(zBtn);
        Grid.SetRow(procBtns, 7);
        grid.Children.Add(procBtns);

        return new Border
        {
            Width = 285,
            Background = Brushes2.From(AppColors.Panel),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(0, 0, 1, 0),
            Child = grid,
        };
    }
}
