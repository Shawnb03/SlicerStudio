// SlicerStudio - application entry point (GUI, headless CLI slicing, automated GUI self-test)
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Headless;
using Avalonia.Threading;
using SlicerStudio.Core;

namespace SlicerStudio.App;

public sealed class CliOptions
{
    public string? ModelPath;
    public bool Slice;
    public string? Output;
    public string? LayerHeight;
    public string? FirstLayerHeight;
    public string? Infill;
    public string? Pattern;
    public string? Supports;
    public string? ZContour;
    public string? Bed;
    public string? Nozzle;
    public string? Flavor;
    public string? Profile;
    public bool Heatmap;
    public bool Repair;
    public bool Preview;
    public int? PreviewLayer;
    public string? ScreenshotPath;
    public string? SelfTestPath;
    public bool Help;
    public bool Version;

    public static CliOptions Parse(string[] args)
    {
        var o = new CliOptions();
        for (int i = 0; i < args.Length; ++i)
        {
            string a = args[i];
            string? inline = null;
            int eq = a.IndexOf('=');
            if (a.StartsWith("--") && eq > 0)
            {
                inline = a.Substring(eq + 1);
                a = a.Substring(0, eq);
            }
            string? Next()
            {
                if (inline != null) return inline;
                if (i + 1 < args.Length) return args[++i];
                return null;
            }
            switch (a)
            {
                case "--slice": o.Slice = true; break;
                case "-o":
                case "--output": o.Output = Next(); break;
                case "--layer-height": o.LayerHeight = Next(); break;
                case "--first-layer-height": o.FirstLayerHeight = Next(); break;
                case "--infill": o.Infill = Next(); break;
                case "--pattern": o.Pattern = Next(); break;
                case "--supports": o.Supports = Next(); break;
                case "--z-contour": o.ZContour = Next(); break;
                case "--bed": o.Bed = Next(); break;
                case "--nozzle": o.Nozzle = Next(); break;
                case "--flavor":
                case "--flavour": o.Flavor = Next(); break;
                case "--profile": o.Profile = Next(); break;
                case "--heatmap": o.Heatmap = true; break;
                case "--repair": o.Repair = true; break;
                case "--preview": o.Preview = true; break;
                case "--preview-layer":
                    if (int.TryParse(Next(), NumberStyles.Integer, CultureInfo.InvariantCulture, out int pl)) o.PreviewLayer = pl;
                    break;
                case "--screenshot": o.ScreenshotPath = Next(); break;
                case "--self-test": o.SelfTestPath = Next(); break;
                case "-h":
                case "--help": o.Help = true; break;
                case "-v":
                case "--version": o.Version = true; break;
                default:
                    if (!a.StartsWith("-") && o.ModelPath == null) o.ModelPath = a;
                    break;
            }
        }
        return o;
    }

    /// <summary>Applies the common command line options to a settings profile. Returns false on a bad value.</summary>
    public static bool ApplyCommonOptions(Settings s, CliOptions o, out string error)
    {
        error = "";
        static bool D(string? text, out double v) =>
            double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out v);
        if (o.LayerHeight != null)
        {
            if (!D(o.LayerHeight, out double lh)) { error = $"Bad --layer-height value '{o.LayerHeight}'"; return false; }
            s.layerHeight = lh;
            if (o.FirstLayerHeight == null) s.firstLayerHeight = Math.Max(lh, 0.2);
        }
        if (o.FirstLayerHeight != null)
        {
            if (!D(o.FirstLayerHeight, out double flh)) { error = $"Bad --first-layer-height value '{o.FirstLayerHeight}'"; return false; }
            s.firstLayerHeight = flh;
        }
        if (o.Infill != null)
        {
            if (!D(o.Infill, out double inf)) { error = $"Bad --infill value '{o.Infill}'"; return false; }
            s.infillDensity = inf;
        }
        if (o.Pattern != null)
        {
            string p = o.Pattern.ToLowerInvariant();
            if (p.StartsWith("rect")) s.infillPattern = 0;
            else if (p.StartsWith("grid")) s.infillPattern = 1;
            else if (p.StartsWith("tri")) s.infillPattern = 2;
            else if (p.StartsWith("conc")) s.infillPattern = 3;
            else if (p.StartsWith("gyr")) s.infillPattern = 4;
            else if (p.StartsWith("cub") && !p.StartsWith("ada")) s.infillPattern = 5;
            else if (p.StartsWith("honey") || p == "3d honeycomb") s.infillPattern = 6;
            else if (p.StartsWith("light")) s.infillPattern = 7;
            else if (p.StartsWith("ada")) s.infillPattern = 8;
            else { error = $"Unknown infill pattern '{o.Pattern}' (use rectilinear, grid, triangles, concentric, gyroid, cubic, honeycomb, lightning, adaptive)"; return false; }
        }
        if (o.Supports != null)
        {
            string v = o.Supports.ToLowerInvariant();
            if (v == "none" || v == "off" || v == "0") s.supportEnabled = 0.0;
            else if (v == "normal" || v == "grid" || v == "1") { s.supportEnabled = 1.0; s.supportType = 0.0; }
            else if (v == "snug" || v == "3") { s.supportEnabled = 1.0; s.supportType = 1.0; }
            else if (v == "tree" || v == "organic" || v == "2") { s.supportEnabled = 1.0; s.supportType = 2.0; }
            else if (v == "slim" || v == "tree slim" || v == "4") { s.supportEnabled = 1.0; s.supportType = 3.0; }
            else { error = $"Unknown supports value '{o.Supports}' (use none, grid, snug, tree, slim)"; return false; }
        }
        if (o.ZContour != null)
        {
            s.zContourEnabled = 1.0;
            s.zContourMode = 0.0;
            string v = o.ZContour.ToLowerInvariant();
            if (v == "off" || v == "0" || v == "false") s.zContourEnabled = 0.0;
            else if (v == "manual") s.zContourMode = 1.0;
        }
        if (o.Bed != null)
        {
            string[] parts = o.Bed.ToLowerInvariant().Split('x');
            if (parts.Length == 3 && D(parts[0], out double bx) && D(parts[1], out double by) && D(parts[2], out double bz))
            {
                s.bedSizeX = bx;
                s.bedSizeY = by;
                s.bedSizeZ = bz;
            }
            else { error = $"Bad --bed value '{o.Bed}' (use WxDxH, for example 370x250x270)"; return false; }
        }
        if (o.Nozzle != null)
        {
            if (!D(o.Nozzle, out double nd)) { error = $"Bad --nozzle value '{o.Nozzle}'"; return false; }
            s.nozzleDiameter = nd;
        }
        if (o.Flavor != null)
        {
            string v = o.Flavor.ToLowerInvariant();
            if (v == "duet" || v == "rrf" || v == "rrf3" || v == "duet rrf 3" || v == "reprapfirmware") s.gcodeFlavor = 0.0;
            else if (v == "marlin" || v == "marlin2" || v == "marlin 2") s.gcodeFlavor = 1.0;
            else if (v == "klipper") s.gcodeFlavor = 2.0;
            else if (v == "smoothie" || v == "smoothieware") s.gcodeFlavor = 3.0;
            else if (v == "repetier") s.gcodeFlavor = 4.0;
            else if (v == "octoprint") s.gcodeFlavor = 5.0;
            else { error = $"Unknown --flavor value '{o.Flavor}' (use duet, marlin, klipper, smoothie, repetier, octoprint)"; return false; }
        }
        if (o.Profile != null)
        {
            PrinterProfile? prof = PrinterProfile.Load(o.Profile);
            if (prof == null) { error = $"Cannot load printer profile '{o.Profile}'"; return false; }
            prof.ApplyTo(s);
        }
        return true;
    }
}

internal static class NativeConsole
{
    [DllImport("kernel32.dll")]
    private static extern bool AttachConsole(int processId);

    public static void TryAttach()
    {
        if (!OperatingSystem.IsWindows()) return;
        try { AttachConsole(-1); } catch (Exception) { }
    }
}

public static partial class Program
{
    public static CliOptions? Cli;

    private static readonly string HelpText =
        "SlicerStudio - desktop 3D printing slicer\n\n" +
        "Usage: SlicerStudio [model.stl|obj|3mf] [options]\n\n" +
        "  --slice                       Slice without a window and write G-code (use -o for the file)\n" +
        "  -o, --output <file>           G-code output file for --slice\n" +
        "  --layer-height <mm>           Layer height\n" +
        "  --first-layer-height <mm>     First layer height\n" +
        "  --infill <percent>            Infill density\n" +
        "  --pattern <name>              rectilinear | grid | triangles | concentric | gyroid | cubic | honeycomb | lightning | adaptive\n" +
        "  --supports <type>             none | grid | snug | tree (organic) | slim\n" +
        "  --z-contour <mode>            auto | manual | off\n" +
        "  --bed <WxDxH>                 Bed size in mm (default 370x250x270, Duet 3 6HC printer)\n" +
        "  --nozzle <mm>                 Nozzle diameter (default 0.4)\n" +
        "  --flavor <name>               duet (RRF 3, default) | marlin | klipper | smoothie | repetier | octoprint\n" +
        "  --profile <file.json>         Load a printer/filament profile\n" +
        "  --repair                      Repair the mesh (weld, fix normals, fill holes) before slicing\n" +
        "  --heatmap                     With --screenshot: show the overhang heatmap in Prepare mode\n" +
        "  --preview                     Open the window directly in preview mode\n" +
        "  --preview-layer <n>           Layer index to show in preview (default: top layer)\n" +
        "  --screenshot <file.png>       Save a window screenshot and exit (offscreen render)\n" +
        "  --self-test <report.txt>      Automated GUI workflow test (load, slice, export, project save/open, screenshots)\n" +
        "  -h, --help                    Show this help\n" +
        "  -v, --version                 Show the version\n";

    public static AppBuilder BuildAvaloniaApp() =>
        AppBuilder.Configure<App>()
            .UsePlatformDetect()
            .WithInterFont()
            .LogToTrace();

    private static int Main(string[] args)
    {
        // Keep logical core 0 for Windows; the app and its slicing workers use the other cores.
        CpuAffinity.ReserveSystemCore();
        CliOptions opts = CliOptions.Parse(args);
        if (opts.Slice || opts.SelfTestPath != null || opts.ScreenshotPath != null) NativeConsole.TryAttach();

        if (opts.Help)
        {
            Console.WriteLine(HelpText);
            return 0;
        }
        if (opts.Version)
        {
            Console.WriteLine("SlicerStudio " + Slicer.Version);
            return 0;
        }
        if (opts.Slice) return RunSlice(opts);
        if (opts.SelfTestPath != null || opts.ScreenshotPath != null)
        {
            // Offscreen render: works on any machine and on CI without a display.
            try
            {
                AppBuilder.Configure<App>()
                    .UseHeadless(new AvaloniaHeadlessPlatformOptions { UseHeadlessDrawing = false })
                    .WithInterFont()
                    .UseSkia()
                    .SetupWithoutStarting();
                return opts.SelfTestPath != null ? RunSelfTest(opts) : RunScreenshot(opts);
            }
            catch (Exception ex)
            {
                // Headless render failed: write the full exception so CI logs show the cause.
                Console.Error.WriteLine(ex.ToString());
                try
                {
                    string crash = (opts.SelfTestPath ?? opts.ScreenshotPath!) + ".crash.txt";
                    File.WriteAllText(crash, ex.ToString());
                }
                catch (Exception) { }
                return 3;
            }
        }
        Cli = opts;
        return BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
    }
}
