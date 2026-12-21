// SlicerStudio - settings model, profiles, Z-range overrides
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Linq;

namespace SlicerStudio.Core;

/// <summary>Printed toolpath feature types. Order is stable (used for colours and G-code TYPE tags).</summary>
public enum Feature
{
    Travel = 0,
    Skirt,
    Brim,
    PerimeterOuter,
    PerimeterInner,
    SolidInfill,
    Infill,
    Bridge,
    Support,
    SupportInterface,
    GapFill,
    Ironing,
    Count
}

public enum SettingGroup
{
    Printer = 0,
    Quality,
    Infill,
    Support,
    Speed,
    Temperature,
    Cooling,
    Retraction,
    Count
}

public enum SettingType { Double = 0, Int, Bool, Enum }

public sealed record SettingDef(
    string Key,
    double Default,
    string Label,
    SettingGroup Group,
    SettingType Type,
    double Min,
    double Max,
    double Step,
    string Suffix,
    string[]? EnumNames,
    string Tooltip);

public static partial class SettingsTable
{
    public static string FeatureName(Feature f) => f switch
    {
        Feature.Travel => "Travel",
        Feature.Skirt => "Skirt",
        Feature.Brim => "Brim",
        Feature.PerimeterOuter => "PerimeterOuter",
        Feature.PerimeterInner => "PerimeterInner",
        Feature.SolidInfill => "SolidInfill",
        Feature.Infill => "Infill",
        Feature.Bridge => "Bridge",
        Feature.Support => "Support",
        Feature.SupportInterface => "SupportInterface",
        Feature.GapFill => "GapFill",
        Feature.Ironing => "Ironing",
        _ => "Custom",
    };

    public static string GroupName(SettingGroup g) => g switch
    {
        SettingGroup.Printer => "Printer",
        SettingGroup.Quality => "Quality",
        SettingGroup.Infill => "Infill",
        SettingGroup.Support => "Support",
        SettingGroup.Speed => "Speed",
        SettingGroup.Temperature => "Temperature",
        SettingGroup.Cooling => "Cooling",
        SettingGroup.Retraction => "Retraction",
        _ => "Other",
    };

    private static SettingDef D(string key, double def, string label, SettingGroup group, SettingType type, double min, double max, double step, string suffix, string? enums, string tooltip) =>
        new(key, def, label, group, type, min, max, step, suffix, enums?.Split('|'), tooltip);


    private static Dictionary<string, SettingDef>? _byKey;
    private static Dictionary<string, SettingDef> ByKey => _byKey ??= Defs.ToDictionary(d => d.Key);

    public static SettingDef? Find(string key) => ByKey.TryGetValue(key, out var d) ? d : null;

    /// <summary>Keys that can be overridden per object or inside a Z range.</summary>
    public static readonly IReadOnlyList<string> OverrideKeys = new[]
    {
        "layerHeight", "firstLayerHeight", "lineWidth", "perimeters", "solidTopLayers", "solidBottomLayers",
        "infillDensity", "infillPattern", "infillAngle", "supportEnabled", "supportType", "supportThresholdAngle",
        "supportDensity", "supportXYGap", "supportZGap", "supportSpeed", "outerPerimeterSpeed", "perimeterSpeed",
        "infillSpeed", "solidInfillSpeed", "skirtLoops", "skirtGap", "brimWidth", "extrusionMultiplier",
        "zContourEnabled", "zContourMinHeight", "zContourMaxHeight", "fanSpeed", "retractEnabled",
        "seamPosition", "ironingEnabled", "ironingSpeed", "ironingFlow", "fuzzySkin", "fuzzySkinThickness",
        "fuzzySkinPointDist", "scarfJoint", "scarfJointLength", "gapFill", "variableWidthWalls",
        "supportInterfaceLayers", "supportInterfaceDensity",
    };
}

public sealed class Settings
{
    private readonly Dictionary<string, double> _values = new();

    public Settings()
    {
        foreach (var d in SettingsTable.Defs) _values[d.Key] = d.Default;
    }

    /// <summary>Manual profile for Z-axis contouring: (Z in mm, layer height in mm), sorted by Z.</summary>
    public List<Vec2> ZContourProfile { get; set; } = new();

    public double Get(string key) => _values.TryGetValue(key, out double v) ? v : 0.0;
    public void Set(string key, double value) { if (_values.ContainsKey(key)) _values[key] = value; }
    public int GetInt(string key) => (int)Math.Round(Get(key));
    public bool GetBool(string key) => Get(key) > 0.5;
    public IEnumerable<KeyValuePair<string, double>> All => _values;

    public double bedSizeX { get => Get("bedSizeX"); set => Set("bedSizeX", value); }
    public double bedSizeY { get => Get("bedSizeY"); set => Set("bedSizeY", value); }
    public double bedSizeZ { get => Get("bedSizeZ"); set => Set("bedSizeZ", value); }
    public double nozzleDiameter { get => Get("nozzleDiameter"); set => Set("nozzleDiameter", value); }
    /// <summary>0 = Duet RRF 3 (default), 1 = Marlin 2, 2 = Klipper, 3 = Smoothieware, 4 = Repetier, 5 = OctoPrint.</summary>
    public double gcodeFlavor { get => Get("gcodeFlavor"); set => Set("gcodeFlavor", value); }
    public double repairOnImport { get => Get("repairOnImport"); set => Set("repairOnImport", value); }
    public double filamentDiameter { get => Get("filamentDiameter"); set => Set("filamentDiameter", value); }
    public double filamentDensity { get => Get("filamentDensity"); set => Set("filamentDensity", value); }
    public double layerHeight { get => Get("layerHeight"); set => Set("layerHeight", value); }
    public double firstLayerHeight { get => Get("firstLayerHeight"); set => Set("firstLayerHeight", value); }
    public double lineWidth { get => Get("lineWidth"); set => Set("lineWidth", value); }
    public double perimeters { get => Get("perimeters"); set => Set("perimeters", value); }
    public double solidTopLayers { get => Get("solidTopLayers"); set => Set("solidTopLayers", value); }
    public double solidBottomLayers { get => Get("solidBottomLayers"); set => Set("solidBottomLayers", value); }
    public double zContourEnabled { get => Get("zContourEnabled"); set => Set("zContourEnabled", value); }
    public double zContourMode { get => Get("zContourMode"); set => Set("zContourMode", value); }
    public double zContourMinHeight { get => Get("zContourMinHeight"); set => Set("zContourMinHeight", value); }
    public double zContourMaxHeight { get => Get("zContourMaxHeight"); set => Set("zContourMaxHeight", value); }
    public double zContourDetail { get => Get("zContourDetail"); set => Set("zContourDetail", value); }
    public double zContourSmooth { get => Get("zContourSmooth"); set => Set("zContourSmooth", value); }
    public double seamPosition { get => Get("seamPosition"); set => Set("seamPosition", value); }
    public double ironingEnabled { get => Get("ironingEnabled"); set => Set("ironingEnabled", value); }
    public double ironingSpeed { get => Get("ironingSpeed"); set => Set("ironingSpeed", value); }
    public double ironingFlow { get => Get("ironingFlow"); set => Set("ironingFlow", value); }
    public double fuzzySkin { get => Get("fuzzySkin"); set => Set("fuzzySkin", value); }
    public double fuzzySkinThickness { get => Get("fuzzySkinThickness"); set => Set("fuzzySkinThickness", value); }
    public double fuzzySkinPointDist { get => Get("fuzzySkinPointDist"); set => Set("fuzzySkinPointDist", value); }
    public double scarfJoint { get => Get("scarfJoint"); set => Set("scarfJoint", value); }
    public double scarfJointLength { get => Get("scarfJointLength"); set => Set("scarfJointLength", value); }
    public double gapFill { get => Get("gapFill"); set => Set("gapFill", value); }
    public double variableWidthWalls { get => Get("variableWidthWalls"); set => Set("variableWidthWalls", value); }
    public double infillDensity { get => Get("infillDensity"); set => Set("infillDensity", value); }
    public double infillPattern { get => Get("infillPattern"); set => Set("infillPattern", value); }
    public double infillAngle { get => Get("infillAngle"); set => Set("infillAngle", value); }
    public double supportEnabled { get => Get("supportEnabled"); set => Set("supportEnabled", value); }
    public double supportType { get => Get("supportType"); set => Set("supportType", value); }
    public double supportInterfaceLayers { get => Get("supportInterfaceLayers"); set => Set("supportInterfaceLayers", value); }
    public double supportInterfaceDensity { get => Get("supportInterfaceDensity"); set => Set("supportInterfaceDensity", value); }
    public double supportThresholdAngle { get => Get("supportThresholdAngle"); set => Set("supportThresholdAngle", value); }
    public double supportDensity { get => Get("supportDensity"); set => Set("supportDensity", value); }
    public double supportXYGap { get => Get("supportXYGap"); set => Set("supportXYGap", value); }
    public double supportZGap { get => Get("supportZGap"); set => Set("supportZGap", value); }
    public double treeBranchAngle { get => Get("treeBranchAngle"); set => Set("treeBranchAngle", value); }
    public double treeBranchDiameter { get => Get("treeBranchDiameter"); set => Set("treeBranchDiameter", value); }
    public double treeTipDiameter { get => Get("treeTipDiameter"); set => Set("treeTipDiameter", value); }
    public double treeMergeDistance { get => Get("treeMergeDistance"); set => Set("treeMergeDistance", value); }
    public double skirtLoops { get => Get("skirtLoops"); set => Set("skirtLoops", value); }
    public double skirtGap { get => Get("skirtGap"); set => Set("skirtGap", value); }
    public double brimWidth { get => Get("brimWidth"); set => Set("brimWidth", value); }
    public double perimeterSpeed { get => Get("perimeterSpeed"); set => Set("perimeterSpeed", value); }
    public double outerPerimeterSpeed { get => Get("outerPerimeterSpeed"); set => Set("outerPerimeterSpeed", value); }
    public double infillSpeed { get => Get("infillSpeed"); set => Set("infillSpeed", value); }
    public double solidInfillSpeed { get => Get("solidInfillSpeed"); set => Set("solidInfillSpeed", value); }
    public double supportSpeed { get => Get("supportSpeed"); set => Set("supportSpeed", value); }
    public double skirtSpeed { get => Get("skirtSpeed"); set => Set("skirtSpeed", value); }
    public double travelSpeed { get => Get("travelSpeed"); set => Set("travelSpeed", value); }
    public double firstLayerSpeed { get => Get("firstLayerSpeed"); set => Set("firstLayerSpeed", value); }
    public double fanSpeed { get => Get("fanSpeed"); set => Set("fanSpeed", value); }
    public double fanEnabled { get => Get("fanEnabled"); set => Set("fanEnabled", value); }
    public double nozzleTemp { get => Get("nozzleTemp"); set => Set("nozzleTemp", value); }
    public double nozzleTempFirstLayer { get => Get("nozzleTempFirstLayer"); set => Set("nozzleTempFirstLayer", value); }
    public double bedTemp { get => Get("bedTemp"); set => Set("bedTemp", value); }
    public double bedTempFirstLayer { get => Get("bedTempFirstLayer"); set => Set("bedTempFirstLayer", value); }
    public double fanOffFirstLayers { get => Get("fanOffFirstLayers"); set => Set("fanOffFirstLayers", value); }
    public double retractEnabled { get => Get("retractEnabled"); set => Set("retractEnabled", value); }
    public double retractLength { get => Get("retractLength"); set => Set("retractLength", value); }
    public double retractLift { get => Get("retractLift"); set => Set("retractLift", value); }
    public double retractSpeed { get => Get("retractSpeed"); set => Set("retractSpeed", value); }
    public double retractMinTravel { get => Get("retractMinTravel"); set => Set("retractMinTravel", value); }
    public double extrusionMultiplier { get => Get("extrusionMultiplier"); set => Set("extrusionMultiplier", value); }

    public Settings Clone()
    {
        var s = new Settings();
        foreach (var kv in _values) s._values[kv.Key] = kv.Value;
        s.ZContourProfile = new List<Vec2>(ZContourProfile);
        return s;
    }
}

/// <summary>Set of setting keys that differ from a base profile.</summary>
public sealed class SettingsDelta
{
    private readonly List<string> _order = new();
    private readonly Dictionary<string, double> _values = new();

    public int Count => _values.Count;
    public bool IsEmpty => _values.Count == 0;
    public IEnumerable<string> Keys => _order;
    public IEnumerable<KeyValuePair<string, double>> Items => _order.Select(k => new KeyValuePair<string, double>(k, _values[k]));

    public bool Contains(string key) => _values.ContainsKey(key);
    public bool TryGet(string key, out double value) => _values.TryGetValue(key, out value);
    public double Get(string key) => _values.TryGetValue(key, out double v) ? v : 0.0;

    public double this[string key]
    {
        get => _values[key];
        set
        {
            if (!_values.ContainsKey(key)) _order.Add(key);
            _values[key] = value;
        }
    }

    public void Remove(string key)
    {
        if (_values.Remove(key)) _order.Remove(key);
    }

    public void Clear() { _order.Clear(); _values.Clear(); }

    public SettingsDelta Clone()
    {
        var d = new SettingsDelta();
        foreach (string k in _order) d[k] = _values[k];
        return d;
    }
}

public static class SettingsOps
{
    public static SettingsDelta Diff(Settings baseSettings, Settings modified, double tolerance = 1e-9)
    {
        var d = new SettingsDelta();
        foreach (var def in SettingsTable.Defs)
        {
            double a = baseSettings.Get(def.Key);
            double b = modified.Get(def.Key);
            if (Math.Abs(a - b) > tolerance) d[def.Key] = b;
        }
        return d;
    }

    public static Settings ApplyDelta(Settings baseSettings, SettingsDelta delta)
    {
        var s = baseSettings.Clone();
        foreach (var kv in delta.Items)
            if (SettingsTable.Find(kv.Key) != null) s.Set(kv.Key, kv.Value);
        return s;
    }
}

/// <summary>Simplify3D-style variable settings: override selected settings inside a Z interval.</summary>
public sealed class ZRangeOverride
{
    public double StartZ;
    public double EndZ;
    public SettingsDelta Values = new();

    public ZRangeOverride Clone() => new() { StartZ = StartZ, EndZ = EndZ, Values = Values.Clone() };
}
