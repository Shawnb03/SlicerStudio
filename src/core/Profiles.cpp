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
#include <map>
#include <sstream>
#include <string>
#include <vector>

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

const json* findKeyRecursive(const json& j, const std::string& key) {
    if (!j.is_object()) return nullptr;
    auto it = j.find(key);
    if (it != j.end()) return &(*it);
    for (auto c = j.begin(); c != j.end(); ++c) {
        if (c.value().is_object()) {
            if (const json* r = findKeyRecursive(c.value(), key)) return r;
        }
    }
    return nullptr;
}

double jsonNum(const json& v, double def) {
    if (v.is_number()) return v.get<double>();
    if (v.is_boolean()) return v.get<bool>() ? 1.0 : 0.0;
    if (v.is_string()) {
        try {
            size_t pos = 0;
            double d = std::stod(v.get<std::string>(), &pos);
            if (pos > 0) return d;
        } catch (...) {
        }
        return def;
    }
    if (v.is_array() && !v.empty()) return jsonNum(v[0], def);
    return def;
}

std::string jsonStr(const json& v, const std::string& def) {
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number()) return std::to_string(v.get<double>());
    if (v.is_array() && !v.empty()) return jsonStr(v[0], def);
    return def;
}

// Parses bed shapes such as "0x0,256x256", "0x0,200x0,200x200,0x200" or ["0x0","256x256"].
bool parseBedShape(const std::string& text, double& bedX, double& bedY) {
    std::string s = text;
    for (char& c : s) {
        if (c == 'x' || c == 'X' || c == ',' || c == '[' || c == ']' || c == '"') c = ' ';
    }
    std::istringstream is(s);
    std::vector<double> nums;
    double v;
    while (is >> v) nums.push_back(v);
    if (nums.size() < 2) return false;
    double mx = 0, my = 0;
    for (size_t i = 0; i + 1 < nums.size(); i += 2) {
        mx = std::max(mx, nums[i]);
        my = std::max(my, nums[i + 1]);
    }
    if (mx <= 1.0 || my <= 1.0) return false;
    bedX = mx;
    bedY = my;
    return true;
}

int flavorFromName(const std::string& raw) {
    std::string f = lowerAscii(raw);
    if (f.find("marlin") != std::string::npos) return 1;
    if (f.find("klipper") != std::string::npos) return 2;
    if (f.find("smoothie") != std::string::npos) return 3;
    if (f.find("repetier") != std::string::npos) return 4;
    if (f.find("octoprint") != std::string::npos) return 5;
    return 0;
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

bool PrinterProfile::importExternal(const std::string& path, PrinterProfile& out, std::string* format) {
    try {
        std::ifstream f(path);
        if (!f) return false;
        std::stringstream ss;
        ss << f.rdbuf();
        std::string text = ss.str();
        size_t first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return false;
        PrinterProfile p;
        std::filesystem::path fp(path);
        p.name = fp.stem().string();
        p.printer = p.name;
        bool recognized = false;

        if (text[first] == '{') {
            // OrcaSlicer / Bambu Studio JSON printer or process profile.
            json j = json::parse(text);
            if (!j.is_object()) return false;
            if (format) *format = "OrcaSlicer/Bambu JSON";
            auto S = [&](const char* key, const std::string& def) {
                const json* v = findKeyRecursive(j, key);
                return v ? jsonStr(*v, def) : def;
            };
            auto D = [&](const char* key, double def, bool* found = nullptr) {
                const json* v = findKeyRecursive(j, key);
                if (found) *found = v != nullptr;
                return v ? jsonNum(*v, def) : def;
            };
            std::string nm = S("printer_settings_id", "");
            if (nm.empty()) nm = S("printer_model", "");
            if (nm.empty()) nm = S("name", p.name);
            p.name = nm;
            std::string pm = S("printer_model", "");
            p.printer = pm.empty() ? nm : pm;
            bool found = false;
            double val = 0;
            for (const char* key : {"printable_area", "bed_shape", "printable_area_fallback"}) {
                const json* v = findKeyRecursive(j, key);
                if (!v) continue;
                std::string shape;
                if (v->is_array()) {
                    for (const auto& e : *v) shape += jsonStr(e, "") + ",";
                } else {
                    shape = jsonStr(*v, "");
                }
                if (parseBedShape(shape, p.bedX, p.bedY)) { recognized = true; break; }
            }
            if (D("printable_height", 0, &found) > 0 && found) { p.bedZ = D("printable_height", p.bedZ); recognized = true; }
            if (D("max_print_height", 0, &found) > 0 && found) { p.bedZ = D("max_print_height", p.bedZ); recognized = true; }
            val = D("nozzle_diameter", 0, &found);
            if (found && val > 0) { p.nozzle = val; recognized = true; }
            val = D("filament_diameter", 0, &found);
            if (found && val > 0) { p.filamentDiameter = val; recognized = true; }
            val = D("filament_density", 0, &found);
            if (found && val > 0) { p.filamentDensity = val; recognized = true; }
            std::string ft = S("filament_type", "");
            if (!ft.empty()) { p.filamentName = ft; recognized = true; }
            val = D("nozzle_temperature_initial_layer", 0, &found);
            if (!found) val = D("first_layer_temperature", 0, &found);
            if (found && val > 0) { p.nozzleTempFirstLayer = val; recognized = true; }
            val = D("nozzle_temperature", 0, &found);
            if (found && val > 0) p.nozzleTemp = val; else if (p.nozzleTempFirstLayer > 0) p.nozzleTemp = p.nozzleTempFirstLayer;
            val = D("hot_plate_temp_initial_layer", 0, &found);
            if (!found) val = D("first_layer_bed_temperature", 0, &found);
            if (!found) val = D("bed_temperature_initial_layer", 0, &found);
            if (found) { p.bedTempFirstLayer = val; recognized = true; }
            val = D("hot_plate_temp", 0, &found);
            if (!found) val = D("bed_temperature", 0, &found);
            if (found) p.bedTemp = val; else if (p.bedTempFirstLayer >= 0) p.bedTemp = p.bedTempFirstLayer;
            std::string gf = S("gcode_flavor", "");
            if (!gf.empty()) { p.flavor = flavorFromName(gf); recognized = true; }
        } else {
            // PrusaSlicer / OrcaSlicer / SuperSlicer INI config.
            if (format) *format = "PrusaSlicer/Orca INI";
            std::map<std::string, std::string> kv;
            std::istringstream is(text);
            std::string line;
            while (std::getline(is, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                size_t a = line.find_first_not_of(" \t");
                if (a == std::string::npos) continue;
                if (line[a] == '#' || line[a] == ';' || line[a] == '[') continue;
                size_t eq = line.find('=', a);
                if (eq == std::string::npos) continue;
                kv[trimSpace(line.substr(a, eq - a))] = trimSpace(line.substr(eq + 1));
            }
            auto str = [&](const char* key, const std::string& def) {
                auto it = kv.find(key);
                return it != kv.end() ? it->second : def;
            };
            auto num = [&](const char* key, double def, bool* found = nullptr) {
                auto it = kv.find(key);
                if (found) *found = it != kv.end();
                if (it == kv.end()) return def;
                try {
                    return std::stod(it->second);
                } catch (...) {
                    return def;
                }
            };
            std::string pm = str("printer_model", str("printer_settings_id", ""));
            if (!pm.empty()) { p.printer = pm; p.name = pm; recognized = true; }
            std::string nm = str("printer_settings_id", "");
            if (!nm.empty()) { p.name = nm; recognized = true; }
            if (parseBedShape(str("bed_shape", str("printable_area", "")), p.bedX, p.bedY)) recognized = true;
            bool found = false;
            double val = num("max_print_height", 0, &found);
            if (!found) val = num("printable_height", 0, &found);
            if (found && val > 0) { p.bedZ = val; recognized = true; }
            val = num("nozzle_diameter", 0, &found);
            if (found && val > 0) { p.nozzle = val; recognized = true; }
            val = num("filament_diameter", 0, &found);
            if (found && val > 0) { p.filamentDiameter = val; recognized = true; }
            val = num("filament_density", 0, &found);
            if (found && val > 0) { p.filamentDensity = val; recognized = true; }
            std::string ft = str("filament_type", "");
            if (!ft.empty()) { p.filamentName = ft; recognized = true; }
            val = num("first_layer_temperature", 0, &found);
            if (found && val > 0) { p.nozzleTempFirstLayer = val; recognized = true; }
            val = num("temperature", 0, &found);
            if (found && val > 0) p.nozzleTemp = val; else if (p.nozzleTempFirstLayer > 0) p.nozzleTemp = p.nozzleTempFirstLayer;
            val = num("first_layer_bed_temperature", 0, &found);
            if (!found) val = num("bed_temperature_initial_layer", 0, &found);
            if (found) { p.bedTempFirstLayer = val; recognized = true; }
            val = num("bed_temperature", 0, &found);
            if (found) p.bedTemp = val; else if (p.bedTempFirstLayer >= 0) p.bedTemp = p.bedTempFirstLayer;
            std::string gf = str("gcode_flavor", "");
            if (!gf.empty()) { p.flavor = flavorFromName(gf); recognized = true; }
        }
        if (!recognized) return false;
        p.flavor = std::clamp(p.flavor, 0, (int)GCodeWriter::FlavorNames.size() - 1);
        p.bedX = std::max(20.0, p.bedX);
        p.bedY = std::max(20.0, p.bedY);
        p.bedZ = std::max(10.0, p.bedZ);
        p.nozzle = Math::clamp(p.nozzle, 0.1, 2.0);
        out = p;
        return true;
    } catch (...) {
        return false;
    }
}

namespace ProfileStore {

namespace {

std::string appDataDirectory() {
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
    return (std::filesystem::path(appData) / "SlicerStudio").string();
}

} // namespace

std::string defaultDirectory() {
    return (std::filesystem::path(appDataDirectory()) / "profiles").string();
}

std::string configurationPath() {
    const char* env = std::getenv("SLICERSTUDIO_CONFIG");
    if (env && *env) return env;
    return (std::filesystem::path(appDataDirectory()) / "config.json").string();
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
