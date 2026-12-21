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

public static partial class Program
{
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
