// SlicerStudio - small vector icons drawn in code (no external assets)
// SPDX-License-Identifier: AGPL-3.0-or-later
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Shapes;
using Avalonia.Media;

namespace SlicerStudio.App;

/// <summary>Vector icons on a 48x48 grid. They are drawn with strokes in code.</summary>
public static class Icons
{
    private static readonly (string Name, string Data, bool Filled)[] Glyphs =
    {
        ("import", "M9,20 H39 V40 H9 Z M24,28 V8 M24,8 L16,16 M24,8 L32,16", false),
        ("select", "M16,9 L16,35 L22,29 L27,39 L31,37 L26,27 L34,26 Z", true),
        ("move", "M24,8 V40 M24,40 L17,33 M24,40 L31,33 M8,24 H40 M8,24 L15,17 M8,24 L15,31 M40,24 L33,17 M40,24 L33,31", false),
        ("scale", "M10,20 H28 V38 H10 Z M22,10 H38 V26 H22 Z M18,30 L36,18", false),
        ("rotate", "M38,24 A14,14 0 1 1 32,12 M32,12 L39,11 M32,12 L33,19", false),
        ("mirror", "M22,12 V36 H8 Z M26,12 V36 H40 Z M24,6 V42", false),
        ("cut", "M12,8 L32,32 M36,8 L16,32 M9.5,37 A4.5,4.5 0 1 0 18.5,37 A4.5,4.5 0 1 0 9.5,37 M29.5,37 A4.5,4.5 0 1 0 38.5,37 A4.5,4.5 0 1 0 29.5,37", false),
        ("bed", "M8,38 H40 M24,8 V30 M24,30 L16,22 M24,30 L32,22", false),
        ("measure", "M8,18 H40 V30 H8 Z M13,18 V25 M19,18 V25 M25,18 V25 M31,18 V25 M37,18 V25", false),
        ("slice", "M24,8 L40,12 L24,16 L8,12 Z M24,16 L40,20 L24,24 L8,20 Z M24,24 L40,28 L24,32 L8,28 Z M24,32 L40,36 L24,40 L8,36 Z", false),
        ("preview", "M24,8 L40,12 L24,16 L8,12 Z M24,16 L40,20 L24,24 L8,20 Z M24,24 L40,28 L24,32 L8,28 Z M24,32 L40,36 L24,40 L8,36 Z", false),
        ("export", "M8,14 H18 M8,14 V38 H34 V26 M24,24 L40,8 M40,8 H29 M40,8 V19", false),
        ("duet", "M10,34 H38 V16 H10 Z M14,16 V10 H34 V16 M16,22 H32 M16,27 H26 M6,38 H42", false),
        ("edit", "M10,38 L12,28 L32,8 L40,16 L20,36 Z M28,12 L36,20", false),
        ("delete", "M12,15 H36 M16,15 V39 H32 V15 M20,10 H28 M21,21 V33 M27,21 V33", false),
        ("duplicate", "M10,14 H28 V36 H10 Z M18,8 H38 V30 H18 Z", false),
        ("settings", "M24,17 A7,7 0 1 0 24,31 A7,7 0 1 0 24,17 M34,24 H40 M24,34 V40 M34,34 L38,38 M14,14 L10,10 M24,8 V14 M14,34 L10,38 M8,24 H14 M34,14 L38,10", false),
        ("open", "M8,36 V12 H20 L24,17 H40 V36 Z", false),
        ("save", "M10,10 H34 L38,14 V38 H10 Z M16,10 V22 H30 V10 M16,26 H32 V38 H16 Z", false),
        ("zcontour", "M10,14 H34 M10,22 H24 M10,30 H36 M10,38 H28 M42,40 V10 M42,10 L37,16 M42,10 L47,16", false),
        ("tree", "M24,40 V24 M24,24 L14,12 M24,24 L34,12 M24,24 L21,8 M24,24 L30,8", false),
        ("app", "M24,12 A12,12 0 1 0 24,36 A12,12 0 1 0 24,12", false),
    };

    public static Control Make(string name, double size = 22, IBrush? brush = null, double stroke = 2.6)
    {
        brush ??= Brushes2.From("#e8eef8");
        string? data = null;
        bool filled = false;
        foreach (var g in Glyphs)
            if (g.Name == name) { data = g.Data; filled = g.Filled; break; }
        data ??= "M24,12 A12,12 0 1 0 24,36 A12,12 0 1 0 24,12";
        var path = new Avalonia.Controls.Shapes.Path
        {
            Data = Geometry.Parse(data),
            Stroke = filled ? null : brush,
            StrokeThickness = stroke,
            StrokeLineCap = PenLineCap.Round,
            StrokeJoin = PenLineJoin.Round,
            Fill = filled ? brush : null,
        };
        return new Viewbox
        {
            Width = size,
            Height = size,
            Child = new Canvas { Width = 48, Height = 48, Children = { path } },
        };
    }
}
