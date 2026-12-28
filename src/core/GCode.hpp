// SlicerStudio - G-code writer (Duet RRF 3, Marlin 2, Klipper, Smoothieware, Repetier, OctoPrint)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Slicer.hpp"

#include <string>
#include <vector>

namespace ss {

namespace GCodeWriter {
extern const std::vector<std::string> FlavorNames;

std::string flavorName(const Settings& s);
// Fan command for the selected flavour.
std::string fanOnCommand(const Settings& s);
// Replaces the script tokens: {nozzleTemp}, {bedTemp}, {fanSpeed}, {layerHeight}, {model}, {layer}, {z}, {file}.
std::string applyScript(const std::string& script, const Settings& s, const std::string& modelName,
    int layer = 0, double z = 0.0, const std::string& file = "");
std::string writeGcode(const SliceResult& result, const Settings& s, const std::string& modelName,
    const Process* process = nullptr);
} // namespace GCodeWriter

// Printer and filament profiles (save / load JSON).
struct PrinterProfile {
    std::string name = "My printer";
    std::string printer = "Duet 3 6HC (SBC mode)";
    double bedX = 370, bedY = 250, bedZ = 270;
    double nozzle = 0.4;
    int flavor = 0;
    std::string filamentName = "PLA";
    double filamentDiameter = 1.75;
    double filamentDensity = 1.24;
    double nozzleTemp = 210, nozzleTempFirstLayer = 210;
    double bedTemp = 60, bedTempFirstLayer = 60;

    PrinterProfile clone() const { return *this; }
    static PrinterProfile defaultDuet() { return PrinterProfile(); }
    static PrinterProfile fromSettings(const Settings& s, const std::string& name, const std::string& printer, const std::string& filament);
    void applyTo(Settings& s) const;
    bool save(const std::string& path) const;
    static bool load(const std::string& path, PrinterProfile& out);
    // Imports an OrcaSlicer / Bambu Studio JSON profile or a PrusaSlicer / Orca INI config.
    static bool importExternal(const std::string& path, PrinterProfile& out, std::string* format = nullptr);
};

namespace ProfileStore {
std::string defaultDirectory();
// Application configuration file (processes and active process). Kept in user app-data so
// it survives uninstall and upgrade.
std::string configurationPath();
std::string fileNameFor(const std::string& name);
bool save(const PrinterProfile& profile, const std::string& directory, std::string& path);
std::vector<PrinterProfile> loadAll(const std::string& directory);
bool ensureDefaultProfile(const std::string& directory);
PrinterProfile defaultProfile();
} // namespace ProfileStore

} // namespace ss
