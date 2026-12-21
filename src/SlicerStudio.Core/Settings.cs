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

public static class SettingsTable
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
        SettingGroup.Retraction => "Retraction",
        _ => "Other",
    };

    private static SettingDef D(string key, double def, string label, SettingGroup group, SettingType type, double min, double max, double step, string suffix, string? enums, string tooltip) =>
        new(key, def, label, group, type, min, max, step, suffix, enums?.Split('|'), tooltip);

    public static readonly IReadOnlyList<SettingDef> Defs = new List<SettingDef>
    {
        D("bedSizeX", 370.0, "Bed size X", SettingGroup.Printer, SettingType.Double, 50.0, 2000.0, 1.0, "mm", null, "Build plate size X (width). Default: 370 mm for the Duet 3 6HC printer."),
        D("bedSizeY", 250.0, "Bed size Y", SettingGroup.Printer, SettingType.Double, 50.0, 2000.0, 1.0, "mm", null, "Build plate size Y (depth). Default: 250 mm for the Duet 3 6HC printer."),
        D("bedSizeZ", 270.0, "Bed size Z", SettingGroup.Printer, SettingType.Double, 20.0, 2000.0, 1.0, "mm", null, "Maximum print height. Default: 270 mm for the Duet 3 6HC printer."),
        D("nozzleDiameter", 0.4, "Nozzle diameter", SettingGroup.Printer, SettingType.Double, 0.1, 2.0, 0.05, "mm", null, "Printer nozzle size. Default: 0.4 mm."),
        D("gcodeFlavor", 0.0, "G-code flavour", SettingGroup.Printer, SettingType.Enum, 0.0, 5.0, 1.0, "", "Duet RRF 3|Marlin 2|Klipper|Smoothieware|Repetier|OctoPrint", "Firmware command style of the G-code. Duet RRF 3 (RepRapFirmware 3) is the default for the Duet 3 6HC board."),
        D("repairOnImport", 0.0, "Repair mesh on import", SettingGroup.Printer, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Weld vertices, fix flipped triangles and fill holes when a model is loaded."),
        D("filamentDiameter", 1.75, "Filament diameter", SettingGroup.Printer, SettingType.Double, 1.0, 3.0, 0.01, "mm", null, "Filament diameter."),
        D("filamentDensity", 1.24, "Filament density", SettingGroup.Printer, SettingType.Double, 0.5, 20.0, 0.01, "g/cm3", null, "Used for weight estimates."),
        D("layerHeight", 0.2, "Layer height", SettingGroup.Quality, SettingType.Double, 0.04, 0.8, 0.01, "mm", null, "Layer height for the whole print."),
        D("firstLayerHeight", 0.25, "First layer height", SettingGroup.Quality, SettingType.Double, 0.04, 1.2, 0.01, "mm", null, "Thicker first layer improves adhesion."),
        D("lineWidth", 0.42, "Extrusion width", SettingGroup.Quality, SettingType.Double, 0.1, 2.0, 0.01, "mm", null, "Width of one printed line."),
        D("perimeters", 2.0, "Perimeters", SettingGroup.Quality, SettingType.Int, 0.0, 20.0, 1.0, "", null, "Number of walls around each layer."),
        D("solidTopLayers", 3.0, "Top solid layers", SettingGroup.Quality, SettingType.Int, 0.0, 30.0, 1.0, "", null, "Solid layers at the top of the model."),
        D("solidBottomLayers", 3.0, "Bottom solid layers", SettingGroup.Quality, SettingType.Int, 0.0, 30.0, 1.0, "", null, "Solid layers at the bottom of the model."),
        D("zContourEnabled", 0.0, "Enable Z-axis contouring", SettingGroup.Quality, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Vary layer height along Z: thin layers on curved or overhanging areas, thick layers on straight walls."),
        D("zContourMode", 0.0, "Contouring mode", SettingGroup.Quality, SettingType.Enum, 0.0, 1.0, 1.0, "", "Automatic|Manual profile", "Automatic follows the model geometry. Manual profile follows the Z contour table."),
        D("zContourMinHeight", 0.08, "Minimum layer height", SettingGroup.Quality, SettingType.Double, 0.03, 0.6, 0.01, "mm", null, "Thinnest layer allowed by Z-axis contouring."),
        D("zContourMaxHeight", 0.32, "Maximum layer height", SettingGroup.Quality, SettingType.Double, 0.05, 0.8, 0.01, "mm", null, "Thickest layer allowed by Z-axis contouring."),
        D("zContourDetail", 1.0, "Detail strength", SettingGroup.Quality, SettingType.Double, 0.1, 3.0, 0.05, "", null, "How strongly contouring reacts to slopes and overhangs."),
        D("zContourSmooth", 2.0, "Smoothing passes", SettingGroup.Quality, SettingType.Int, 0.0, 10.0, 1.0, "", null, "Smooths layer height changes along Z."),
        D("seamPosition", 0.0, "Seam position", SettingGroup.Quality, SettingType.Enum, 0.0, 3.0, 1.0, "", "Nearest|Aligned|Rear|Random", "Where each outer wall loop starts and ends. Painted seam points override this."),
        D("ironingEnabled", 0.0, "Ironing", SettingGroup.Quality, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Pass the hot nozzle slowly over top surfaces with a small flow to smooth them."),
        D("ironingSpeed", 25.0, "Ironing speed", SettingGroup.Quality, SettingType.Double, 5.0, 150.0, 5.0, "mm/s", null, "Speed of ironing moves."),
        D("ironingFlow", 10.0, "Ironing flow", SettingGroup.Quality, SettingType.Double, 0.0, 50.0, 1.0, "%", null, "Extrusion during ironing, as a percentage of a normal line."),
        D("fuzzySkin", 0.0, "Fuzzy skin", SettingGroup.Quality, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Move the outer wall in and out to give a rough surface."),
        D("fuzzySkinThickness", 0.3, "Fuzzy skin thickness", SettingGroup.Quality, SettingType.Double, 0.05, 2.0, 0.05, "mm", null, "How far the outer wall moves in and out."),
        D("fuzzySkinPointDist", 0.8, "Fuzzy skin point distance", SettingGroup.Quality, SettingType.Double, 0.1, 5.0, 0.1, "mm", null, "Distance between fuzzy skin points along the wall."),
        D("scarfJoint", 0.0, "Scarf joint", SettingGroup.Quality, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Taper the extrusion at the outer wall seam to make the seam less visible."),
        D("scarfJointLength", 12.0, "Scarf joint length", SettingGroup.Quality, SettingType.Double, 2.0, 60.0, 1.0, "mm", null, "Length of the tapered seam ramp."),
        D("gapFill", 0.0, "Gap fill", SettingGroup.Quality, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Fill small gaps left between solid infill lines and the boundary."),
        D("variableWidthWalls", 0.0, "Variable-width walls", SettingGroup.Quality, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Add a thin-wall loop with a reduced line width where fixed perimeters cannot fill the wall."),
        D("infillDensity", 20.0, "Infill density", SettingGroup.Infill, SettingType.Double, 0.0, 100.0, 1.0, "%", null, "Sparse infill density. 100% is solid."),
        D("infillPattern", 0.0, "Infill pattern", SettingGroup.Infill, SettingType.Enum, 0.0, 8.0, 1.0, "", "Rectilinear|Grid|Triangles|Concentric|Gyroid|Cubic|3D honeycomb|Lightning|Adaptive cubic", "Sparse infill shape."),
        D("infillAngle", 45.0, "Infill angle", SettingGroup.Infill, SettingType.Double, 0.0, 180.0, 5.0, "deg", null, "Direction of the infill lines."),
        D("supportEnabled", 0.0, "Generate supports", SettingGroup.Support, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Print support structures under overhangs."),
        D("supportType", 0.0, "Support type", SettingGroup.Support, SettingType.Enum, 0.0, 3.0, 1.0, "", "Grid|Snug|Tree organic|Tree slim", "Grid builds columns with a sparse hatch. Snug prints solid columns close to the model. Tree organic grows merging branches. Tree slim grows thinner branches."),
        D("supportInterfaceLayers", 2.0, "Support interface layers", SettingGroup.Support, SettingType.Int, 0.0, 10.0, 1.0, "", null, "Number of dense roof layers at the top of each support area."),
        D("supportInterfaceDensity", 80.0, "Support interface density", SettingGroup.Support, SettingType.Double, 20.0, 100.0, 5.0, "%", null, "Fill density of the dense support roof layers."),
        D("supportThresholdAngle", 45.0, "Overhang angle", SettingGroup.Support, SettingType.Double, 0.0, 85.0, 1.0, "deg", null, "Faces flatter than this angle from vertical get support."),
        D("supportDensity", 15.0, "Support density", SettingGroup.Support, SettingType.Double, 2.0, 100.0, 1.0, "%", null, "Fill density of the support structure."),
        D("supportXYGap", 0.8, "Support X/Y gap", SettingGroup.Support, SettingType.Double, 0.0, 10.0, 0.1, "mm", null, "Clearance between support and model walls."),
        D("supportZGap", 0.2, "Support Z gap", SettingGroup.Support, SettingType.Double, 0.0, 5.0, 0.05, "mm", null, "Clearance between support top and the overhang."),
        D("treeBranchAngle", 40.0, "Tree branch angle", SettingGroup.Support, SettingType.Double, 5.0, 80.0, 1.0, "deg", null, "Maximum lean of a tree branch from vertical."),
        D("treeBranchDiameter", 2.0, "Tree branch diameter", SettingGroup.Support, SettingType.Double, 0.6, 10.0, 0.1, "mm", null, "Diameter of a single tree branch."),
        D("treeTipDiameter", 0.8, "Tree tip diameter", SettingGroup.Support, SettingType.Double, 0.3, 5.0, 0.1, "mm", null, "Diameter of the contact tip at the model."),
        D("treeMergeDistance", 5.0, "Tree merge distance", SettingGroup.Support, SettingType.Double, 0.5, 30.0, 0.5, "mm", null, "Branches closer than this merge into one."),
        D("skirtLoops", 1.0, "Skirt loops", SettingGroup.Quality, SettingType.Int, 0.0, 10.0, 1.0, "", null, "Outline loops around the first layer."),
        D("skirtGap", 3.0, "Skirt gap", SettingGroup.Quality, SettingType.Double, 0.0, 30.0, 0.5, "mm", null, "Distance from the skirt to the model."),
        D("brimWidth", 0.0, "Brim width", SettingGroup.Quality, SettingType.Double, 0.0, 30.0, 0.5, "mm", null, "Extra first-layer outline attached to the model."),
        D("perimeterSpeed", 45.0, "Inner perimeter speed", SettingGroup.Speed, SettingType.Double, 5.0, 300.0, 5.0, "mm/s", null, "Speed of inner walls."),
        D("outerPerimeterSpeed", 25.0, "Outer perimeter speed", SettingGroup.Speed, SettingType.Double, 5.0, 300.0, 5.0, "mm/s", null, "Speed of the visible outer wall."),
        D("infillSpeed", 60.0, "Sparse infill speed", SettingGroup.Speed, SettingType.Double, 5.0, 300.0, 5.0, "mm/s", null, "Speed of sparse infill."),
        D("solidInfillSpeed", 50.0, "Solid infill speed", SettingGroup.Speed, SettingType.Double, 5.0, 300.0, 5.0, "mm/s", null, "Speed of solid infill."),
        D("supportSpeed", 35.0, "Support speed", SettingGroup.Speed, SettingType.Double, 5.0, 300.0, 5.0, "mm/s", null, "Speed of support toolpaths."),
        D("skirtSpeed", 25.0, "Skirt speed", SettingGroup.Speed, SettingType.Double, 5.0, 300.0, 5.0, "mm/s", null, "Speed of skirt and brim."),
        D("travelSpeed", 120.0, "Travel speed", SettingGroup.Speed, SettingType.Double, 20.0, 500.0, 10.0, "mm/s", null, "Speed of non-printing moves."),
        D("firstLayerSpeed", 20.0, "First layer speed", SettingGroup.Speed, SettingType.Double, 5.0, 100.0, 5.0, "mm/s", null, "Speed limit on the first layer."),
        D("fanSpeed", 100.0, "Fan speed", SettingGroup.Speed, SettingType.Double, 0.0, 100.0, 5.0, "%", null, "Part cooling fan speed after the first layers."),
        D("nozzleTemp", 210.0, "Nozzle temperature", SettingGroup.Temperature, SettingType.Double, 150.0, 350.0, 5.0, "C", null, "Hot end temperature."),
        D("nozzleTempFirstLayer", 210.0, "First layer nozzle temperature", SettingGroup.Temperature, SettingType.Double, 150.0, 350.0, 5.0, "C", null, "Hot end temperature for the first layer."),
        D("bedTemp", 60.0, "Bed temperature", SettingGroup.Temperature, SettingType.Double, 0.0, 150.0, 5.0, "C", null, "Heated bed temperature."),
        D("bedTempFirstLayer", 60.0, "First layer bed temperature", SettingGroup.Temperature, SettingType.Double, 0.0, 150.0, 5.0, "C", null, "Heated bed temperature for the first layer."),
        D("fanOffFirstLayers", 1.0, "Fan off for first layers", SettingGroup.Temperature, SettingType.Int, 0.0, 10.0, 1.0, "", null, "Keep the fan off for this many layers."),
        D("retractEnabled", 1.0, "Enable retraction", SettingGroup.Retraction, SettingType.Bool, 0.0, 1.0, 1.0, "", null, "Pull filament back during travel moves."),
        D("retractLength", 1.0, "Retraction length", SettingGroup.Retraction, SettingType.Double, 0.0, 12.0, 0.1, "mm", null, "Filament pulled back before a travel move."),
        D("retractLift", 0.2, "Z hop", SettingGroup.Retraction, SettingType.Double, 0.0, 5.0, 0.05, "mm", null, "Nozzle lift during travel moves."),
        D("retractSpeed", 35.0, "Retraction speed", SettingGroup.Retraction, SettingType.Double, 5.0, 120.0, 5.0, "mm/s", null, "Speed of retraction moves."),
        D("retractMinTravel", 1.5, "Minimum travel for retraction", SettingGroup.Retraction, SettingType.Double, 0.0, 50.0, 0.5, "mm", null, "Travel moves shorter than this do not retract."),
        D("extrusionMultiplier", 1.0, "Extrusion multiplier", SettingGroup.Retraction, SettingType.Double, 0.5, 2.0, 0.01, "", null, "Scales the extruded filament amount."),
    };

    private static readonly Dictionary<string, SettingDef> ByKey = Defs.ToDictionary(d => d.Key);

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

public sealed class Process
{
    public string Name = "Process 1";
    public Settings Settings = new();
    public List<ZRangeOverride> ZRanges = new();

    public Process Clone() => new()
    {
        Name = Name,
        Settings = Settings.Clone(),
        ZRanges = ZRanges.Select(r => r.Clone()).ToList(),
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
