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

public static class Program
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

    // ---------------------------------------------------------------------------------------
    // Headless slicing
    // ---------------------------------------------------------------------------------------

    private static int RunSlice(CliOptions opts)
    {
        if (string.IsNullOrEmpty(opts.ModelPath))
        {
            Console.Error.WriteLine("Error: --slice needs a model file. Example: SlicerStudio --slice part.stl -o part.gcode --supports tree --z-contour auto");
            return 2;
        }
        Settings s = StarterProcesses.DefaultProcesses()[0].Settings;
        if (!CliOptions.ApplyCommonOptions(s, opts, out string err))
        {
            Console.Error.WriteLine("Error: " + err);
            return 2;
        }
        string outPath = string.IsNullOrEmpty(opts.Output) ? Path.GetFileNameWithoutExtension(opts.ModelPath) + ".gcode" : opts.Output;
        MeshLoadResult r = MeshIo.LoadMeshFile(opts.ModelPath);
        if (!r.Ok)
        {
            Console.Error.WriteLine("Error: " + r.Error);
            return 1;
        }
        Mesh mesh = r.Mesh;
        RepairReport? rep = null;
        if (opts.Repair)
        {
            mesh = MeshRepair.Repair(mesh, out RepairReport rr);
            rep = rr;
        }
        Aabb b = mesh.Bounds();
        // Place the model on the bed, centred at the bed origin.
        Mesh world = MeshOps.Transform(mesh, Mat4.Translation(new Vec3(-b.Center.X, -b.Center.Y, -b.Min.Z)));
        SliceResult res = Slicer.SliceMesh(world, s);
        if (!res.Ok)
        {
            Console.Error.WriteLine("Error: " + res.Error);
            return 1;
        }
        string g = GCodeWriter.WriteGcode(res, s, Path.GetFileName(opts.ModelPath));
        try
        {
            File.WriteAllText(outPath, g);
        }
        catch (Exception)
        {
            Console.Error.WriteLine("Error: cannot write " + outPath);
            return 1;
        }
        Console.WriteLine($"Sliced {Path.GetFileName(opts.ModelPath)} -> {outPath}");
        Console.WriteLine($"  layers: {res.Stats.Layers}");
        Console.WriteLine($"  moves: {res.Stats.Moves}");
        Console.WriteLine($"  time: {Slicer.FormatDuration(res.Stats.TimeSeconds)}");
        Console.WriteLine(string.Format(CultureInfo.InvariantCulture, "  filament: {0} ({1:0.00} g)", Slicer.FormatFilament(res.Stats.FilamentMm), res.Stats.FilamentGrams));
        if (rep != null) Console.WriteLine("  mesh repair: " + rep.Summary());
        Console.WriteLine("  supports: " + (s.GetBool("supportEnabled") ? Supports.SupportTypeName(s) : "none"));
        Console.WriteLine("  z-contour: " + (s.GetBool("zContourEnabled") ? (s.zContourMode >= 0.5 ? "manual" : "auto") : "off"));
        Console.WriteLine("  g-code flavour: " + GCodeWriter.FlavorName(s) + ", bed " +
            string.Format(CultureInfo.InvariantCulture, "{0:0}x{1:0}x{2:0} mm, nozzle {3:0.00} mm", s.bedSizeX, s.bedSizeY, s.bedSizeZ, s.nozzleDiameter));
        foreach (string w in res.Warnings) Console.WriteLine("  warning: " + w);
        return 0;
    }

    // ---------------------------------------------------------------------------------------
    // Offscreen GUI helpers
    // ---------------------------------------------------------------------------------------

    private static void Pump(int rounds = 3)
    {
        for (int i = 0; i < rounds; ++i) Dispatcher.UIThread.RunJobs();
    }

    private static bool SaveShot(Window w, string path)
    {
        Pump();
        var frame = w.CaptureRenderedFrame();
        if (frame == null) return false;
        frame.Save(path);
        return File.Exists(path) && new FileInfo(path).Length > 0;
    }

    /// <summary>Creates the window, applies the process/CLI options and loads the model if one was given.</summary>
    private static MainWindow PrepareWindow(CliOptions opts, out string? error)
    {
        error = null;
        Settings settings = StarterProcesses.DefaultProcesses()[0].Settings;
        if (!CliOptions.ApplyCommonOptions(settings, opts, out string e))
        {
            error = e;
            return null!;
        }
        var w = new MainWindow();
        w.ApplyProcessSettings(settings);
        return w;
    }

    private static int RunScreenshot(CliOptions opts)
    {
        string shot = Path.GetFullPath(opts.ScreenshotPath!);
        Directory.CreateDirectory(Path.GetDirectoryName(shot)!);
        MainWindow w = PrepareWindow(opts, out string? error);
        if (error != null)
        {
            Console.Error.WriteLine("Error: " + error);
            return 2;
        }
        if (!string.IsNullOrEmpty(opts.ModelPath) && !w.LoadModel(opts.ModelPath))
        {
            Console.Error.WriteLine("Error: " + w.LastError);
            return 1;
        }
        w.Show();
        Pump();
        if (opts.Heatmap) w.SetOverhangHeatmap(true);
        if (opts.Preview && !string.IsNullOrEmpty(opts.ModelPath))
            w.ShowPreviewAtLayer(opts.PreviewLayer ?? 1000000);
        Pump();
        if (!SaveShot(w, shot))
        {
            Console.Error.WriteLine("Error: cannot save screenshot " + shot);
            return 1;
        }
        Console.WriteLine("Screenshot saved: " + shot);
        w.Close();
        return 0;
    }

    private static int RunSelfTest(CliOptions opts)
    {
        string reportPath = Path.GetFullPath(opts.SelfTestPath!);
        string outDir = Path.GetDirectoryName(reportPath)!;
        Directory.CreateDirectory(outDir);
        var report = new StringBuilder();
        int fails = 0;
        void Check(bool ok, string what)
        {
            report.AppendLine((ok ? "PASS  " : "FAIL  ") + what);
            if (!ok) ++fails;
        }
        report.AppendLine($"SlicerStudio {Slicer.Version} self-test");
        report.AppendLine("model: " + (opts.ModelPath ?? "(none)"));

        if (string.IsNullOrEmpty(opts.ModelPath))
        {
            report.AppendLine("FAIL  no model file given");
            report.AppendLine("RESULT: FAIL");
            File.WriteAllText(reportPath, report.ToString());
            return 2;
        }
        MainWindow w = PrepareWindow(opts, out string? error);
        if (error != null)
        {
            report.AppendLine("FAIL  " + error);
            report.AppendLine("RESULT: FAIL");
            File.WriteAllText(reportPath, report.ToString());
            return 2;
        }
        Settings settings = w.Session.ActiveProcessObj.Settings;
        Check(w.LoadModel(opts.ModelPath, true), "load model");
        Check(w.SliceNow(), "slice (supports/z-contour options from command line)");
        report.AppendLine("  summary: " + w.LastSlicingSummary());
        Check(w.LayerCount > 5, $"layer count > 5 ({w.LayerCount})");
        string g1 = Path.Combine(outDir, "selftest.gcode");
        Check(w.ExportGcode(g1), "export G-code");
        string gcode = File.Exists(g1) ? File.ReadAllText(g1) : "";
        Check(gcode.Length > 2000, $"G-code file has content ({gcode.Length} bytes)");
        Check(gcode.Contains(";LAYER:0") && gcode.Contains(";TYPE:") && gcode.Contains("G28") && gcode.Contains("M84"),
            "G-code has layer/type markers and start/end code");
        if (settings.GetBool("supportEnabled")) Check(gcode.Contains(";TYPE:Support"), "G-code contains support moves");

        w.Show();
        Pump();
        string shot = Path.Combine(outDir, "selftest.png");
        bool shotOk = SaveShot(w, shot);
        Check(shotOk && new FileInfo(shot).Length > 5000, $"window renders to PNG ({(File.Exists(shot) ? new FileInfo(shot).Length : 0)} bytes)");

        string proj = Path.Combine(outDir, "selftest.slicerstudio");
        Check(w.SaveProject(proj), "save project");
        Check(File.Exists(proj) && new FileInfo(proj).Length > 100, "project file written");
        Check(w.OpenProject(proj), "open project");
        Check(w.SliceNow(), "slice after reopening project");
        string g2 = Path.Combine(outDir, "selftest2.gcode");
        Check(w.ExportGcode(g2), "export G-code after reopening project");
        Check(File.Exists(g2) && new FileInfo(g2).Length > 2000, "second G-code file has content");
        w.ShowPreviewAtLayer(1);
        Pump();
        string shot2 = Path.Combine(outDir, "selftest-preview.png");
        bool shot2Ok = SaveShot(w, shot2);
        Check(shot2Ok && new FileInfo(shot2).Length > 5000, $"preview renders to PNG ({(File.Exists(shot2) ? new FileInfo(shot2).Length : 0)} bytes)");
        // Undo / redo through the window API (the same path as Ctrl+Z / Ctrl+Y).
        double x0 = w.Session.Objects[0].Position.X;
        w.MarkUndoPoint();
        w.Session.Objects[0].Position = new Vec3(x0 + 10.0, w.Session.Objects[0].Position.Y, w.Session.Objects[0].Position.Z);
        Check(w.Undo() && Math.Abs(w.Session.Objects[0].Position.X - x0) < 1e-9, "undo restores the previous state");
        Check(w.Redo() && Math.Abs(w.Session.Objects[0].Position.X - (x0 + 10.0)) < 1e-9, "redo re-applies the change");
        w.Undo();
        Pump();

        // Overhang heatmap in Prepare mode.
        w.SetOverhangHeatmap(true);
        Pump();
        string shot3 = Path.Combine(outDir, "selftest-heatmap.png");
        bool shot3Ok = SaveShot(w, shot3);
        Check(shot3Ok && new FileInfo(shot3).Length > 5000, $"overhang heatmap renders to PNG ({(File.Exists(shot3) ? new FileInfo(shot3).Length : 0)} bytes)");
        w.SetOverhangHeatmap(false);

        // Layout comparison window (Simplify3D 6.0 / PrusaSlicer / OrcaSlicer / SlicerStudio).
        var lc = new LayoutCompareWindow();
        lc.Show();
        Pump();
        string shot4 = Path.Combine(outDir, "selftest-layouts.png");
        bool shot4Ok = SaveShot(lc, shot4);
        Check(shot4Ok && new FileInfo(shot4).Length > 5000, $"layout comparison window renders to PNG ({(File.Exists(shot4) ? new FileInfo(shot4).Length : 0)} bytes)");
        lc.Close();

        // Printer / filament profile save and load (default profile in a temporary folder).
        string pdir = Path.Combine(outDir, "profiles");
        var prof = ProfileStore.DefaultProfile();
        prof.Name = "SelfTest Printer";
        prof.Nozzle = 0.6;
        Check(ProfileStore.Save(prof, pdir, out string ppath) && File.Exists(ppath), "printer profile saves");
        PrinterProfile? ploaded = PrinterProfile.Load(ppath);
        Check(ploaded != null && ploaded.Name == "SelfTest Printer" && Math.Abs(ploaded.Nozzle - 0.6) < 1e-9 && ploaded.BedX == 370 && ploaded.BedY == 250 && ploaded.BedZ == 270, "printer profile loads the saved values");

        report.AppendLine("RESULT: " + (fails == 0 ? "PASS" : "FAIL"));
        File.WriteAllText(reportPath, report.ToString());
        Console.WriteLine(report.ToString());
        w.Close();
        return fails == 0 ? 0 : 1;
    }
}
