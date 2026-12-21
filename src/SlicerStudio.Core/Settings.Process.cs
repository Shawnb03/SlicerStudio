// SlicerStudio - settings model, profiles, Z-range overrides
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Linq;

namespace SlicerStudio.Core;

/// <summary>
/// Simplify3D-style scripts of a process. Empty text = use the built-in script. Tokens:
/// {nozzleTemp}, {nozzleTempFirstLayer}, {bedTemp}, {bedTempFirstLayer}, {fanSpeed},
/// {layerHeight}, {model}, {layer}, {z}, and {file} (post-processing: saved G-code path).
/// </summary>
public sealed class ProcessScripts
{
    public string Start = "";
    public string LayerChange = "";
    public string Retraction = "";
    public string ToolChange = "";
    public string ProcessChange = "";
    public string End = "";
    public string PostProcess = "";

    public bool IsEmpty => string.IsNullOrWhiteSpace(Start) && string.IsNullOrWhiteSpace(LayerChange) &&
        string.IsNullOrWhiteSpace(Retraction) && string.IsNullOrWhiteSpace(ToolChange) &&
        string.IsNullOrWhiteSpace(ProcessChange) && string.IsNullOrWhiteSpace(End) &&
        string.IsNullOrWhiteSpace(PostProcess);

    public ProcessScripts Clone() => (ProcessScripts)MemberwiseClone();
}

public sealed class Process
{
    public string Name = "Process 1";
    public Settings Settings = new();
    public List<ZRangeOverride> ZRanges = new();
    public ProcessScripts Scripts = new();

    public Process Clone() => new()
    {
        Name = Name,
        Settings = Settings.Clone(),
        ZRanges = ZRanges.Select(r => r.Clone()).ToList(),
        Scripts = Scripts.Clone(),
    };
}

public static class StarterProcesses
{
    public static List<Process> DefaultProcesses()
    {
        var list = new List<Process>();

        var balanced = new Process { Name = "Balanced 0.20 mm" };
        balanced.Settings.layerHeight = 0.20;
        balanced.Settings.firstLayerHeight = 0.25;
        balanced.Settings.perimeters = 2;
        balanced.Settings.infillDensity = 20;
        balanced.Settings.infillPattern = 0;
        balanced.Settings.supportEnabled = 0;
        balanced.Settings.zContourEnabled = 0;
        list.Add(balanced);

        var fine = new Process { Name = "Fine Detail 0.12 mm" };
        fine.Settings.layerHeight = 0.12;
        fine.Settings.firstLayerHeight = 0.20;
        fine.Settings.perimeters = 3;
        fine.Settings.infillDensity = 25;
        fine.Settings.infillPattern = 1;
        fine.Settings.outerPerimeterSpeed = 20;
        fine.Settings.perimeterSpeed = 35;
        fine.Settings.infillSpeed = 45;
        fine.Settings.solidInfillSpeed = 40;
        fine.Settings.supportEnabled = 1;
        fine.Settings.supportType = 2;
        fine.Settings.zContourEnabled = 1;
        fine.Settings.zContourMode = 0;
        list.Add(fine);

        var strong = new Process { Name = "Strong Tree Supports 0.24 mm" };
        strong.Settings.layerHeight = 0.24;
        strong.Settings.firstLayerHeight = 0.28;
        strong.Settings.perimeters = 3;
        strong.Settings.solidTopLayers = 4;
        strong.Settings.solidBottomLayers = 4;
        strong.Settings.infillDensity = 30;
        strong.Settings.infillPattern = 2;
        strong.Settings.supportEnabled = 1;
        strong.Settings.supportType = 2;
        strong.Settings.supportThresholdAngle = 50;
        strong.Settings.treeBranchDiameter = 2.4;
        strong.Settings.treeMergeDistance = 6.0;
        strong.Settings.brimWidth = 3.0;
        list.Add(strong);

        return list;
    }
}
