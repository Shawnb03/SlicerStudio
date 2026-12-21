// SlicerStudio - Avalonia application object (dark theme, shared brushes)
// SPDX-License-Identifier: AGPL-3.0-or-later
using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Media;
using Avalonia.Styling;
using Avalonia.Themes.Fluent;
using SlicerStudio.Core;

namespace SlicerStudio.App;

public static class AppColors
{
    public static readonly Color Window = Color.Parse("#1f232b");
    public static readonly Color Panel = Color.Parse("#262b34");
    public static readonly Color PanelAlt = Color.Parse("#1c1f26");
    public static readonly Color Border = Color.Parse("#343b47");
    public static readonly Color Text = Color.Parse("#e4e9f0");
    public static readonly Color TextDim = Color.Parse("#9aa6b8");
    public static readonly Color Accent = Color.Parse("#3a78d2");
    public static readonly Color AccentHover = Color.Parse("#4a88e2");
    public static readonly Color Button = Color.Parse("#343a46");
    public static readonly Color ButtonHover = Color.Parse("#3f4756");
}

public static class Brushes2
{
    public static IBrush From(Color c) => new SolidColorBrush(c);
    public static IBrush From(string hex) => new SolidColorBrush(Color.Parse(hex));
}

public sealed class App : Application
{
    public override void Initialize()
    {
        RequestedThemeVariant = ThemeVariant.Dark;
        Styles.Add(new FluentTheme());
        var r = Resources;
        IBrush B(string hex) => Brushes2.From(hex);
        r["ButtonBackground"] = B("#343a46");
        r["ButtonBackgroundPointerOver"] = B("#3f4756");
        r["ButtonBackgroundPressed"] = B("#2c323c");
        r["ButtonForeground"] = B("#e4e9f0");
        r["ButtonForegroundPointerOver"] = B("#ffffff");
        r["ButtonForegroundPressed"] = B("#ffffff");
        r["ButtonBorderBrush"] = B("#3d4553");
        r["ButtonBorderBrushPointerOver"] = B("#55617a");
        r["ButtonBackgroundChecked"] = B("#3a78d2");
        r["ButtonBackgroundCheckedPointerOver"] = B("#4a88e2");
        r["ButtonForegroundChecked"] = B("#ffffff");
        r["ButtonForegroundCheckedPointerOver"] = B("#ffffff");
        r["ToggleButtonBackgroundChecked"] = B("#3a78d2");
        r["ToggleButtonBackgroundCheckedPointerOver"] = B("#4a88e2");
        r["ToggleButtonForegroundChecked"] = B("#ffffff");
        r["ToggleButtonForegroundCheckedPointerOver"] = B("#ffffff");
        r["ComboBoxBackground"] = B("#2a303a");
        r["TextControlBackground"] = B("#2a303a");
        r["NumericUpDownBackground"] = B("#2a303a");
        r["WindowBackground"] = B("#1f232b");
        r["TabItemHeaderForegroundSelected"] = B("#ffffff");
        r["ToggleButtonBackground"] = B("#343a46");
        r["ToggleButtonBackgroundPointerOver"] = B("#3f4756");
        r["ToggleButtonBackgroundPressed"] = B("#2c323c");
        r["ToggleButtonForeground"] = B("#e4e9f0");
        r["ToggleButtonForegroundPointerOver"] = B("#ffffff");
        r["ToggleButtonForegroundPressed"] = B("#ffffff");
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            var w = new MainWindow();
            desktop.MainWindow = w;
            CliOptions? opts = Program.Cli;
            if (opts != null)
            {
                Settings settings = StarterProcesses.DefaultProcesses()[0].Settings;
                if (CliOptions.ApplyCommonOptions(settings, opts, out _)) w.ApplyProcessSettings(settings);
                if (!string.IsNullOrEmpty(opts.ModelPath)) w.LoadModel(opts.ModelPath);
                w.Opened += (_, _) =>
                {
                    if (opts.Preview && !string.IsNullOrEmpty(opts.ModelPath))
                        w.ShowPreviewAtLayer(opts.PreviewLayer ?? 1000000);
                };
            }
        }
        base.OnFrameworkInitializationCompleted();
    }
}
