// SlicerStudio - settings definitions (70 settings in 8 groups)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Settings.hpp"

namespace ss {

SettingDef D(const char* key, double def, const char* label, SettingGroup group, SettingType type,
             double min, double max, double step, const char* suffix,
             std::vector<std::string> enums, const char* tooltip) {
    SettingDef d;
    d.key = key; d.def = def; d.label = label; d.group = group; d.type = type;
    d.min = min; d.max = max; d.step = step; d.suffix = suffix;
    d.enumNames = std::move(enums); d.tooltip = tooltip;
    return d;
}

namespace SettingsTable {
const std::vector<SettingDef> Defs = {
    D("bedSizeX", 370.0, "Bed size X", SettingGroup::Printer, SettingType::Double, 50.0, 2000.0, 1.0, "mm", {}, "Build plate size X (width). Default: 370 mm for the Duet 3 6HC printer."),
    D("bedSizeY", 250.0, "Bed size Y", SettingGroup::Printer, SettingType::Double, 50.0, 2000.0, 1.0, "mm", {}, "Build plate size Y (depth). Default: 250 mm for the Duet 3 6HC printer."),
    D("bedSizeZ", 270.0, "Bed size Z", SettingGroup::Printer, SettingType::Double, 20.0, 2000.0, 1.0, "mm", {}, "Maximum print height. Default: 270 mm for the Duet 3 6HC printer."),
    D("nozzleDiameter", 0.4, "Nozzle diameter", SettingGroup::Printer, SettingType::Double, 0.1, 2.0, 0.05, "mm", {}, "Printer nozzle size. Default: 0.4 mm."),
    D("gcodeFlavor", 0.0, "G-code flavour", SettingGroup::Printer, SettingType::Enum, 0.0, 5.0, 1.0, "", {"Duet RRF 3", "Marlin 2", "Klipper", "Smoothieware", "Repetier", "OctoPrint"}, "Firmware command style of the G-code. Duet RRF 3 (RepRapFirmware 3) is the default for the Duet 3 6HC board."),
    D("repairOnImport", 0.0, "Repair mesh on import", SettingGroup::Printer, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Weld vertices, fix flipped triangles and fill holes when a model is loaded."),
    D("filamentDiameter", 1.75, "Filament diameter", SettingGroup::Printer, SettingType::Double, 1.0, 3.0, 0.01, "mm", {}, "Filament diameter."),
    D("filamentDensity", 1.24, "Filament density", SettingGroup::Printer, SettingType::Double, 0.5, 20.0, 0.01, "g/cm3", {}, "Used for weight estimates."),
    D("layerHeight", 0.2, "Layer height", SettingGroup::Quality, SettingType::Double, 0.04, 0.8, 0.01, "mm", {}, "Layer height for the whole print."),
    D("firstLayerHeight", 0.25, "First layer height", SettingGroup::Quality, SettingType::Double, 0.04, 1.2, 0.01, "mm", {}, "Thicker first layer improves adhesion."),
    D("lineWidth", 0.42, "Extrusion width", SettingGroup::Quality, SettingType::Double, 0.1, 2.0, 0.01, "mm", {}, "Width of one printed line."),
    D("perimeters", 2.0, "Perimeters", SettingGroup::Quality, SettingType::Int, 0.0, 20.0, 1.0, "", {}, "Number of walls around each layer."),
    D("solidTopLayers", 3.0, "Top solid layers", SettingGroup::Quality, SettingType::Int, 0.0, 30.0, 1.0, "", {}, "Solid layers at the top of the model."),
    D("solidBottomLayers", 3.0, "Bottom solid layers", SettingGroup::Quality, SettingType::Int, 0.0, 30.0, 1.0, "", {}, "Solid layers at the bottom of the model."),
    D("zContourEnabled", 0.0, "Enable Z-axis contouring", SettingGroup::Quality, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Vary layer height along Z: thin layers on curved or overhanging areas, thick layers on straight walls."),
    D("zContourMode", 0.0, "Contouring mode", SettingGroup::Quality, SettingType::Enum, 0.0, 1.0, 1.0, "", {"Automatic", "Manual profile"}, "Automatic follows the model geometry. Manual profile follows the Z contour table."),
    D("zContourMinHeight", 0.08, "Minimum layer height", SettingGroup::Quality, SettingType::Double, 0.03, 0.6, 0.01, "mm", {}, "Thinnest layer allowed by Z-axis contouring."),
    D("zContourMaxHeight", 0.32, "Maximum layer height", SettingGroup::Quality, SettingType::Double, 0.05, 0.8, 0.01, "mm", {}, "Thickest layer allowed by Z-axis contouring."),
    D("zContourDetail", 1.0, "Detail strength", SettingGroup::Quality, SettingType::Double, 0.1, 3.0, 0.05, "", {}, "How strongly contouring reacts to slopes and overhangs."),
    D("zContourSmooth", 2.0, "Smoothing passes", SettingGroup::Quality, SettingType::Int, 0.0, 10.0, 1.0, "", {}, "Smooths layer height changes along Z."),
    D("seamPosition", 0.0, "Seam position", SettingGroup::Quality, SettingType::Enum, 0.0, 3.0, 1.0, "", {"Nearest", "Aligned", "Rear", "Random"}, "Where each outer wall loop starts and ends. Painted seam points override this."),
    D("ironingEnabled", 0.0, "Ironing", SettingGroup::Quality, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Pass the hot nozzle slowly over top surfaces with a small flow to smooth them."),
    D("ironingSpeed", 25.0, "Ironing speed", SettingGroup::Quality, SettingType::Double, 5.0, 150.0, 5.0, "mm/s", {}, "Speed of ironing moves."),
    D("ironingFlow", 10.0, "Ironing flow", SettingGroup::Quality, SettingType::Double, 0.0, 50.0, 1.0, "%", {}, "Extrusion during ironing, as a percentage of a normal line."),
    D("fuzzySkin", 0.0, "Fuzzy skin", SettingGroup::Quality, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Move the outer wall in and out to give a rough surface."),
    D("fuzzySkinThickness", 0.3, "Fuzzy skin thickness", SettingGroup::Quality, SettingType::Double, 0.05, 2.0, 0.05, "mm", {}, "How far the outer wall moves in and out."),
    D("fuzzySkinPointDist", 0.8, "Fuzzy skin point distance", SettingGroup::Quality, SettingType::Double, 0.1, 5.0, 0.1, "mm", {}, "Distance between fuzzy skin points along the wall."),
    D("scarfJoint", 0.0, "Scarf joint", SettingGroup::Quality, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Taper the extrusion at the outer wall seam to make the seam less visible."),
    D("scarfJointLength", 12.0, "Scarf joint length", SettingGroup::Quality, SettingType::Double, 2.0, 60.0, 1.0, "mm", {}, "Length of the tapered seam ramp."),
    D("gapFill", 0.0, "Gap fill", SettingGroup::Quality, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Fill small gaps left between solid infill lines and the boundary."),
    D("variableWidthWalls", 0.0, "Variable-width walls", SettingGroup::Quality, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Add a thin-wall loop with a reduced line width where fixed perimeters cannot fill the wall."),
    D("infillDensity", 20.0, "Infill density", SettingGroup::Infill, SettingType::Double, 0.0, 100.0, 1.0, "%", {}, "Sparse infill density. 100% is solid."),
    D("infillPattern", 0.0, "Infill pattern", SettingGroup::Infill, SettingType::Enum, 0.0, 8.0, 1.0, "", {"Rectilinear", "Grid", "Triangles", "Concentric", "Gyroid", "Cubic", "3D honeycomb", "Lightning", "Adaptive cubic"}, "Sparse infill shape."),
    D("infillAngle", 45.0, "Infill angle", SettingGroup::Infill, SettingType::Double, 0.0, 180.0, 5.0, "deg", {}, "Direction of the infill lines."),
    D("supportEnabled", 0.0, "Generate supports", SettingGroup::Support, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Print support structures under overhangs."),
    D("supportType", 0.0, "Support type", SettingGroup::Support, SettingType::Enum, 0.0, 3.0, 1.0, "", {"Grid", "Snug", "Tree organic", "Tree slim"}, "Grid builds columns with a sparse hatch. Snug prints solid columns close to the model. Tree organic grows merging branches. Tree slim grows thinner branches."),
    D("supportInterfaceLayers", 2.0, "Support interface layers", SettingGroup::Support, SettingType::Int, 0.0, 10.0, 1.0, "", {}, "Number of dense roof layers at the top of each support area."),
    D("supportInterfaceDensity", 80.0, "Support interface density", SettingGroup::Support, SettingType::Double, 20.0, 100.0, 5.0, "%", {}, "Fill density of the dense support roof layers."),
    D("supportThresholdAngle", 45.0, "Overhang angle", SettingGroup::Support, SettingType::Double, 0.0, 85.0, 1.0, "deg", {}, "Faces flatter than this angle from vertical get support."),
    D("supportDensity", 15.0, "Support density", SettingGroup::Support, SettingType::Double, 2.0, 100.0, 1.0, "%", {}, "Fill density of the support structure."),
    D("supportXYGap", 0.8, "Support X/Y gap", SettingGroup::Support, SettingType::Double, 0.0, 10.0, 0.1, "mm", {}, "Clearance between support and model walls."),
    D("supportZGap", 0.2, "Support Z gap", SettingGroup::Support, SettingType::Double, 0.0, 5.0, 0.05, "mm", {}, "Clearance between support top and the overhang."),
    D("treeBranchAngle", 40.0, "Tree branch angle", SettingGroup::Support, SettingType::Double, 5.0, 80.0, 1.0, "deg", {}, "Maximum lean of a tree branch from vertical."),
    D("treeBranchDiameter", 2.0, "Tree branch diameter", SettingGroup::Support, SettingType::Double, 0.6, 10.0, 0.1, "mm", {}, "Diameter of a single tree branch."),
    D("treeTipDiameter", 0.8, "Tree tip diameter", SettingGroup::Support, SettingType::Double, 0.3, 5.0, 0.1, "mm", {}, "Diameter of the contact tip at the model."),
    D("treeMergeDistance", 5.0, "Tree merge distance", SettingGroup::Support, SettingType::Double, 0.5, 30.0, 0.5, "mm", {}, "Branches closer than this merge into one."),
    D("skirtLoops", 1.0, "Skirt loops", SettingGroup::Quality, SettingType::Int, 0.0, 10.0, 1.0, "", {}, "Outline loops around the first layer."),
    D("skirtGap", 3.0, "Skirt gap", SettingGroup::Quality, SettingType::Double, 0.0, 30.0, 0.5, "mm", {}, "Distance from the skirt to the model."),
    D("brimWidth", 0.0, "Brim width", SettingGroup::Quality, SettingType::Double, 0.0, 30.0, 0.5, "mm", {}, "Extra first-layer outline attached to the model."),
    D("perimeterSpeed", 45.0, "Inner perimeter speed", SettingGroup::Speed, SettingType::Double, 5.0, 300.0, 5.0, "mm/s", {}, "Speed of inner walls."),
    D("outerPerimeterSpeed", 25.0, "Outer perimeter speed", SettingGroup::Speed, SettingType::Double, 5.0, 300.0, 5.0, "mm/s", {}, "Speed of the visible outer wall."),
    D("infillSpeed", 60.0, "Sparse infill speed", SettingGroup::Speed, SettingType::Double, 5.0, 300.0, 5.0, "mm/s", {}, "Speed of sparse infill."),
    D("solidInfillSpeed", 50.0, "Solid infill speed", SettingGroup::Speed, SettingType::Double, 5.0, 300.0, 5.0, "mm/s", {}, "Speed of solid infill."),
    D("supportSpeed", 35.0, "Support speed", SettingGroup::Speed, SettingType::Double, 5.0, 300.0, 5.0, "mm/s", {}, "Speed of support toolpaths."),
    D("skirtSpeed", 25.0, "Skirt speed", SettingGroup::Speed, SettingType::Double, 5.0, 300.0, 5.0, "mm/s", {}, "Speed of skirt and brim."),
    D("travelSpeed", 120.0, "Travel speed", SettingGroup::Speed, SettingType::Double, 20.0, 500.0, 10.0, "mm/s", {}, "Speed of non-printing moves."),
    D("firstLayerSpeed", 20.0, "First layer speed", SettingGroup::Speed, SettingType::Double, 5.0, 100.0, 5.0, "mm/s", {}, "Speed limit on the first layer."),
    D("fanSpeed", 100.0, "Fan speed", SettingGroup::Cooling, SettingType::Double, 0.0, 100.0, 5.0, "%", {}, "Part cooling fan speed after the first layers."),
    D("fanEnabled", 1.0, "Part cooling fan", SettingGroup::Cooling, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Turn the part cooling fan on or off. Off = the fan is never started; G-code only sends M107 (fan off)."),
    D("nozzleTemp", 210.0, "Nozzle temperature", SettingGroup::Temperature, SettingType::Double, 150.0, 350.0, 5.0, "C", {}, "Hot end temperature."),
    D("nozzleTempFirstLayer", 210.0, "First layer nozzle temperature", SettingGroup::Temperature, SettingType::Double, 150.0, 350.0, 5.0, "C", {}, "Hot end temperature for the first layer."),
    D("bedTemp", 60.0, "Bed temperature", SettingGroup::Temperature, SettingType::Double, 0.0, 150.0, 5.0, "C", {}, "Heated bed temperature."),
    D("bedTempFirstLayer", 60.0, "First layer bed temperature", SettingGroup::Temperature, SettingType::Double, 0.0, 150.0, 5.0, "C", {}, "Heated bed temperature for the first layer."),
    D("fanOffFirstLayers", 1.0, "Fan off for first layers", SettingGroup::Cooling, SettingType::Int, 0.0, 10.0, 1.0, "", {}, "Keep the fan off for this many layers."),
    D("retractEnabled", 1.0, "Enable retraction", SettingGroup::Retraction, SettingType::Bool, 0.0, 1.0, 1.0, "", {}, "Pull filament back during travel moves."),
    D("retractLength", 1.0, "Retraction length", SettingGroup::Retraction, SettingType::Double, 0.0, 12.0, 0.1, "mm", {}, "Filament pulled back before a travel move."),
    D("retractLift", 0.2, "Z hop", SettingGroup::Retraction, SettingType::Double, 0.0, 5.0, 0.05, "mm", {}, "Nozzle lift during travel moves."),
    D("retractSpeed", 35.0, "Retraction speed", SettingGroup::Retraction, SettingType::Double, 5.0, 120.0, 5.0, "mm/s", {}, "Speed of retraction moves."),
    D("retractMinTravel", 1.5, "Minimum travel for retraction", SettingGroup::Retraction, SettingType::Double, 0.0, 50.0, 0.5, "mm", {}, "Travel moves shorter than this do not retract."),
    D("extrusionMultiplier", 1.0, "Extrusion multiplier", SettingGroup::Retraction, SettingType::Double, 0.5, 2.0, 0.01, "", {}, "Scales the extruded filament amount."),
};
} // namespace SettingsTable
} // namespace ss
