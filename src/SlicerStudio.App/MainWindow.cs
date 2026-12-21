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
    private readonly WorkSession _session = new();
    private int _selected = -1;
    private bool _previewMode;
    private int _currentLayer;
    private int _moveLimit = -1;
    private int _movesPerTick = 10;
    private readonly DispatcherTimer _playTimer;

    private Viewport _viewport = null!;
    private Control _previewPanel = null!;
    private ToggleButton _playBtn = null!;
    private Slider _layerSlider = null!;
    private Slider _speedSlider = null!;
    private TextBlock _layerLabel = null!;
    private TextBlock _speedLabel = null!;
    private TextBlock _statsLabel = null!;
    private TextBlock _statusText = null!;
    private TextBlock _measureLabel = null!;
    private TextBlock _cursorLabel = null!;
    private TextBlock _modelInfo = null!;
    private readonly NumericUpDown[] _pos = new NumericUpDown[3];
    private readonly NumericUpDown[] _rot = new NumericUpDown[3];
    private readonly NumericUpDown[] _scale = new NumericUpDown[3];
    private CheckBox _uniform = null!;
    private CheckBox _showModelCheck = null!;
    private Button _overridesBtn = null!;
    private ListBox _modelsList = null!;
    private ListBox _processList = null!;
    private readonly List<CheckBox> _legendChecks = new();
    private ToggleButton _actSelect = null!;
    private ToggleButton _actMove = null!;
    private ToggleButton _actMeasure = null!;
    private ToggleButton _actPreview = null!;
    private readonly List<ModelRow> _modelRows = new();
    private readonly List<SessionSnapshot> _undoStack = new();
    private readonly List<SessionSnapshot> _redoStack = new();
    private TextBlock _plateLabel = null!;
    private bool _overhangHeat;

    private bool _updatingLists, _updatingPanel, _updatingLegend, _updatingTools, _updatingSlider, _updatingPlay;
    private int _lastScaleEdited = -1;

    public string LastError { get; private set; } = "";
    public bool PreviewMode => _previewMode;
    public WorkSession Session => _session;
    public int LayerCount => _session.LayerCount;

    private sealed class ModelRow
    {
        public bool Visible;
        public string Text = "";
        public string Tip = "";
    }

    public MainWindow()
    {
        Title = "SlicerStudio";
        Width = 1500;
        Height = 950;
        MinWidth = 1120;
        MinHeight = 700;
        WindowStartupLocation = WindowStartupLocation.CenterScreen;
        Background = Brushes2.From(AppColors.Window);

        BuildUi();
        _playTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(40) };
        _playTimer.Tick += (_, _) => OnPlayTick();
        Closed += (_, _) => _playTimer.Stop();

        RefreshProcessesList();
        RefreshModelsList();
        RefreshPlateLabel();
        ApplyBedFromActiveProcess();
        UpdateTransformPanel();
        UpdateTitle();
        Status("Ready. Import an STL, OBJ or 3MF model to start.");
    }

    // ---------------------------------------------------------------------------------------
    // Layout construction
    // ---------------------------------------------------------------------------------------

    private void BuildUi()
    {
        var root = new DockPanel();

        var menuBar = BuildMenuBar();
        DockPanel.SetDock(menuBar, Dock.Top);
        root.Children.Add(menuBar);

        var status = BuildStatusBar();
        DockPanel.SetDock(status, Dock.Bottom);
        root.Children.Add(status);

        var left = BuildLeftPanel();
        DockPanel.SetDock(left, Dock.Left);
        root.Children.Add(left);

        var right = BuildRightPanel();
        DockPanel.SetDock(right, Dock.Right);
        root.Children.Add(right);

        var toolbar = BuildToolBar();
        DockPanel.SetDock(toolbar, Dock.Right);
        root.Children.Add(toolbar);

        var center = new Grid { RowDefinitions = new RowDefinitions("*,Auto") };
        _viewport = new Viewport();
        _viewport.SetObjects(_session.Objects);
        _viewport.SetBed(new Vec3(_session.ActiveProcessObj.Settings.bedSizeX, _session.ActiveProcessObj.Settings.bedSizeY, _session.ActiveProcessObj.Settings.bedSizeZ));
        _viewport.ObjectPicked += OnObjectPicked;
        _viewport.ObjectMoved += OnObjectMovedByDrag;
        _viewport.MeasureChanged += OnMeasureText;
        _viewport.CursorPosition += text => _cursorLabel.Text = text + "  ";
        _viewport.PaintStrokeStarting += PushUndo;
        _viewport.PaintChanged += OnPaintChanged;
        center.Children.Add(_viewport);
        _previewPanel = BuildPreviewPanel();
        Grid.SetRow(_previewPanel, 1);
        center.Children.Add(_previewPanel);
        _previewPanel.IsVisible = false;
        root.Children.Add(center);

        Content = root;
    }

    private static MenuItem Mi(string header, string? gesture, Action action)
    {
        var mi = new MenuItem { Header = header };
        if (gesture != null) mi.InputGesture = KeyGesture.Parse(gesture);
        mi.Click += (_, _) => action();
        return mi;
    }

    private Button MenuButton(string label, params object[] items)
    {
        var flyout = new MenuFlyout();
        foreach (var it in items) flyout.Items.Add(it);
        var btn = new Button
        {
            Content = label,
            Background = Brushes.Transparent,
            BorderThickness = new Thickness(0),
            Padding = new Thickness(10, 4),
            CornerRadius = new CornerRadius(0),
        };
        btn.Click += (_, _) => flyout.ShowAt(btn);
        return btn;
    }

    private static object Sep() => new Border { Height = 1, Background = Brushes2.From(AppColors.Border), Margin = new Thickness(4, 3) };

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
        Grid.SetRow(_processList, 6);
        grid.Children.Add(_processList);

        var procBtns = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*"), RowDefinitions = new RowDefinitions("Auto,Auto,Auto"), ColumnSpacing = 5, RowSpacing = 5 };
        var addProcBtn = SmallBtn("Add...", () => _ = OnAddProcessAsync());
        var dupProcBtn = SmallBtn("Duplicate", OnDuplicateProcess);
        var remProcBtn = SmallBtn("Remove", () => _ = OnRemoveProcessAsync());
        var editProcBtn = SmallBtn("Edit Settings...", () => _ = OnEditProcessAsync());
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

    private void RecheckIfActive(ToggleButton btn, ViewTool tool)
    {
        if (_viewport.Tool != tool) return;
        _updatingTools = true;
        btn.IsChecked = true;
        _updatingTools = false;
    }

    private void RefreshModelsList()
    {
        _updatingLists = true;
        _modelRows.Clear();
        foreach (var o in _session.Objects)
        {
            string procName = o.ProcessIndex >= 0 && o.ProcessIndex < _session.Processes.Count
                ? _session.Processes[o.ProcessIndex].Name
                : "active process";
            _modelRows.Add(new ModelRow
            {
                Visible = o.Visible,
                Text = $"{o.Name}  [{procName}]{(o.Overrides.IsEmpty ? "" : " *")}{(o.Modifiers.Count > 0 ? $" +{o.Modifiers.Count} mod" : "")}",
                Tip = string.IsNullOrEmpty(o.FilePath) ? o.Name : o.FilePath,
            });
        }
        _modelsList.ItemsSource = null;
        _modelsList.ItemsSource = _modelRows;
        _modelsList.SelectedIndex = _selected >= 0 && _selected < _modelRows.Count ? _selected : -1;
        _updatingLists = false;
    }

    private void RefreshProcessesList()
    {
        _updatingLists = true;
        _processList.ItemsSource = null;
        _processList.ItemsSource = _session.Processes.Select(p => p.Name).ToList();
        _processList.SelectedIndex = _session.ActiveProcess >= 0 && _session.ActiveProcess < _session.Processes.Count ? _session.ActiveProcess : -1;
        _updatingLists = false;
    }

    private void UpdateTransformPanel()
    {
        _updatingPanel = true;
        bool has = _selected >= 0 && _selected < _session.Objects.Count;
        if (has)
        {
            SceneObject o = _session.Objects[_selected];
            for (int k = 0; k < 3; ++k)
            {
                _pos[k].Value = (decimal)o.Position[k];
                _rot[k].Value = (decimal)o.Rotation[k];
                _scale[k].Value = (decimal)(o.Scale[k] * 100.0);
                _pos[k].IsEnabled = true;
                _rot[k].IsEnabled = true;
                _scale[k].IsEnabled = true;
            }
            _overridesBtn.IsEnabled = true;
        }
        else
        {
            for (int k = 0; k < 3; ++k)
            {
                _pos[k].IsEnabled = false;
                _rot[k].IsEnabled = false;
                _scale[k].IsEnabled = false;
            }
            _overridesBtn.IsEnabled = false;
        }
        _updatingPanel = false;
        UpdateModelInfo();
    }

    private void UpdateModelInfo()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count)
        {
            _modelInfo.Text = "No model selected.";
            return;
        }
        SceneObject o = _session.Objects[_selected];
        Vec3 sz = o.WorldBounds().Size;
        string text = string.Format(CultureInfo.InvariantCulture, "{0}\nSize: {1:0.0} x {2:0.0} x {3:0.0} mm   Triangles: {4}",
            o.Name, sz.X, sz.Y, sz.Z, o.Mesh.Triangles.Count);
        if (!o.Overrides.IsEmpty) text += $"\nPer-object overrides: {o.Overrides.Count} setting(s)";
        _modelInfo.Text = text;
    }

    private void ApplyBedFromActiveProcess()
    {
        Settings s = _session.ActiveProcessObj.Settings;
        _viewport.SetBed(new Vec3(s.bedSizeX, s.bedSizeY, s.bedSizeZ));
    }

    private void SyncViewportFeatures()
    {
        _updatingLegend = true;
        int ci = 0;
        for (int f = 0; f < (int)Feature.Count; ++f)
        {
            bool on = ci < _legendChecks.Count && _legendChecks[ci].IsChecked == true;
            _viewport.SetFeatureVisible((Feature)f, on);
            ++ci;
        }
        _updatingLegend = false;
    }

    private void InvalidateSlice()
    {
        if (_session.HasResult || _previewMode)
        {
            _session.Result = null;
            if (_previewMode)
            {
                ExitPreviewMode();
                Status("Model or settings changed. Press Slice (F6) to refresh the preview.");
            }
        }
        UpdateTitle();
    }

    private void UpdateTitle()
    {
        string name = string.IsNullOrEmpty(_session.ProjectPath) ? "Untitled" : Path.GetFileName(_session.ProjectPath);
        string title = $"SlicerStudio {Slicer.Version} - {name}{(_session.Modified ? " *" : "")}";
        if (_previewMode) title += " [Preview]";
        Title = title;
    }

    // ---------------------------------------------------------------------------------------
    // Model operations
    // ---------------------------------------------------------------------------------------

    /// <summary>Scriptable: loads a model and selects it.</summary>
    public bool LoadModel(string path, bool select = true)
    {
        LastError = "";
        PushUndo();
        bool repair = _session.ActiveProcessObj.Settings.GetBool("repairOnImport");
        SceneObject? o = _session.LoadModel(path, repair);
        if (o == null)
        {
            LastError = _session.LastError;
            return false;
        }
        if (select)
        {
            _selected = _session.Objects.Count - 1;
            _viewport.SetSelected(_selected);
        }
        if (_session.Objects.Count == 1) _viewport.FrameBounds(o.WorldBounds());
        RefreshModelsList();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();

        Settings s = _session.ActiveProcessObj.Settings;
        Aabb b = o.Mesh.Bounds();
        Vec3 sz = b.Size;
        if (sz.X > s.bedSizeX || sz.Y > s.bedSizeY || sz.Z > s.bedSizeZ)
        {
            Status(string.Format(CultureInfo.InvariantCulture,
                "Loaded {0}. Note: the model ({1:0.0} x {2:0.0} x {3:0.0} mm) is larger than the bed ({4:0} x {5:0} x {6:0} mm). Use Scale or Cut to fit it.",
                Path.GetFileName(path), sz.X, sz.Y, sz.Z, s.bedSizeX, s.bedSizeY, s.bedSizeZ));
        }
        else
        {
            Status(string.Format(CultureInfo.InvariantCulture, "Loaded {0} ({1} triangles, {2:0.0} x {3:0.0} x {4:0.0} mm).",
                Path.GetFileName(path), o.Mesh.Triangles.Count, sz.X, sz.Y, sz.Z));
        }
        return true;
    }

    private async Task OnImportModelAsync()
    {
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Import Model",
            AllowMultiple = true,
            FileTypeFilter = new[]
            {
                new FilePickerFileType("3D Models") { Patterns = new[] { "*.stl", "*.obj", "*.3mf" } },
                new FilePickerFileType("STL") { Patterns = new[] { "*.stl" } },
                new FilePickerFileType("OBJ") { Patterns = new[] { "*.obj" } },
                new FilePickerFileType("3MF") { Patterns = new[] { "*.3mf" } },
                new FilePickerFileType("All files") { Patterns = new[] { "*" } },
            },
        });
        foreach (var f in files)
        {
            string? path = f.TryGetLocalPath();
            if (path == null) continue;
            if (!LoadModel(path)) await AppDialogs.Info(this, "Import Model", LastError);
        }
    }

    private void OnObjectPicked(int index)
    {
        if (index < 0 || index >= _session.Objects.Count)
        {
            _selected = -1;
            _viewport.SetSelected(-1);
            _updatingLists = true;
            _modelsList.SelectedIndex = -1;
            _updatingLists = false;
            UpdateTransformPanel();
            return;
        }
        _selected = index;
        _viewport.SetSelected(index);
        _updatingLists = true;
        _modelsList.SelectedIndex = index;
        _updatingLists = false;
        UpdateTransformPanel();
    }

    private void OnModelRowChanged()
    {
        if (_updatingLists) return;
        int row = _modelsList.SelectedIndex;
        _selected = row >= 0 && row < _session.Objects.Count ? row : -1;
        _viewport.SetSelected(_selected);
        UpdateTransformPanel();
    }

    private void OnObjectMovedByDrag()
    {
        UpdateTransformPanel();
        InvalidateSlice();
        UpdateModelInfo();
    }

    private void OnTransformEdited()
    {
        if (_updatingPanel || _selected < 0 || _selected >= _session.Objects.Count) return;
        PushUndo();
        SceneObject o = _session.Objects[_selected];
        o.Position = new Vec3((double)(_pos[0].Value ?? 0m), (double)(_pos[1].Value ?? 0m), (double)(_pos[2].Value ?? 0m));
        o.Rotation = new Vec3((double)(_rot[0].Value ?? 0m), (double)(_rot[1].Value ?? 0m), (double)(_rot[2].Value ?? 0m));
        Vec3 oldScale = o.Scale;
        var ns = new Vec3(
            (double)(_scale[0].Value ?? 100m) / 100.0,
            (double)(_scale[1].Value ?? 100m) / 100.0,
            (double)(_scale[2].Value ?? 100m) / 100.0);
        if (_uniform.IsChecked == true && _lastScaleEdited >= 0 && oldScale[_lastScaleEdited] > 1e-9)
        {
            double factor = ns[_lastScaleEdited] / oldScale[_lastScaleEdited];
            ns = new Vec3(oldScale.X * factor, oldScale.Y * factor, oldScale.Z * factor);
            ns[_lastScaleEdited] = (double)(_scale[_lastScaleEdited].Value ?? 100m) / 100.0;
        }
        o.Scale = ns;
        _updatingPanel = true;
        for (int k = 0; k < 3; ++k) _scale[k].Value = (decimal)(ns[k] * 100.0);
        _updatingPanel = false;
        InvalidateSlice();
        UpdateModelInfo();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }

    private void OnPlaceOnBed()
    {
        PushUndo();
        if (_selected >= 0 && _selected < _session.Objects.Count)
        {
            _session.Objects[_selected].PlaceOnBed();
        }
        else
        {
            foreach (var o in _session.Objects) o.PlaceOnBed();
        }
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
        Status("Placed on bed.");
    }

    private void OnCenterOnBed()
    {
        if (_selected < 0 || _selected >= _session.Objects.Count) return;
        PushUndo();
        _session.Objects[_selected].CenterOnBed();
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }

    private void OnCenterArrange()
    {
        var vis = new List<SceneObject>();
        foreach (var o in _session.Objects)
            if (o.Visible && o.PlateIndex == _session.ActivePlate) vis.Add(o);
        if (vis.Count == 0) return;
        PushUndo();
        foreach (var o in vis) o.PlaceOnBed();
        if (vis.Count == 1)
        {
            vis[0].CenterOnBed();
            Status("Centred the model on the bed.");
        }
        else
        {
            // Real nesting: rotation (0/90/180/270) and shelf packing (see Arranger).
            List<Arranger.Placement> placed = _session.ArrangeObjects(5.0);
            Status("Nested " + Arranger.Describe(placed, _session.ActiveProcessObj.Settings.bedSizeX, _session.ActiveProcessObj.Settings.bedSizeY) + ".");
        }
        UpdateTransformPanel();
        InvalidateSlice();
        _viewport.InvalidateVisual();
        _session.Modified = true;
        UpdateTitle();
    }
}
