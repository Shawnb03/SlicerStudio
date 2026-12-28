// SlicerStudio - settings model, profiles, Z-range overrides
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Geometry.hpp"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ss {

// One extruder / tool (up to 16 tools on a multi-extruder printer).
struct Extruder {
    std::string material = "PLA";
    std::string color = "#7aaae6";
    double nozzle = 0.4;
    double filamentDiameter = 1.75;
    double filamentDensity = 1.24;
    double nozzleTemp = 210;
    double nozzleTempFirstLayer = 210;
};

// Printed toolpath feature types. Order is stable (used for colours and G-code TYPE tags).
enum class Feature {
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
    PrimeTower,
    Count
};
constexpr int FEATURE_COUNT = (int)Feature::Count;

enum class SettingGroup { Printer = 0, Quality, Infill, Support, Speed, Temperature, Cooling, Retraction, Count };
enum class SettingType { Double = 0, Int, Bool, Enum };

struct SettingDef {
    std::string key;
    double def = 0;
    std::string label;
    SettingGroup group = SettingGroup::Printer;
    SettingType type = SettingType::Double;
    double min = 0, max = 0, step = 0;
    std::string suffix;
    std::vector<std::string> enumNames;
    std::string tooltip;
};

namespace SettingsTable {
extern const std::vector<SettingDef> Defs;
const std::vector<std::string>& overrideKeys();
std::string featureName(Feature f);
std::string groupName(SettingGroup g);
const SettingDef* find(const std::string& key);
} // namespace SettingsTable

class Settings {
public:
    // Reference to one setting value in the settings map; allows s.layerHeight = 0.2 syntax.
    class Ref {
        Settings* owner_;
        const char* key_;
        friend class Settings;
        Ref(Settings* o, const char* k) : owner_(o), key_(k) {}
    public:
        operator double() const { return owner_->get(key_); }
        Ref& operator=(double v) { owner_->set(key_, v); return *this; }
        Ref& operator=(const Ref& o) { return *this = (double)o; }
    };

    std::map<std::string, double> values;
    // Manual profile for Z-axis contouring: (Z in mm, layer height in mm), sorted by Z.
    std::vector<Vec2> zContourProfile;
    // Per-tool settings (tool 0 = main filament; tools 1..15 are extra extruders).
    std::vector<Extruder> extruders;

    Settings();
    Settings(const Settings& o);
    Settings& operator=(const Settings& o);

    double get(const std::string& key) const;
    void set(const std::string& key, double value);
    int getInt(const std::string& key) const { return (int)std::llround(get(key)); }
    bool getBool(const std::string& key) const { return get(key) > 0.5; }
    const std::map<std::string, double>& all() const { return values; }
    Settings clone() const { return *this; }

    Ref bedSizeX{this, "bedSizeX"};
    Ref bedSizeY{this, "bedSizeY"};
    Ref bedSizeZ{this, "bedSizeZ"};
    Ref nozzleDiameter{this, "nozzleDiameter"};
    Ref gcodeFlavor{this, "gcodeFlavor"};
    Ref slicingEngine{this, "slicingEngine"};
    Ref repairOnImport{this, "repairOnImport"};
    Ref filamentDiameter{this, "filamentDiameter"};
    Ref filamentDensity{this, "filamentDensity"};
    Ref layerHeight{this, "layerHeight"};
    Ref firstLayerHeight{this, "firstLayerHeight"};
    Ref lineWidth{this, "lineWidth"};
    Ref perimeters{this, "perimeters"};
    Ref solidTopLayers{this, "solidTopLayers"};
    Ref solidBottomLayers{this, "solidBottomLayers"};
    Ref zContourEnabled{this, "zContourEnabled"};
    Ref zContourMode{this, "zContourMode"};
    Ref zContourMinHeight{this, "zContourMinHeight"};
    Ref zContourMaxHeight{this, "zContourMaxHeight"};
    Ref zContourDetail{this, "zContourDetail"};
    Ref zContourSmooth{this, "zContourSmooth"};
    Ref seamPosition{this, "seamPosition"};
    Ref ironingEnabled{this, "ironingEnabled"};
    Ref ironingSpeed{this, "ironingSpeed"};
    Ref ironingFlow{this, "ironingFlow"};
    Ref fuzzySkin{this, "fuzzySkin"};
    Ref fuzzySkinThickness{this, "fuzzySkinThickness"};
    Ref fuzzySkinPointDist{this, "fuzzySkinPointDist"};
    Ref scarfJoint{this, "scarfJoint"};
    Ref scarfJointLength{this, "scarfJointLength"};
    Ref gapFill{this, "gapFill"};
    Ref variableWidthWalls{this, "variableWidthWalls"};
    Ref infillDensity{this, "infillDensity"};
    Ref infillPattern{this, "infillPattern"};
    Ref infillAngle{this, "infillAngle"};
    Ref supportEnabled{this, "supportEnabled"};
    Ref supportType{this, "supportType"};
    Ref supportInterfaceLayers{this, "supportInterfaceLayers"};
    Ref supportInterfaceDensity{this, "supportInterfaceDensity"};
    Ref supportThresholdAngle{this, "supportThresholdAngle"};
    Ref supportDensity{this, "supportDensity"};
    Ref supportXYGap{this, "supportXYGap"};
    Ref supportZGap{this, "supportZGap"};
    Ref treeBranchAngle{this, "treeBranchAngle"};
    Ref treeBranchDiameter{this, "treeBranchDiameter"};
    Ref treeTipDiameter{this, "treeTipDiameter"};
    Ref treeMergeDistance{this, "treeMergeDistance"};
    Ref skirtLoops{this, "skirtLoops"};
    Ref skirtGap{this, "skirtGap"};
    Ref brimWidth{this, "brimWidth"};
    Ref perimeterSpeed{this, "perimeterSpeed"};
    Ref outerPerimeterSpeed{this, "outerPerimeterSpeed"};
    Ref infillSpeed{this, "infillSpeed"};
    Ref solidInfillSpeed{this, "solidInfillSpeed"};
    Ref supportSpeed{this, "supportSpeed"};
    Ref skirtSpeed{this, "skirtSpeed"};
    Ref travelSpeed{this, "travelSpeed"};
    Ref firstLayerSpeed{this, "firstLayerSpeed"};
    Ref fanSpeed{this, "fanSpeed"};
    Ref fanEnabled{this, "fanEnabled"};
    Ref nozzleTemp{this, "nozzleTemp"};
    Ref nozzleTempFirstLayer{this, "nozzleTempFirstLayer"};
    Ref bedTemp{this, "bedTemp"};
    Ref bedTempFirstLayer{this, "bedTempFirstLayer"};
    Ref fanOffFirstLayers{this, "fanOffFirstLayers"};
    Ref retractEnabled{this, "retractEnabled"};
    Ref retractLength{this, "retractLength"};
    Ref retractLift{this, "retractLift"};
    Ref retractSpeed{this, "retractSpeed"};
    Ref retractMinTravel{this, "retractMinTravel"};
    Ref extrusionMultiplier{this, "extrusionMultiplier"};
    Ref firstLayerFlow{this, "firstLayerFlow"};
    Ref arachneWalls{this, "arachneWalls"};
    Ref arachneMinWidth{this, "arachneMinWidth"};
    Ref arachneMaxWidth{this, "arachneMaxWidth"};
    Ref extruderCount{this, "extruderCount"};
    Ref primeTowerEnabled{this, "primeTowerEnabled"};
    Ref primeTowerSize{this, "primeTowerSize"};
    Ref pressureAdvance{this, "pressureAdvance"};
    Ref inputShapingEnabled{this, "inputShapingEnabled"};
    Ref inputShapingType{this, "inputShapingType"};
    Ref inputShapingFreqX{this, "inputShapingFreqX"};
    Ref inputShapingFreqY{this, "inputShapingFreqY"};
    Ref flowOuterWall{this, "flowOuterWall"};
    Ref flowInnerWall{this, "flowInnerWall"};
    Ref flowInfill{this, "flowInfill"};
    Ref flowSolidInfill{this, "flowSolidInfill"};
    Ref flowSupport{this, "flowSupport"};
    Ref flowSkirt{this, "flowSkirt"};
    Ref bridgeSpeed{this, "bridgeSpeed"};
    Ref flowBridge{this, "flowBridge"};
    Ref outerWallWidth{this, "outerWallWidth"};
    Ref supportFanAngle{this, "supportFanAngle"};
    Ref supportGussetAngle{this, "supportGussetAngle"};
};

// Set of setting keys that differ from a base profile.
class SettingsDelta {
    std::vector<std::string> order_;
    std::map<std::string, double> values_;
public:
    int count() const { return (int)values_.size(); }
    bool isEmpty() const { return values_.empty(); }
    const std::vector<std::string>& keys() const { return order_; }
    std::vector<std::pair<std::string, double>> items() const;
    bool contains(const std::string& key) const { return values_.count(key) != 0; }
    bool tryGet(const std::string& key, double& value) const;
    double get(const std::string& key) const;
    double& operator[](const std::string& key);
    double operator[](const std::string& key) const { return get(key); }
    void remove(const std::string& key);
    void clear();
    SettingsDelta clone() const { return *this; }
};

namespace SettingsOps {
SettingsDelta diff(const Settings& baseSettings, const Settings& modified, double tolerance = 1e-9);
Settings applyDelta(const Settings& baseSettings, const SettingsDelta& delta);
} // namespace SettingsOps

// Simplify3D-style variable settings: override selected settings inside a Z interval.
struct ZRangeOverride {
    double startZ = 0, endZ = 0;
    SettingsDelta values;
    ZRangeOverride clone() const { ZRangeOverride r; r.startZ = startZ; r.endZ = endZ; r.values = values; return r; }
};

// Scripts of a process. Empty text = use the built-in script.
struct ProcessScripts {
    std::string start, layerChange, retraction, toolChange, processChange, end, postProcess;
    bool isEmpty() const;
};

struct Process {
    std::string name = "Process 1";
    Settings settings;
    std::vector<ZRangeOverride> zRanges;
    ProcessScripts scripts;
    Process clone() const {
        Process p;
        p.name = name; p.settings = settings; p.scripts = scripts;
        for (const auto& r : zRanges) p.zRanges.push_back(r.clone());
        return p;
    }
};

namespace StarterProcesses {
std::vector<Process> defaultProcesses();
}

} // namespace ss
