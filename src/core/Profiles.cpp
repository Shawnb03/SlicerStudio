// SlicerStudio - printer and filament profiles (save / load JSON)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "GCode.hpp"

#include "GCode.hpp"
#include "Slicer.hpp"

#include <json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace ss {

namespace {

using json = nlohmann::json;

json profileToJson(const PrinterProfile& p) {
    json o = json::object();
    int fl = std::clamp(p.flavor, 0, (int)GCodeWriter::FlavorNames.size() - 1);
    o["type"] = "printer-filament";
    o["version"] = Slicer::VERSION;
    o["name"] = p.name;
    o["printer"] = p.printer;
    o["bedX"] = p.bedX;
    o["bedY"] = p.bedY;
    o["bedZ"] = p.bedZ;
    o["nozzle"] = p.nozzle;
    o["flavor"] = p.flavor;
    o["flavorName"] = GCodeWriter::FlavorNames[fl];
    o["filamentName"] = p.filamentName;
    o["filamentDiameter"] = p.filamentDiameter;
    o["filamentDensity"] = p.filamentDensity;
    o["nozzleTemp"] = p.nozzleTemp;
    o["nozzleTempFirstLayer"] = p.nozzleTempFirstLayer;
    o["bedTemp"] = p.bedTemp;
    o["bedTempFirstLayer"] = p.bedTempFirstLayer;
    return o;
}

bool profileFromJson(const json& o, PrinterProfile& out) {
    if (!o.is_object()) return false;
    if (o.contains("type") && o["type"].is_string() && o["type"].get<std::string>() != "printer-filament")
        return false;
    auto D = [&o](const char* key, double def) {
        auto it = o.find(key);
        return (it != o.end() && it->is_number()) ? it->get<double>() : def;
    };
    auto S = [&o](const char* key, const std::string& def) {
        auto it = o.find(key);
        return (it != o.end() && it->is_string()) ? it->get<std::string>() : def;
    };
    PrinterProfile p;
    p.name = S("name", "Profile");
    p.printer = S("printer", "");
    p.bedX = D("bedX", 370);
    p.bedY = D("bedY", 250);
    p.bedZ = D("bedZ", 270);
    p.nozzle = D("nozzle", 0.4);
    p.flavor = (int)std::llround(D("flavor", 0));
    p.filamentName = S("filamentName", "PLA");
    p.filamentDiameter = D("filamentDiameter", 1.75);
    p.filamentDensity = D("filamentDensity", 1.24);
    p.nozzleTemp = D("nozzleTemp", 210);
    p.nozzleTempFirstLayer = D("nozzleTempFirstLayer", 210);
    p.bedTemp = D("bedTemp", 60);
    p.bedTempFirstLayer = D("bedTempFirstLayer", 60);
    if (p.flavor < 0 || p.flavor >= (int)GCodeWriter::FlavorNames.size()) p.flavor = 0;
    out = p;
    return true;
}

std::string trimSpace(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string lowerAscii(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

} // namespace

PrinterProfile PrinterProfile::fromSettings(const Settings& s, const std::string& name, const std::string& printer, const std::string& filament) {
    PrinterProfile p;
    p.name = name;
    p.printer = printer;
    p.bedX = (double)s.bedSizeX;
    p.bedY = (double)s.bedSizeY;
    p.bedZ = (double)s.bedSizeZ;
    p.nozzle = (double)s.nozzleDiameter;
    p.flavor = (int)std::llround((double)s.gcodeFlavor);
    p.filamentName = filament;
    p.filamentDiameter = (double)s.filamentDiameter;
    p.filamentDensity = (double)s.filamentDensity;
    p.nozzleTemp = (double)s.nozzleTemp;
    p.nozzleTempFirstLayer = (double)s.nozzleTempFirstLayer;
    p.bedTemp = (double)s.bedTemp;
    p.bedTempFirstLayer = (double)s.bedTempFirstLayer;
    return p;
}

// Writes the printer and filament values into a settings object.
void PrinterProfile::applyTo(Settings& s) const {
    s.bedSizeX = std::max(20.0, bedX);
    s.bedSizeY = std::max(20.0, bedY);
    s.bedSizeZ = std::max(10.0, bedZ);
    s.nozzleDiameter = Math::clamp(nozzle, 0.1, 2.0);
    s.gcodeFlavor = std::clamp(flavor, 0, (int)GCodeWriter::FlavorNames.size() - 1);
    s.filamentDiameter = std::max(0.5, filamentDiameter);
    s.filamentDensity = std::max(0.5, filamentDensity);
    s.nozzleTemp = nozzleTemp;
    s.nozzleTempFirstLayer = nozzleTempFirstLayer;
    s.bedTemp = bedTemp;
    s.bedTempFirstLayer = bedTempFirstLayer;
}

bool PrinterProfile::save(const std::string& path) const {
    try {
        std::filesystem::path p(path);
        std::filesystem::path parent = p.parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        std::ofstream f(path, std::ios::binary);
        if (!f) return false;
        f << profileToJson(*this).dump(2);
        return (bool)f;
    } catch (...) {
        return false;
    }
}

bool PrinterProfile::load(const std::string& path, PrinterProfile& out) {
    try {
        std::ifstream f(path);
        if (!f) return false;
        json j;
        f >> j;
        return profileFromJson(j, out);
    } catch (...) {
        return false;
    }
}

namespace ProfileStore {

std::string defaultDirectory() {
    std::string appData;
#ifdef _WIN32
    const char* a = std::getenv("APPDATA");
    if (!a || !*a) a = std::getenv("USERPROFILE");
    if (a) appData = a;
#else
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        appData = xdg;
    } else {
        const char* home = std::getenv("HOME");
        if (home && *home) appData = std::string(home) + "/.config";
    }
#endif
    if (appData.empty()) appData = ".";
    return (std::filesystem::path(appData) / "SlicerStudio" / "profiles").string();
}

std::string fileNameFor(const std::string& name) {
    std::string s = trimSpace(name);
    for (char& c : s) {
        unsigned char uc = (unsigned char)c;
        if (!std::isalnum(uc) && c != '-' && c != '_' && c != ' ') c = '_';
    }
    s = trimSpace(s);
    if (s.empty()) s = "profile";
    return s + ".json";
}

bool save(const PrinterProfile& profile, const std::string& directory, std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    path = (std::filesystem::path(directory) / fileNameFor(profile.name)).string();
    return profile.save(path);
}

std::vector<PrinterProfile> loadAll(const std::string& directory) {
    std::vector<PrinterProfile> list;
    std::error_code ec;
    if (!std::filesystem::exists(directory, ec)) return list;
    std::filesystem::directory_iterator it(directory, ec), end;
    if (ec) return list;
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        if (lowerAscii(it->path().extension().string()) != ".json") continue;
        PrinterProfile p;
        if (PrinterProfile::load(it->path().string(), p)) list.push_back(p);
    }
    std::sort(list.begin(), list.end(), [](const PrinterProfile& a, const PrinterProfile& b) {
        return lowerAscii(a.name) < lowerAscii(b.name);
    });
    return list;
}

bool ensureDefaultProfile(const std::string& directory) {
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    std::string path = (std::filesystem::path(directory) / "Duet 3 6HC - 0.4 PLA.json").string();
    if (std::filesystem::exists(path, ec)) return true;
    return defaultProfile().save(path);
}

PrinterProfile defaultProfile() {
    PrinterProfile p = PrinterProfile::defaultDuet();
    p.name = "Duet 3 6HC - 0.4 PLA";
    return p;
}

} // namespace ProfileStore

} // namespace ss
