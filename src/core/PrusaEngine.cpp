// SlicerStudio - PrusaSlicer engine adapter (runs prusa-slicer-console.exe)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PrusaEngine.hpp"

#include "Mesh.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace ss {
namespace PrusaEngine {

namespace {

std::string fmtNum(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return std::string(buf);
}

std::string envValue(const char* name) {
    std::string out;
#ifdef _WIN32
    char* buf = nullptr;
    size_t len = 0;
    if (_dupenv_s(&buf, &len, name) == 0 && buf) {
        out = buf;
        std::free(buf);
    }
#else
    const char* v = std::getenv(name);
    if (v) out = v;
#endif
    return out;
}

std::string exeDirectory() {
#ifdef _WIN32
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return "";
    std::string path(buf, n);
#else
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0) return "";
    std::string path(buf, (size_t)n);
#endif
    return fs::path(path).parent_path().string();
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string replaceAll(std::string text, const std::string& from, const std::string& to) {
    if (from.empty()) return text;
    size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

Feature mapType(const std::string& raw) {
    std::string t = lower(trim(raw));
    auto is = [&t](const char* name) { return t == name; };
    if (is("skirt/brim") || is("skirt") || is("brim")) return Feature::Skirt;
    if (is("external perimeter") || is("overhang perimeter")) return Feature::PerimeterOuter;
    if (is("perimeter") || is("internal perimeter") || is("inner perimeter")) return Feature::PerimeterInner;
    if (is("bridge infill") || is("bridge")) return Feature::Bridge;
    if (is("support material interface")) return Feature::SupportInterface;
    if (is("support material")) return Feature::Support;
    if (is("solid infill") || is("top solid infill") || is("bottom solid infill") || is("internal solid infill"))
        return Feature::SolidInfill;
    if (is("internal infill") || is("sparse infill") || is("infill")) return Feature::Infill;
    if (is("gap fill")) return Feature::GapFill;
    if (is("ironing")) return Feature::Ironing;
    if (is("prime tower") || is("wipe tower")) return Feature::PrimeTower;
    if (is("custom") || is("wipe")) return Feature::Travel;
    return Feature::Travel;
}

std::string flavorNameForPrusa(int flavor) {
    switch (flavor) {
        case 0: return "reprapfirmware";
        case 1: return "marlin2";
        case 2: return "klipper";
        case 3: return "smoothie";
        case 4: return "repetier";
        case 5: return "octoprint";
        default: return "reprapfirmware";
    }
}

std::string infillPatternName(int pattern) {
    switch (pattern) {
        case 0: return "rectilinear";
        case 1: return "grid";
        case 2: return "triangles";
        case 3: return "concentric";
        case 4: return "gyroid";
        case 5: return "cubic";
        case 6: return "3dhoneycomb";
        case 7: return "lightning";
        case 8: return "adaptivecubic";
        default: return "rectilinear";
    }
}

std::string seamName(int seam) {
    switch (seam) {
        case 0: return "nearest";
        case 1: return "aligned";
        case 2: return "rear";
        case 3: return "random";
        default: return "nearest";
    }
}

// Runs a command with a shell and returns its combined output. exitCode = -1 if it could not start.
std::string runCommand(const std::string& cmd, int& exitCode) {
    exitCode = -1;
    std::string out;
#ifdef _WIN32
    // Use cmd.exe /d /s /c with one outer quote pair. With /s, cmd strips exactly the first
    // and last quote, so quoted tool paths and quoted file arguments stay intact.
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return out;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::string cmdLine = "cmd.exe /d /s /c \"" + cmd + "\"";
    std::vector<char> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back('\0');
    BOOL started = CreateProcessA(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                  nullptr, nullptr, &si, &pi);
    CloseHandle(writePipe);
    if (!started) {
        CloseHandle(readPipe);
        return out;
    }
    char buf[4096];
    DWORD n = 0;
    while (ReadFile(readPipe, buf, sizeof buf, &n, nullptr) && n > 0) out.append(buf, n);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    if (!GetExitCodeProcess(pi.hProcess, &code)) code = (DWORD)-1;
    exitCode = (int)code;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(readPipe);
#else
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return out;
    char buf[4096];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, pipe)) > 0) out.append(buf, n);
    int st = pclose(pipe);
    exitCode = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
#endif
    return out;
}


} // namespace

std::string consolePath() {
    std::string env = envValue(ENV_VAR);
    if (!env.empty()) {
        std::error_code ec;
        return fs::exists(env, ec) ? env : "";
    }
    std::string dir = exeDirectory();
    if (dir.empty()) return "";
    std::vector<std::string> candidates;
#ifdef _WIN32
    candidates.push_back((fs::path(dir) / "prusa" / "prusa-slicer-console.exe").string());
    candidates.push_back((fs::path(dir) / "prusa-slicer-console.exe").string());
#else
    candidates.push_back((fs::path(dir) / "prusa" / "prusa-slicer-console").string());
    candidates.push_back((fs::path(dir) / "prusa-slicer-console").string());
#endif
    for (const auto& c : candidates) {
        std::error_code ec;
        if (fs::exists(c, ec)) return c;
    }
    return "";
}

bool available() {
    return !consolePath().empty();
}

std::string buildConfigIni(const Settings& s) {
    std::ostringstream o;
    auto kv = [&o](const char* key, const std::string& value) { o << key << " = " << value << "\n"; };
    auto kn = [&o](const char* key, double value) { o << key << " = " << fmtNum(value) << "\n"; };
    auto kb = [&o](const char* key, bool value) { o << key << " = " << (value ? "1" : "0") << "\n"; };

    const double lw = std::max(0.05, (double)s.lineWidth);
    const int flavor = (int)std::llround((double)s.gcodeFlavor);

    // Print settings.
    kn("layer_height", (double)s.layerHeight);
    kn("first_layer_height", (double)s.firstLayerHeight);
    kn("extrusion_width", lw);
    // PrusaSlicer has no first-layer flow ratio. A wider first-layer extrusion width gives the
    // same extra bead volume and squish as firstLayerFlow in the built-in engine.
    kn("first_layer_extrusion_width", lw * std::clamp((double)s.firstLayerFlow, 0.5, 2.0));
    kn("perimeters", (double)s.perimeters);
    kn("top_solid_layers", (double)s.solidTopLayers);
    kn("bottom_solid_layers", (double)s.solidBottomLayers);
    kv("fill_density", fmtNum(std::clamp((double)s.infillDensity, 0.0, 100.0)) + "%");
    kv("fill_pattern", infillPatternName((int)std::llround((double)s.infillPattern)));
    kn("fill_angle", (double)s.infillAngle);

    const bool supports = s.getBool("supportEnabled");
    kb("support_material", supports);
    if (supports) {
        kn("support_material_threshold", (double)s.supportThresholdAngle);
        kn("support_material_interface_layers", (double)s.supportInterfaceLayers);
        kn("support_material_contact_distance", std::max(0.0, (double)s.supportZGap));
        double dens = std::clamp((double)s.supportDensity, 2.0, 100.0);
        kn("support_material_spacing", std::clamp(lw / (dens / 100.0), 0.4, 20.0));
    }

    kn("skirts", (double)s.skirtLoops);
    kn("skirt_distance", (double)s.skirtGap);
    kn("brim_width", (double)s.brimWidth);

    // Speeds (mm/s).
    kn("perimeter_speed", (double)s.perimeterSpeed);
    kn("external_perimeter_speed", (double)s.outerPerimeterSpeed);
    kn("infill_speed", (double)s.infillSpeed);
    kn("solid_infill_speed", (double)s.solidInfillSpeed);
    kn("top_solid_infill_speed", (double)s.solidInfillSpeed);
    kn("bridge_speed", (double)s.bridgeSpeed);
    kn("support_material_speed", (double)s.supportSpeed);
    kn("skirt_speed", (double)s.skirtSpeed);
    kn("travel_speed", (double)s.travelSpeed);
    kn("first_layer_speed", (double)s.firstLayerSpeed);

    kb("ironing", s.getBool("ironingEnabled"));
    if (s.getBool("ironingEnabled")) {
        kn("ironing_speed", (double)s.ironingSpeed);
        kn("ironing_flow", std::clamp((double)s.ironingFlow, 0.0, 100.0));
    }
    if (s.getBool("fuzzySkin")) {
        kv("fuzzy_skin", "external");
        kn("fuzzy_skin_thickness", (double)s.fuzzySkinThickness);
        kn("fuzzy_skin_point_dist", (double)s.fuzzySkinPointDist);
    }
    kv("seam_position", seamName((int)std::llround((double)s.seamPosition)));
    kb("gap_fill_enabled", s.getBool("gapFill"));
    kn("extrusion_multiplier", (double)s.extrusionMultiplier);

    // Filament settings.
    kn("nozzle_diameter", (double)s.nozzleDiameter);
    kn("filament_diameter", (double)s.filamentDiameter);
    kn("filament_density", (double)s.filamentDensity);
    kn("temperature", (double)s.nozzleTemp);
    kn("first_layer_temperature", (double)s.nozzleTempFirstLayer);
    kn("bed_temperature", (double)s.bedTemp);
    kn("first_layer_bed_temperature", (double)s.bedTempFirstLayer);
    bool fanOn = s.getBool("fanEnabled");
    kn("max_fan_speed", fanOn ? (double)s.fanSpeed : 0.0);
    kn("disable_fan_first_layers", (double)s.fanOffFirstLayers);
    bool retract = s.getBool("retractEnabled");
    kn("retract_length", retract ? (double)s.retractLength : 0.0);
    kn("retract_lift", retract ? (double)s.retractLift : 0.0);
    kn("retract_speed", (double)s.retractSpeed);
    kn("retract_before_travel", (double)s.retractMinTravel);

    // Printer settings.
    o << "bed_shape = 0x0," << fmtNum((double)s.bedSizeX) << "x0," << fmtNum((double)s.bedSizeX) << "x"
      << fmtNum((double)s.bedSizeY) << ",0x" << fmtNum((double)s.bedSizeY) << "\n";
    kn("max_print_height", (double)s.bedSizeZ);
    kv("gcode_flavor", flavorNameForPrusa(flavor));
    kv("start_gcode",
        "G21\\nG90\\nM83\\nM140 S{first_layer_bed_temperature[0]}\\nM104 S{first_layer_temperature[0]}\\n"
        "G28\\nM190 S{first_layer_bed_temperature[0]}\\nM109 S{first_layer_temperature[0]}\\nG92 E0\\nM107");
    kv("end_gcode", "M104 S0\\nM140 S0\\nM107\\nM84");
    return o.str();
}

bool parseGcode(const std::string& gcode, const Settings& s, SliceResult& out) {
    out = SliceResult{};
    const double offX = (double)s.bedSizeX * 0.5;
    const double offY = (double)s.bedSizeY * 0.5;

    Vec3 pos(0, 0, 0);
    double feed = 60.0; // mm/s
    bool absE = false;
    double lastE = 0.0;
    Feature feature = Feature::Travel;
    int layer = 0;
    int tool = 0;
    bool arcSeen = false;
    std::vector<LayerInfo> layers;

    auto ensureLayer = [&]() -> LayerInfo& {
        while ((int)layers.size() <= layer) {
            LayerInfo li;
            li.index = (int)layers.size();
            layers.push_back(li);
        }
        return layers[(size_t)layer];
    };

    size_t pos0 = 0;
    while (pos0 <= gcode.size()) {
        size_t nl = gcode.find('\n', pos0);
        std::string row = nl == std::string::npos ? gcode.substr(pos0) : gcode.substr(pos0, nl - pos0);
        if (!row.empty() && row.back() == '\r') row.pop_back();
        pos0 = nl == std::string::npos ? gcode.size() + 1 : nl + 1;

        std::string line = trim(row);
        if (line.empty()) continue;
        if (line[0] == ';') {
            std::string c = line.substr(1);
            if (c.rfind("LAYER_CHANGE", 0) == 0) {
                layer = (int)layers.size();
                ensureLayer();
            } else if (c.rfind("LAYER:", 0) == 0) {
                layer = std::max(0, std::atoi(c.c_str() + 6));
                ensureLayer();
            } else if (c.rfind("Z:", 0) == 0) {
                LayerInfo& li = ensureLayer();
                li.z = std::atof(c.c_str() + 2);
            } else if (c.rfind("HEIGHT:", 0) == 0) {
                LayerInfo& li = ensureLayer();
                li.height = std::atof(c.c_str() + 7);
            } else if (c.rfind("TYPE:", 0) == 0) {
                feature = mapType(c.substr(5));
            }
            continue;
        }
        size_t semi = line.find(';');
        if (semi != std::string::npos) line = trim(line.substr(0, semi));
        if (line.empty()) continue;

        std::istringstream ss(line);
        std::string cmd;
        ss >> cmd;
        cmd = lower(cmd);
        bool hasX = false, hasY = false, hasZ = false, hasE = false, hasF = false;
        double X = 0, Y = 0, Z = 0, E = 0, F = 0;
        std::string tok;
        while (ss >> tok) {
            if (tok.size() < 2) continue;
            char k = (char)std::toupper((unsigned char)tok[0]);
            double v = std::atof(tok.c_str() + 1);
            if (k == 'X') { hasX = true; X = v; }
            else if (k == 'Y') { hasY = true; Y = v; }
            else if (k == 'Z') { hasZ = true; Z = v; }
            else if (k == 'E') { hasE = true; E = v; }
            else if (k == 'F') { hasF = true; F = v; }
        }

        if (cmd == "g0" || cmd == "g1" || cmd == "g2" || cmd == "g3") {
            if (cmd == "g2" || cmd == "g3") arcSeen = true;
            if (hasF && F > 0) feed = F / 60.0;
            Vec3 to = pos;
            if (hasX) to.x = X - offX;
            if (hasY) to.y = Y - offY;
            if (hasZ) to.z = Z;
            double dE = 0.0;
            if (hasE) {
                if (absE) { dE = E - lastE; lastE = E; }
                else dE = E;
            }
            bool movedXYZ = std::abs(to.x - pos.x) > 1e-12 || std::abs(to.y - pos.y) > 1e-12 ||
                            std::abs(to.z - pos.z) > 1e-12;
            if (movedXYZ || std::abs(dE) > 1e-12) {
                ToolMove m;
                m.from = pos;
                m.to = to;
                m.speed = std::max(1.0, feed);
                m.extrusion = dE;
                if (dE > 1e-9 && (movedXYZ || !hasX && !hasY && !hasZ)) m.feature = feature;
                else m.feature = Feature::Travel;
                m.layer = layer;
                m.tool = tool;
                out.moves.push_back(m);
            }
            pos = to;
        } else if (cmd == "g92") {
            if (hasE) lastE = E;
            else if (!hasX && !hasY && !hasZ) lastE = 0.0;
        } else if (cmd == "m82") {
            absE = true;
        } else if (cmd == "m83") {
            absE = false;
        } else if (cmd.size() >= 2 && cmd[0] == 't') {
            int t = std::atoi(cmd.c_str() + 1);
            if (t >= 0 && t < 16) tool = t;
        }
    }

    // Drop layer entries that have no moves at or above their Z (for example an empty trailing change).
    if (!layers.empty() && out.moves.empty()) layers.clear();
    // Fill missing layer heights from the Z difference of neighbouring layers.
    for (size_t i = 0; i < layers.size(); ++i) {
        if (layers[i].height <= 0.0) {
            double prevZ = i > 0 ? layers[i - 1].z : 0.0;
            if (layers[i].z > prevZ) layers[i].height = layers[i].z - prevZ;
        }
        layers[i].index = (int)i;
    }
    // Clamp move layer indexes to the layer list.
    if (layers.empty()) {
        LayerInfo li;
        li.index = 0;
        double maxZ = 0.0;
        for (const auto& m : out.moves) maxZ = std::max(maxZ, m.to.z);
        li.z = maxZ;
        li.height = maxZ;
        layers.push_back(li);
    }
    for (auto& m : out.moves)
        m.layer = std::clamp(m.layer, 0, (int)layers.size() - 1);

    out.layers = layers;
    out.stats.moves = (int)out.moves.size();
    out.stats.layers = (int)layers.size();
    for (const auto& m : out.moves) {
        double len = (m.to - m.from).length();
        if (len < 1e-9) len = std::abs(m.extrusion);
        double dt = len / std::max(1.0, m.speed);
        out.stats.byFeature[(size_t)m.feature].timeSeconds += dt;
        if (m.extrusion > 0.0) out.stats.byFeature[(size_t)m.feature].filamentMm += m.extrusion;
    }
    Slicer::finalizeStats(out.stats, s);
    for (int f = 0; f < FEATURE_COUNT; ++f) {
        if (out.stats.byFeature[(size_t)f].timeSeconds > 0.0 || out.stats.byFeature[(size_t)f].filamentMm > 0.0)
            out.featureOrder.push_back((Feature)f);
    }
    if (arcSeen) out.warnings.push_back("Arc moves (G2/G3) are shown as straight lines in the preview.");
    out.ok = !out.moves.empty();
    if (!out.ok) out.error = "The PrusaSlicer G-code has no moves.";
    return out.ok;
}

bool sliceMesh(const Mesh& worldMesh, const Settings& s, SliceResult& out, std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        out = SliceResult{};
        out.ok = false;
        out.error = msg;
        return false;
    };
    std::string exe = consolePath();
    if (exe.empty()) {
        return fail("PrusaSlicer engine is not available. Put prusa-slicer-console.exe in the 'prusa' folder "
                    "next to SlicerStudio.exe, or set the SLICERSTUDIO_PRUSA_CONSOLE environment variable.");
    }
    if (worldMesh.empty()) return fail("Nothing to slice with the PrusaSlicer engine.");

    std::error_code ec;
    // Unique folder name per call.
    static int counter = 0;
    fs::path dir = fs::temp_directory_path(ec) /
                   ("slicerstudio_prusa_" + std::to_string((unsigned long long)std::time(nullptr)) + "_" +
                    std::to_string(++counter));
    fs::create_directories(dir, ec);
    if (ec) return fail("Cannot create a temporary folder for the PrusaSlicer engine.");

    struct Cleanup {
        fs::path dir;
        ~Cleanup() {
            std::error_code e;
            fs::remove_all(dir, e);
        }
    } cleanup{dir};

    // Our world mesh uses the bed centre as origin. PrusaSlicer expects the front-left corner at 0,0.
    Mesh bedMesh = MeshOps::transform(worldMesh, Mat4::translation(Vec3((double)s.bedSizeX * 0.5, (double)s.bedSizeY * 0.5, 0.0)));
    fs::path stlPath = dir / "model.stl";
    fs::path iniPath = dir / "config.ini";
    fs::path gcodePath = dir / "out.gcode";
    if (!MeshIo::writeBinaryStl(bedMesh, stlPath.string()))
        return fail("Cannot write the model for the PrusaSlicer engine.");
    {
        std::ofstream f(iniPath, std::ios::binary | std::ios::trunc);
        if (!f) return fail("Cannot write the PrusaSlicer config file.");
        std::string ini = buildConfigIni(s);
        f.write(ini.data(), (std::streamsize)ini.size());
        if (!f) return fail("Cannot write the PrusaSlicer config file.");
    }

    std::string cmd = "\"" + exe + "\" --export-gcode --load \"" + iniPath.string() + "\" -o \"" +
                      gcodePath.string() + "\" \"" + stlPath.string() + "\" 2>&1";
    int rc = -1;
    std::string log = runCommand(cmd, rc);
    if (rc != 0) {
        std::string tail = trim(log);
        if (tail.size() > 400) tail = tail.substr(tail.size() - 400);
        return fail("PrusaSlicer failed (exit code " + std::to_string(rc) + "). " + tail);
    }
    std::string gcode;
    {
        std::ifstream f(gcodePath, std::ios::binary);
        if (!f) {
            std::string tail = trim(log);
            if (tail.size() > 400) tail = tail.substr(tail.size() - 400);
            return fail("PrusaSlicer did not write G-code. " + tail);
        }
        std::ostringstream ss;
        ss << f.rdbuf();
        gcode = ss.str();
    }
    SliceResult parsed;
    if (!parseGcode(gcode, s, parsed)) return fail("The PrusaSlicer G-code could not be read: " + parsed.error);
    parsed.gcode = gcode;
    parsed.used = s;
    parsed.ok = true;
    out = std::move(parsed);
    if (error) error->clear();
    return true;
}

} // namespace PrusaEngine
} // namespace ss
