// SlicerStudio - settings model, profiles, Z-range overrides
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Settings.hpp"

#include <cctype>
#include <cmath>

namespace ss {

namespace SettingsTable {

std::string featureName(Feature f) {
    switch (f) {
        case Feature::Travel: return "Travel";
        case Feature::Skirt: return "Skirt";
        case Feature::Brim: return "Brim";
        case Feature::PerimeterOuter: return "PerimeterOuter";
        case Feature::PerimeterInner: return "PerimeterInner";
        case Feature::SolidInfill: return "SolidInfill";
        case Feature::Infill: return "Infill";
        case Feature::Bridge: return "Bridge";
        case Feature::Support: return "Support";
        case Feature::SupportInterface: return "SupportInterface";
        case Feature::GapFill: return "GapFill";
        case Feature::Ironing: return "Ironing";
        case Feature::PrimeTower: return "PrimeTower";
        default: return "Custom";
    }
}

std::string groupName(SettingGroup g) {
    switch (g) {
        case SettingGroup::Printer: return "Printer";
        case SettingGroup::Quality: return "Quality";
        case SettingGroup::Infill: return "Infill";
        case SettingGroup::Support: return "Support";
        case SettingGroup::Speed: return "Speed";
        case SettingGroup::Temperature: return "Temperature";
        case SettingGroup::Cooling: return "Cooling";
        case SettingGroup::Retraction: return "Retraction";
        default: return "Other";
    }
}

const std::vector<std::string>& overrideKeys() {
    static const std::vector<std::string> keys = {
        "layerHeight", "firstLayerHeight", "firstLayerFlow", "lineWidth", "perimeters", "solidTopLayers", "solidBottomLayers",
        "infillDensity", "infillPattern", "infillAngle", "supportEnabled", "supportType", "supportThresholdAngle",
        "supportDensity", "supportXYGap", "supportZGap", "supportSpeed", "outerPerimeterSpeed", "perimeterSpeed",
        "infillSpeed", "solidInfillSpeed", "bridgeSpeed", "skirtLoops", "skirtGap", "brimWidth", "extrusionMultiplier",
        "zContourEnabled", "zContourMinHeight", "zContourMaxHeight", "fanSpeed", "retractEnabled",
        "seamPosition", "ironingEnabled", "ironingSpeed", "ironingFlow", "fuzzySkin", "fuzzySkinThickness",
        "fuzzySkinPointDist", "scarfJoint", "scarfJointLength", "gapFill", "variableWidthWalls",
        "supportInterfaceLayers", "supportInterfaceDensity", "arachneWalls", "arachneMinWidth", "arachneMaxWidth",
        "outerWallWidth", "flowOuterWall", "flowInnerWall", "flowInfill", "flowSolidInfill", "flowSupport",
        "flowSkirt", "flowBridge", "pressureAdvance", "inputShapingEnabled", "inputShapingType", "inputShapingFreqX",
        "inputShapingFreqY", "extruderCount", "primeTowerEnabled", "primeTowerSize", "supportFanAngle",
        "supportGussetAngle",
    };
    return keys;
}

const SettingDef* find(const std::string& key) {
    for (const auto& d : Defs)
        if (d.key == key) return &d;
    return nullptr;
}

} // namespace SettingsTable

Settings::Settings() {
    for (const auto& d : SettingsTable::Defs) values[d.key] = d.def;
    extruders.assign(16, Extruder());
}

Settings::Settings(const Settings& o) : values(o.values), zContourProfile(o.zContourProfile), extruders(o.extruders) {}

Settings& Settings::operator=(const Settings& o) {
    if (this != &o) {
        values = o.values;
        zContourProfile = o.zContourProfile;
        extruders = o.extruders;
    }
    return *this;
}

double Settings::get(const std::string& key) const {
    auto it = values.find(key);
    return it != values.end() ? it->second : 0.0;
}

void Settings::set(const std::string& key, double value) {
    auto it = values.find(key);
    if (it != values.end()) it->second = value;
}

// ---------------------------------------------------------------------------------------
// SettingsDelta

std::vector<std::pair<std::string, double>> SettingsDelta::items() const {
    std::vector<std::pair<std::string, double>> out;
    out.reserve(order_.size());
    for (const auto& k : order_) out.emplace_back(k, values_.at(k));
    return out;
}

bool SettingsDelta::tryGet(const std::string& key, double& value) const {
    auto it = values_.find(key);
    if (it == values_.end()) return false;
    value = it->second;
    return true;
}

double SettingsDelta::get(const std::string& key) const {
    auto it = values_.find(key);
    return it != values_.end() ? it->second : 0.0;
}

double& SettingsDelta::operator[](const std::string& key) {
    if (values_.find(key) == values_.end()) order_.push_back(key);
    return values_[key];
}

void SettingsDelta::remove(const std::string& key) {
    if (values_.erase(key) > 0)
        order_.erase(std::remove(order_.begin(), order_.end(), key), order_.end());
}

void SettingsDelta::clear() {
    order_.clear();
    values_.clear();
}

namespace SettingsOps {

SettingsDelta diff(const Settings& baseSettings, const Settings& modified, double tolerance) {
    SettingsDelta d;
    for (const auto& def : SettingsTable::Defs) {
        double a = baseSettings.get(def.key);
        double b = modified.get(def.key);
        if (std::abs(a - b) > tolerance) d[def.key] = b;
    }
    return d;
}

Settings applyDelta(const Settings& baseSettings, const SettingsDelta& delta) {
    Settings s = baseSettings.clone();
    for (const auto& kv : delta.items())
        if (SettingsTable::find(kv.first) != nullptr) s.set(kv.first, kv.second);
    return s;
}

} // namespace SettingsOps

bool ProcessScripts::isEmpty() const {
    auto blank = [](const std::string& s) {
        for (unsigned char c : s) if (!std::isspace(c)) return false;
        return true;
    };
    return blank(start) && blank(layerChange) && blank(retraction) && blank(toolChange) &&
           blank(processChange) && blank(end) && blank(postProcess);
}

namespace StarterProcesses {

std::vector<Process> defaultProcesses() {
    std::vector<Process> list;

    Process balanced;
    balanced.name = "Balanced 0.20 mm";
    balanced.settings.layerHeight = 0.20;
    balanced.settings.firstLayerHeight = 0.20;
    balanced.settings.perimeters = 2;
    balanced.settings.infillDensity = 20;
    balanced.settings.infillPattern = 0;
    balanced.settings.supportEnabled = 0;
    balanced.settings.zContourEnabled = 0;
    list.push_back(balanced);

    Process fine;
    fine.name = "Fine Detail 0.12 mm";
    fine.settings.layerHeight = 0.12;
    fine.settings.firstLayerHeight = 0.20;
    fine.settings.perimeters = 3;
    fine.settings.infillDensity = 25;
    fine.settings.infillPattern = 1;
    fine.settings.outerPerimeterSpeed = 20;
    fine.settings.perimeterSpeed = 35;
    fine.settings.infillSpeed = 45;
    fine.settings.solidInfillSpeed = 40;
    fine.settings.supportEnabled = 1;
    fine.settings.supportType = 2;
    fine.settings.zContourEnabled = 1;
    fine.settings.zContourMode = 0;
    list.push_back(fine);

    Process strong;
    strong.name = "Strong Tree Supports 0.24 mm";
    strong.settings.layerHeight = 0.24;
    strong.settings.firstLayerHeight = 0.28;
    strong.settings.perimeters = 3;
    strong.settings.solidTopLayers = 4;
    strong.settings.solidBottomLayers = 4;
    strong.settings.infillDensity = 30;
    strong.settings.infillPattern = 2;
    strong.settings.supportEnabled = 1;
    strong.settings.supportType = 2;
    strong.settings.supportThresholdAngle = 50;
    strong.settings.treeBranchDiameter = 2.4;
    strong.settings.treeMergeDistance = 6.0;
    strong.settings.brimWidth = 3.0;
    list.push_back(strong);

    return list;
}

} // namespace StarterProcesses
} // namespace ss
