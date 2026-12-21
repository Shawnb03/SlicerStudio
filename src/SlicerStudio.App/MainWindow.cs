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
    private bool _busy;
    private readonly List<Control> _busyControls = new();
    private int _lastScaleEdited = -1;

    public string LastError { get; private set; } = "";
    public bool PreviewMode => _previewMode;
    public bool IsBusy => _busy;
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
        _busyControls.Add(menuBar);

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

        // Controls that edits go through. They are disabled while a slice runs on the worker.
        _busyControls.Add(left);
        _busyControls.Add(right);
        _busyControls.Add(toolbar);
        _busyControls.Add(_viewport);
        _busyControls.Add(_previewPanel);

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
}
