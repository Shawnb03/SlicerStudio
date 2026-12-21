// SlicerStudio - application work session (models, modifiers, processes, plates, slicing, project files)
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace SlicerStudio.Core;

public sealed class SessionSnapshot
{
    public List<SceneObject> Objects = new();
    public List<Process> Processes = new();
    public int ActiveProcess;
    public int PlateCount = 1;
    public int ActivePlate;
    public string ProjectPath = "";
    public bool Modified;
}

/// <summary>
/// UI-free state and actions of one SlicerStudio session: models, processes, multi-plate
/// projects, slicing and project files. The GUI and the automated tests both use this class.
/// </summary>
public sealed partial class WorkSession
{
    public List<SceneObject> Objects = new();
    public List<Process> Processes = StarterProcesses.DefaultProcesses();
    public int ActiveProcess;
    public string ProjectPath = "";
    public bool Modified;
    public int PlateCount = 1;
    public int ActivePlate;
    public SliceResult? Result;
    public string LastError = "";

    private static readonly Rgb[] Palette =
    {
        new(120, 170, 230), new(135, 200, 155), new(232, 180, 110),
        new(205, 140, 200), new(120, 200, 212), new(220, 150, 150),
    };

    public bool HasResult => Result != null && Result.Ok;
    public int LayerCount => Result?.Layers.Count ?? 0;

    public Process ActiveProcessObj => Processes[Math.Clamp(ActiveProcess, 0, Processes.Count - 1)];

    public Process ProcessFor(SceneObject obj)
    {
        int idx = obj.ProcessIndex >= 0 && obj.ProcessIndex < Processes.Count ? obj.ProcessIndex : ActiveProcess;
        if (idx < 0 || idx >= Processes.Count) idx = 0;
        return Processes[idx];
    }

    public void NewProject()
    {
        Objects.Clear();
        Processes = StarterProcesses.DefaultProcesses();
        ActiveProcess = 0;
        ProjectPath = "";
        Modified = false;
        PlateCount = 1;
        ActivePlate = 0;
        Result = null;
        LastError = "";
    }

    // ---------------------------------------------------------------------------------------
    // Undo / redo snapshots
    // ---------------------------------------------------------------------------------------

    public SessionSnapshot Snapshot()
    {
        var s = new SessionSnapshot
        {
            ActiveProcess = ActiveProcess,
            PlateCount = PlateCount,
            ActivePlate = ActivePlate,
            ProjectPath = ProjectPath,
            Modified = Modified,
        };
        foreach (var o in Objects) s.Objects.Add(o.Clone());
        foreach (var p in Processes) s.Processes.Add(p.Clone());
        return s;
    }

    public void Restore(SessionSnapshot s)
    {
        Objects = s.Objects;
        Processes = s.Processes;
        ActiveProcess = Math.Clamp(s.ActiveProcess, 0, Math.Max(0, Processes.Count - 1));
        PlateCount = Math.Max(1, s.PlateCount);
        ActivePlate = Math.Clamp(s.ActivePlate, 0, PlateCount - 1);
        ProjectPath = s.ProjectPath;
        Modified = s.Modified;
        Result = null;
        LastError = "";
    }

    // ---------------------------------------------------------------------------------------
    // Plates
    // ---------------------------------------------------------------------------------------

    public void SetActivePlate(int plate)
    {
        ActivePlate = Math.Clamp(plate, 0, PlateCount - 1);
        Result = null;
    }

    public int AddPlate()
    {
        PlateCount++;
        return PlateCount - 1;
    }

    public bool RemoveLastPlate()
    {
        if (PlateCount <= 1) return false;
        int last = PlateCount - 1;
        // Move models of the removed plate to the previous plate.
        foreach (var o in Objects)
            if (o.PlateIndex >= last) o.PlateIndex = last - 1;
        PlateCount--;
        if (ActivePlate >= PlateCount) ActivePlate = PlateCount - 1;
        Result = null;
        Modified = true;
        return true;
    }

    public void MoveObjectToPlate(SceneObject o, int plate)
    {
        o.PlateIndex = Math.Clamp(plate, 0, PlateCount - 1);
        Result = null;
        Modified = true;
    }

    // ---------------------------------------------------------------------------------------
    // Models
    // ---------------------------------------------------------------------------------------

    /// <summary>
    /// Loads a model file, places it on the bed and centres it. With repair = true the mesh is
    /// repaired first (welded, winding fixed, holes filled). Returns the new object or null.
    /// </summary>
    public SceneObject? LoadModel(string path, bool repair = false)
    {
        MeshLoadResult r = MeshIo.LoadMeshFile(path);
        if (!r.Ok)
        {
            LastError = $"Cannot load {Path.GetFileName(path)}: {r.Error}";
            return null;
        }
        Mesh mesh = r.Mesh;
        if (repair)
        {
            mesh = MeshRepair.Repair(mesh, out RepairReport rep);
            if (rep.Changed) LastError = $"Repaired {Path.GetFileName(path)}: {rep.Summary()}";
        }
        var o = new SceneObject
        {
            Name = Path.GetFileNameWithoutExtension(path),
            FilePath = repair ? "" : path,
            Mesh = mesh,
            Color = Palette[Objects.Count % Palette.Length],
            PlateIndex = ActivePlate,
        };
        Aabb b = o.Mesh.Bounds();
        o.Position = new Vec3(-b.Center.X, -b.Center.Y, -b.Min.Z);
        Objects.Add(o);
        Modified = true;
        return o;
    }

    /// <summary>Repairs an object's mesh in place. Returns a short report.</summary>
    public string RepairObject(SceneObject o)
    {
        Mesh fixedMesh = MeshRepair.Repair(o.Mesh, out RepairReport rep);
        o.Mesh = fixedMesh;
        o.FilePath = ""; // the mesh no longer matches the imported file; projects store the mesh as an asset
        Result = null;
        Modified = true;
        LastError = rep.Summary();
        return rep.Summary();
    }

    public ModifierVolume? AddModifier(SceneObject parent, string meshPath, ModifierKind kind)
    {
        MeshLoadResult r = MeshIo.LoadMeshFile(meshPath);
        if (!r.Ok)
        {
            LastError = $"Cannot load modifier {Path.GetFileName(meshPath)}: {r.Error}";
            return null;
        }
        var mv = new ModifierVolume
        {
            Name = Path.GetFileNameWithoutExtension(meshPath),
            Kind = kind,
            Mesh = r.Mesh,
        };
        // Put the modifier at the parent's position so it overlaps the parent in world space.
        Aabb pb = parent.WorldBounds();
        mv.Position = new Vec3(parent.Position.X, parent.Position.Y, pb.Min.Z);
        parent.Modifiers.Add(mv);
        Result = null;
        Modified = true;
        return mv;
    }

    /// <summary>
    /// Slices all visible models of the active plate with their effective settings and merges the moves.
    /// With more than one model the models are sliced in parallel on dedicated threads, one per
    /// usable CPU core (core 0 stays with Windows, see CpuAffinity).
    /// </summary>
    public bool SliceAll()
    {
        LastError = "";
        var combined = new SliceResult();
        bool any = false;
        var jobs = new List<(SceneObject O, Process P, Settings Eff, Mesh World)>();
        foreach (var o in Objects)
        {
            if (!o.Visible || o.Mesh.Empty) continue;
            if (o.PlateIndex != ActivePlate) continue;
            Process proc = ProcessFor(o);
            Settings eff = SettingsOps.ApplyDelta(proc.Settings, o.Overrides);
            Mesh world = MeshOps.Transform(o.Mesh, o.Matrix());
            jobs.Add((o, proc, eff, world));
        }
        var results = new SliceResult?[jobs.Count];
        var errors = new string[jobs.Count];
        if (jobs.Count > 1)
        {
            int cores = Math.Max(1, CpuAffinity.UsableCores);
            var tasks = new Task[jobs.Count];
            for (int i = 0; i < jobs.Count; ++i)
            {
                int idx = i;
                int slot = i % cores;
                tasks[idx] = Task.Factory.StartNew(() =>
                {
                    CpuAffinity.PinCurrentThread(slot);
                    var j = jobs[idx];
                    try
                    {
                        results[idx] = Slicer.SliceMesh(j.World, j.Eff, j.P.ZRanges, null,
                            j.O.WorldModifiers(), j.O.WorldSupportPaints(), j.O.WorldSeamPaints());
                    }
                    catch (Exception ex)
                    {
                        errors[idx] = ex.Message;
                    }
                }, CancellationToken.None, TaskCreationOptions.LongRunning, TaskScheduler.Default);
            }
            Task.WaitAll(tasks);
        }
        else
        {
            for (int i = 0; i < jobs.Count; ++i)
            {
                var j = jobs[i];
                try
                {
                    results[i] = Slicer.SliceMesh(j.World, j.Eff, j.P.ZRanges, null,
                        j.O.WorldModifiers(), j.O.WorldSupportPaints(), j.O.WorldSeamPaints());
                }
                catch (Exception ex)
                {
                    errors[i] = ex.Message;
                }
            }
        }
        for (int i = 0; i < jobs.Count; ++i)
        {
            SceneObject o = jobs[i].O;
            SliceResult? r = results[i];
            if (r == null)
            {
                LastError = string.IsNullOrEmpty(errors[i]) ? $"Slicing failed for {o.Name}." : errors[i];
                continue;
            }
            if (!r.Ok)
            {
                LastError = string.IsNullOrEmpty(r.Error) ? $"Slicing failed for {o.Name}." : r.Error;
                continue;
            }
            any = true;
            while (combined.Layers.Count < r.Layers.Count)
                combined.Layers.Add(new LayerInfo { Index = combined.Layers.Count, Z = 0, Height = 0 });
            for (int li = 0; li < r.Layers.Count; ++li)
            {
                if (r.Layers[li].Z > combined.Layers[li].Z)
                {
                    combined.Layers[li] = new LayerInfo { Index = li, Z = r.Layers[li].Z, Height = r.Layers[li].Height };
                }
            }
            combined.Moves.AddRange(r.Moves);
            for (int f = 0; f < (int)Feature.Count; ++f)
            {
                combined.Stats.ByFeature[f].TimeSeconds += r.Stats.ByFeature[f].TimeSeconds;
                combined.Stats.ByFeature[f].FilamentMm += r.Stats.ByFeature[f].FilamentMm;
            }
            combined.Warnings.AddRange(r.Warnings);
        }
        if (!any)
        {
            if (string.IsNullOrEmpty(LastError))
            {
                bool anyVisible = Objects.Any(o => o.Visible && !o.Mesh.Empty);
                LastError = anyVisible
                    ? $"Plate {ActivePlate + 1} has no visible models to slice. Switch plates to slice the other models."
                    : "Nothing to slice. Import a model first.";
            }
            return false;
        }
        // Group moves by layer index so the preview and G-code see one ordered stream.
        var sorted = combined.Moves.OrderBy(m => m.Layer).ToList();
        combined.Moves = sorted;
        combined.Stats.Moves = combined.Moves.Count;
        combined.Stats.Layers = combined.Layers.Count;
        Settings activeSettings = ActiveProcessObj.Settings;
        Slicer.FinalizeStats(combined.Stats, activeSettings);
        combined.FeatureOrder.Clear();
        for (int f = 0; f < (int)Feature.Count; ++f)
            if (combined.Stats.ByFeature[f].TimeSeconds > 0.0 || combined.Stats.ByFeature[f].FilamentMm > 0.0)
                combined.FeatureOrder.Add((Feature)f);
        combined.Ok = true;
        combined.Used = activeSettings;
        Result = combined;
        return true;
    }

    public string SlicingSummary()
    {
        if (!HasResult || Result == null) return "";
        var ci = CultureInfo.InvariantCulture;
        return string.Format(ci, "layers={0} moves={1} time={2} filament_mm={3:0.0} filament_g={4:0.00}",
            Result.Stats.Layers, Result.Stats.Moves, Slicer.FormatDuration(Result.Stats.TimeSeconds),
            Result.Stats.FilamentMm, Result.Stats.FilamentGrams);
    }

    public string VisibleModelNames() => string.Join(", ", Objects.Where(o => o.Visible && !o.Mesh.Empty && o.PlateIndex == ActivePlate).Select(o => o.Name));

    // ---------------------------------------------------------------------------------------
    // Arrange and printer profiles
    // ---------------------------------------------------------------------------------------

    /// <summary>Nests the models of the active plate on the bed (rotation + shelf packing, see Arranger).</summary>
    public List<Arranger.Placement> ArrangeObjects(double gap = 5.0)
    {
        Settings s = ActiveProcessObj.Settings;
        var onPlate = Objects.Where(o => o.PlateIndex == ActivePlate).ToList();
        List<Arranger.Placement> placements = Arranger.Arrange(onPlate, s.bedSizeX, s.bedSizeY, gap);
        Result = null;
        Modified = true;
        return placements;
    }

    /// <summary>Applies the printer/filament part of a profile to every process.</summary>
    public void ApplyPrinterProfile(PrinterProfile profile)
    {
        foreach (var p in Processes) profile.ApplyTo(p.Settings);
        Result = null;
        Modified = true;
    }

    // ---------------------------------------------------------------------------------------
}
