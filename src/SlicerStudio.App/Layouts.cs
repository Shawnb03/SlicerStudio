// SlicerStudio - layout comparison view: Simplify3D 6.0, PrusaSlicer, OrcaSlicer and SlicerStudio side by side
// SPDX-License-Identifier: AGPL-3.0-or-later
using System.Collections.Generic;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using SlicerStudio.Core;

namespace SlicerStudio.App;

public sealed class LayoutCompareWindow : Window
{
    private sealed class LayoutSpec
    {
        public string Title = "";
        public string Style = "";
        public (double L, double T, double W, double H, Color C, string Label)[] Boxes = System.Array.Empty<(double, double, double, double, Color, string)>();
        public string[] Facts = System.Array.Empty<string>();
        public string Mapping = "";
    }

    private static Color C(string hex) => Color.Parse(hex);

    public LayoutCompareWindow()
    {
        Title = "Compare Reference Layouts - Simplify3D 6.0, PrusaSlicer, OrcaSlicer, SlicerStudio";
        Width = 1360;
        Height = 860;
        MinWidth = 980;
        MinHeight = 640;
        WindowStartupLocation = WindowStartupLocation.CenterScreen;
        Background = Brushes2.From(AppColors.Window);

        var specs = new List<LayoutSpec>
        {
            new()
            {
                Title = "Simplify3D 6.0",
                Style = "Layout target: model list top left, process list bottom left, right toolbar and settings panel.",
                Boxes = new[]
                {
                    (0.0, 0.0, 240.0, 20.0, C("#3a4150"), "Menu: File Edit View Mesh Tools Help"),
                    (0.0, 22.0, 74.0, 118.0, C("#2f5d8a"), "Models\nlist"),
                    (0.0, 142.0, 74.0, 98.0, C("#2f6f7a"), "Processes\nlist"),
                    (76.0, 22.0, 104.0, 218.0, C("#22314a"), "Build plate\n(preview:\nlayer + speed\nsliders below)"),
                    (182.0, 22.0, 26.0, 218.0, C("#4a5466"), "Tool\nbar"),
                    (210.0, 22.0, 30.0, 218.0, C("#3a4256"), "Model /\nprocess\nsettings"),
                },
                Facts = new[]
                {
                    "Process list with named profiles; per-model process assignment.",
                    "Right toolbar: Import, Select, Move, Scale, Rotate, Mirror, Cut, Place on Bed, Measure, Slice, Preview.",
                    "Preview: layer slider, speed slider, feature legend, play button.",
                    "6.0 adds tree / fan / gusset supports, support editing in the view, overhang heatmap, machine simulation, network printing, up to 16 tools.",
                },
                Mapping = "SlicerStudio follows this layout. 6.0-only items (fan/gusset supports, in-view support editing, machine simulation, network printing, 16 tools) are still missing.",
            },
            new()
            {
                Title = "PrusaSlicer",
                Style = "Tabbed workspace: Plater tab on top, settings tabs on the right.",
                Boxes = new[]
                {
                    (0.0, 0.0, 240.0, 20.0, C("#3a4150"), "Tabs: Plater | Print Settings | Filament | Printer"),
                    (0.0, 22.0, 74.0, 120.0, C("#2f5d8a"), "Object list\n+ Add / Delete\n/ Arrange"),
                    (0.0, 144.0, 74.0, 96.0, C("#2f6f7a"), "Object\nmanipulation\n(rotate, scale,\nplace on face)"),
                    (76.0, 22.0, 104.0, 152.0, C("#22314a"), "3D plate\n(mouse select,\nseam painting,\nsupport painting)"),
                    (76.0, 176.0, 104.0, 64.0, C("#2a3346"), "Preview with\nlayer + vertical\nslider, legend"),
                    (182.0, 22.0, 58.0, 218.0, C("#3a4256"), "Layer height,\nInfill, Support,\nSpeed, Infill,\nFilament,\nPrinter, Notes"),
                },
                Facts = new[]
                {
                    "Settings live in tabs on the right, with a search box and expert / simple switch.",
                    "Per-object settings, modifiers, height ranges, support and seam painting, cut tool, measurement.",
                    "Filament and printer profiles are separate libraries.",
                    "Arrange (auto-placement), place on face, variable layer height editor in the preview.",
                },
                Mapping = "SlicerStudio has per-object overrides, modifier volumes, Z ranges, seam/support painting, a cut tool, measurement, arrange and printer/filament profiles. Missing: place on face, per-layer height editor in the preview, profile libraries, support blockers painted on the bed with full Prusa behaviour.",
            },
            new()
            {
                Title = "OrcaSlicer",
                Style = "Tabbed workspace like PrusaSlicer with a combined process/filament/printer bar and a calibration menu.",
                Boxes = new[]
                {
                    (0.0, 0.0, 240.0, 20.0, C("#3a4150"), "Tabs: Prepare | Preview | Device | Project | Calibration"),
                    (0.0, 22.0, 56.0, 218.0, C("#2f5d8a"), "Object\nlist,\nAdd,\nAuto\norient,\nArrange"),
                    (58.0, 22.0, 90.0, 152.0, C("#22314a"), "3D plate\n+\nseam / support /\nheight painting"),
                    (58.0, 176.0, 90.0, 64.0, C("#2a3346"), "Preview:\nlayer slider,\nhorizontal + vertical\nmove slider"),
                    (150.0, 22.0, 90.0, 218.0, C("#3a4256"), "Process,\nFilament,\nPrinter,\nSupport,\nSpeed,\nCalibration"),
                },
                Facts = new[]
                {
                    "Process, filament and printer selectors on one bar; many printer profiles.",
                    "Organic / Tree Slim / Strong / Hybrid supports, clean walls, scarf seam, fuzzy skin, ironing.",
                    "Calibration tools (flow, pressure advance, temperature, retraction, tolerance).",
                    "Multi-plate projects, per-object and per-feature settings, pressure advance and input shaping.",
                },
                Mapping = "SlicerStudio has tree organic/slim, grid and snug supports, scarf joints, fuzzy skin, ironing, gap fill, variable-width walls, multi-plate projects and 9 infill patterns. Missing: the calibration suite, printer profile library, per-feature overrides and Arachne-grade wall quality.",
            },
            new()
            {
                Title = "SlicerStudio (this app)",
                Style = "Simplify3D-style layout in Avalonia, C# / .NET 10. Extras: Z-axis contouring, tree supports, modifier volumes.",
                Boxes = new[]
                {
                    (0.0, 0.0, 240.0, 20.0, C("#3a4150"), "Menu: File Edit View Mesh Tools Help"),
                    (0.0, 22.0, 74.0, 108.0, C("#2f5d8a"), "Models list\n+ plate bar\n(Plate 1/1)"),
                    (0.0, 132.0, 74.0, 108.0, C("#2f6f7a"), "Processes\nlist\n+ Z-Contour"),
                    (76.0, 22.0, 104.0, 168.0, C("#22314a"), "Build plate\n(Prepare: heatmap,\npaint tools)\n(Preview: layer\n+ speed sliders)"),
                    (76.0, 192.0, 104.0, 48.0, C("#2a3346"), "Stats + legend\n(feature checkboxes)"),
                    (182.0, 22.0, 26.0, 218.0, C("#4a5466"), "Tool\nbar"),
                    (210.0, 22.0, 30.0, 218.0, C("#3a4256"), "Model\nSettings\n+ quick\nbuttons"),
                },
                Facts = new[]
                {
                    "Same workflow as Simplify3D: model list, process list, right toolbar, Model Settings panel, preview panel.",
                    "Printer and filament profiles (JSON), undo/redo, keyboard shortcuts, per-object overrides, Z ranges.",
                    "Extra: Z-axis contouring (auto or profile), tree organic / slim supports, modifier volumes, support and seam painting.",
                    "Duet RRF 3 default G-code; Marlin 2, Klipper, Smoothieware, Repetier and OctoPrint flavours.",
                },
                Mapping = "Independent engine and UI. Not built with OrcaSlicer; see docs/feature-comparison.md and docs/orca-engine-notes.md for the gaps.",
            },
        };

        var grid = new Grid
        {
            ColumnDefinitions = new ColumnDefinitions("*,*,*,*"),
            ColumnSpacing = 10,
            Margin = new Thickness(10),
        };
        for (int i = 0; i < specs.Count; ++i)
        {
            var col = new ScrollViewer { Content = BuildColumn(specs[i]), HorizontalScrollBarVisibility = Avalonia.Controls.Primitives.ScrollBarVisibility.Disabled };
            Grid.SetColumn(col, i);
            grid.Children.Add(col);
        }
        var root = new DockPanel();
        var header = new TextBlock
        {
            Text = "Reference layouts: Simplify3D 6.0, PrusaSlicer and OrcaSlicer compared with SlicerStudio",
            FontSize = 15,
            FontWeight = FontWeight.Bold,
            Margin = new Thickness(12, 10, 12, 0),
        };
        DockPanel.SetDock(header, Dock.Top);
        root.Children.Add(header);
        var note = new TextBlock
        {
            Text = "Schematics show where the main panels sit. The notes list what each reference has and how SlicerStudio maps to it. Panel colours: models, processes, viewport, preview, toolbar, settings.",
            Foreground = Brushes2.From(AppColors.TextDim),
            TextWrapping = TextWrapping.Wrap,
            Margin = new Thickness(12, 4, 12, 2),
        };
        DockPanel.SetDock(note, Dock.Top);
        root.Children.Add(note);
        root.Children.Add(grid);
        Content = root;
    }

    private static Control BuildColumn(LayoutSpec spec)
    {
        var panel = new StackPanel { Spacing = 6 };
        panel.Children.Add(new TextBlock { Text = spec.Title, FontSize = 14, FontWeight = FontWeight.Bold });
        panel.Children.Add(new TextBlock { Text = spec.Style, FontSize = 11, Foreground = Brushes2.From(AppColors.TextDim), TextWrapping = TextWrapping.Wrap });

        var canvas = new Canvas
        {
            Width = 240,
            Height = 240,
            Background = new SolidColorBrush(Color.Parse("#1a1d24")),
            HorizontalAlignment = HorizontalAlignment.Left,
        };
        foreach (var b in spec.Boxes)
        {
            var border = new Border
            {
                Width = b.W,
                Height = b.H,
                Background = new SolidColorBrush(b.C),
                BorderBrush = new SolidColorBrush(Color.Parse("#4a5466")),
                BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(2),
                Padding = new Thickness(2),
                Child = new TextBlock
                {
                    Text = b.Label,
                    FontSize = 8,
                    Foreground = Brushes2.From(Color.Parse("#e4e9f0")),
                    TextWrapping = TextWrapping.Wrap,
                },
            };
            Canvas.SetLeft(border, b.L);
            Canvas.SetTop(border, b.T);
            canvas.Children.Add(border);
        }
        panel.Children.Add(canvas);
        foreach (string f in spec.Facts)
        {
            panel.Children.Add(new TextBlock
            {
                Text = "- " + f,
                FontSize = 11,
                Foreground = Brushes2.From(AppColors.Text),
                TextWrapping = TextWrapping.Wrap,
            });
        }
        panel.Children.Add(new Border
        {
            Background = Brushes2.From(AppColors.PanelAlt),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(4),
            Padding = new Thickness(6),
            Child = new TextBlock
            {
                Text = "SlicerStudio: " + spec.Mapping,
                FontSize = 11,
                Foreground = Brushes2.From(AppColors.TextDim),
                TextWrapping = TextWrapping.Wrap,
            },
        });
        return new Border
        {
            Background = Brushes2.From(AppColors.Panel),
            BorderBrush = Brushes2.From(AppColors.Border),
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(6),
            Padding = new Thickness(8),
            Child = panel,
        };
    }
}
