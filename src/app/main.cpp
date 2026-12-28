// SlicerStudio - command-line entry point (headless slicing)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CpuAffinity.hpp"
#include "GCode.hpp"
#include "Geometry.hpp"
#include "Mesh.hpp"
#include "Scene.hpp"
#include "Settings.hpp"
#include "Slicer.hpp"
#include "PrusaEngine.hpp"
#include "WorkSession.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#ifdef SLICERSTUDIO_HAVE_QT
#include "AppStyle.hpp"
#include "Layouts.hpp"
#include "MainWindow.hpp"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPixmap>
#include <QSurfaceFormat>
#include <QTimer>
#include <cmath>
#include <memory>
#endif

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool startsWith(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool parseDouble(const std::string& text, double& v) {
    if (text.empty()) return false;
    const char* begin = text.c_str();
    char* end = nullptr;
    errno = 0;
    double d = std::strtod(begin, &end);
    if (end == begin || *end != '\0' || errno == ERANGE) return false;
    v = d;
    return true;
}

bool parseInt(const std::string& text, int& v) {
    if (text.empty()) return false;
    const char* begin = text.c_str();
    char* end = nullptr;
    errno = 0;
    long n = std::strtol(begin, &end, 10);
    if (end == begin || *end != '\0' || errno == ERANGE) return false;
    v = (int)n;
    return true;
}

std::string fixed(double v, int decimals) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(decimals) << v;
    return os.str();
}

std::string fileName(const std::string& path) {
    return std::filesystem::path(path).filename().string();
}

std::string fileStem(const std::string& path) {
    return std::filesystem::path(path).stem().string();
}

struct CliOptions {
    std::optional<std::string> modelPath;
    bool slice = false;
    std::optional<std::string> output;
    std::optional<std::string> layerHeight;
    std::optional<std::string> firstLayerHeight;
    std::optional<std::string> infill;
    std::optional<std::string> pattern;
    std::optional<std::string> supports;
    std::optional<std::string> zContour;
    std::optional<std::string> bed;
    std::optional<std::string> nozzle;
    std::optional<std::string> flavor;
    std::optional<std::string> engine;
    std::optional<std::string> profile;
    bool heatmap = false;
    bool repair = false;
    bool preview = false;
    std::optional<int> previewLayer;
    std::optional<std::string> screenshotPath;
    std::optional<std::string> selfTestPath;
    bool help = false;
    bool version = false;

    static CliOptions parse(int argc, char** argv) {
        CliOptions o;
        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            std::optional<std::string> inlineVal;
            size_t eq = a.find('=');
            if (startsWith(a, "--") && eq != std::string::npos && eq > 0) {
                inlineVal = a.substr(eq + 1);
                a = a.substr(0, eq);
            }
            auto next = [&]() -> std::optional<std::string> {
                if (inlineVal) {
                    std::optional<std::string> v = inlineVal;
                    inlineVal.reset();
                    return v;
                }
                if (i + 1 < argc) return std::string(argv[++i]);
                return std::nullopt;
            };

            if (a == "--slice") o.slice = true;
            else if (a == "-o" || a == "--output") o.output = next();
            else if (a == "--layer-height") o.layerHeight = next();
            else if (a == "--first-layer-height") o.firstLayerHeight = next();
            else if (a == "--infill") o.infill = next();
            else if (a == "--pattern") o.pattern = next();
            else if (a == "--supports") o.supports = next();
            else if (a == "--z-contour") o.zContour = next();
            else if (a == "--bed") o.bed = next();
            else if (a == "--nozzle") o.nozzle = next();
            else if (a == "--flavor" || a == "--flavour") o.flavor = next();
            else if (a == "--engine") o.engine = next();
            else if (a == "--profile") o.profile = next();
            else if (a == "--heatmap") o.heatmap = true;
            else if (a == "--repair") o.repair = true;
            else if (a == "--preview") o.preview = true;
            else if (a == "--preview-layer") {
                auto v = next();
                int pl = 0;
                if (v && parseInt(*v, pl)) o.previewLayer = pl;
            }
            else if (a == "--screenshot") o.screenshotPath = next();
            else if (a == "--self-test") o.selfTestPath = next();
            else if (a == "-h" || a == "--help") o.help = true;
            else if (a == "-v" || a == "--version") o.version = true;
            else {
                if (!startsWith(a, "-") && !o.modelPath) o.modelPath = a;
            }
        }
        return o;
    }

    // Applies the common command line options to a settings profile. Returns false on a bad value.
    static bool applyCommonOptions(ss::Settings& s, const CliOptions& o, std::string& error) {
        error.clear();
        if (o.layerHeight) {
            double lh = 0;
            if (!parseDouble(*o.layerHeight, lh)) {
                error = "Bad --layer-height value '" + *o.layerHeight + "'";
                return false;
            }
            s.layerHeight = lh;
            if (!o.firstLayerHeight) s.firstLayerHeight = std::max(lh, 0.2);
        }
        if (o.firstLayerHeight) {
            double flh = 0;
            if (!parseDouble(*o.firstLayerHeight, flh)) {
                error = "Bad --first-layer-height value '" + *o.firstLayerHeight + "'";
                return false;
            }
            s.firstLayerHeight = flh;
        }
        if (o.infill) {
            double inf = 0;
            if (!parseDouble(*o.infill, inf)) {
                error = "Bad --infill value '" + *o.infill + "'";
                return false;
            }
            s.infillDensity = inf;
        }
        if (o.pattern) {
            std::string p = lower(*o.pattern);
            if (startsWith(p, "rect")) s.infillPattern = 0;
            else if (startsWith(p, "grid")) s.infillPattern = 1;
            else if (startsWith(p, "tri")) s.infillPattern = 2;
            else if (startsWith(p, "conc")) s.infillPattern = 3;
            else if (startsWith(p, "gyr")) s.infillPattern = 4;
            else if (startsWith(p, "cub") && !startsWith(p, "ada")) s.infillPattern = 5;
            else if (startsWith(p, "honey") || p == "3d honeycomb") s.infillPattern = 6;
            else if (startsWith(p, "light")) s.infillPattern = 7;
            else if (startsWith(p, "ada")) s.infillPattern = 8;
            else {
                error = "Unknown infill pattern '" + *o.pattern +
                    "' (use rectilinear, grid, triangles, concentric, gyroid, cubic, honeycomb, lightning, adaptive)";
                return false;
            }
        }
        if (o.supports) {
            std::string v = lower(*o.supports);
            if (v == "none" || v == "off" || v == "0") s.supportEnabled = 0.0;
            else if (v == "normal" || v == "grid" || v == "1") { s.supportEnabled = 1.0; s.supportType = 0.0; }
            else if (v == "snug" || v == "3") { s.supportEnabled = 1.0; s.supportType = 1.0; }
            else if (v == "tree" || v == "organic" || v == "2") { s.supportEnabled = 1.0; s.supportType = 2.0; }
            else if (v == "slim" || v == "tree slim" || v == "4") { s.supportEnabled = 1.0; s.supportType = 3.0; }
            else {
                error = "Unknown supports value '" + *o.supports + "' (use none, grid, snug, tree, slim)";
                return false;
            }
        }
        if (o.zContour) {
            s.zContourEnabled = 1.0;
            s.zContourMode = 0.0;
            std::string v = lower(*o.zContour);
            if (v == "off" || v == "0" || v == "false") s.zContourEnabled = 0.0;
            else if (v == "manual") s.zContourMode = 1.0;
        }
        if (o.bed) {
            std::string b = lower(*o.bed);
            std::vector<std::string> parts;
            size_t start = 0;
            while (true) {
                size_t x = b.find('x', start);
                if (x == std::string::npos) { parts.push_back(b.substr(start)); break; }
                parts.push_back(b.substr(start, x - start));
                start = x + 1;
            }
            double bx = 0, by = 0, bz = 0;
            if (parts.size() == 3 && parseDouble(parts[0], bx) && parseDouble(parts[1], by) && parseDouble(parts[2], bz)) {
                s.bedSizeX = bx;
                s.bedSizeY = by;
                s.bedSizeZ = bz;
            } else {
                error = "Bad --bed value '" + *o.bed + "' (use WxDxH, for example 370x250x270)";
                return false;
            }
        }
        if (o.nozzle) {
            double nd = 0;
            if (!parseDouble(*o.nozzle, nd)) {
                error = "Bad --nozzle value '" + *o.nozzle + "'";
                return false;
            }
            s.nozzleDiameter = nd;
        }
        if (o.flavor) {
            std::string v = lower(*o.flavor);
            if (v == "duet" || v == "rrf" || v == "rrf3" || v == "duet rrf 3" || v == "reprapfirmware") s.gcodeFlavor = 0.0;
            else if (v == "marlin" || v == "marlin2" || v == "marlin 2") s.gcodeFlavor = 1.0;
            else if (v == "klipper") s.gcodeFlavor = 2.0;
            else if (v == "smoothie" || v == "smoothieware") s.gcodeFlavor = 3.0;
            else if (v == "repetier") s.gcodeFlavor = 4.0;
            else if (v == "octoprint") s.gcodeFlavor = 5.0;
            else {
                error = "Unknown --flavor value '" + *o.flavor +
                    "' (use duet, marlin, klipper, smoothie, repetier, octoprint)";
                return false;
            }
        }
        if (o.engine) {
            std::string v = lower(*o.engine);
            if (v == "builtin" || v == "built-in" || v == "native" || v == "slicerstudio") s.slicingEngine = 0.0;
            else if (v == "prusa" || v == "prusaslicer" || v == "prusa-slicer") s.slicingEngine = 1.0;
            else {
                error = "Unknown --engine value '" + *o.engine + "' (use builtin or prusa)";
                return false;
            }
        }
        if (o.profile) {
            ss::PrinterProfile prof;
            if (!ss::PrinterProfile::load(*o.profile, prof)) {
                error = "Cannot load printer profile '" + *o.profile + "'";
                return false;
            }
            prof.applyTo(s);
        }
        return true;
    }
};

void tryAttachConsole() {
#ifdef _WIN32
    // The GUI build is a Windows-subsystem program and has no console of its own.
    // Attach to the parent console for CLI output, but keep redirected handles.
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        if (out == nullptr || out == INVALID_HANDLE_VALUE) {
            FILE* f = nullptr;
            freopen_s(&f, "CONOUT$", "w", stdout);
            freopen_s(&f, "CONOUT$", "w", stderr);
        }
        HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
        if (in == nullptr || in == INVALID_HANDLE_VALUE) {
            FILE* f = nullptr;
            freopen_s(&f, "CONIN$", "r", stdin);
        }
    }
#endif
}

const char* HelpText =
    "SlicerStudio - desktop 3D printing slicer\n\n"
    "Usage: SlicerStudio [model.stl|obj|3mf] [options]\n\n"
    "  --slice                       Slice without a window and write G-code (use -o for the file)\n"
    "  -o, --output <file>           G-code output file for --slice\n"
    "  --layer-height <mm>           Layer height\n"
    "  --first-layer-height <mm>     First layer height\n"
    "  --infill <percent>            Infill density\n"
    "  --pattern <name>              rectilinear | grid | triangles | concentric | gyroid | cubic | honeycomb | lightning | adaptive\n"
    "  --supports <type>             none | grid | snug | tree (organic) | slim\n"
    "  --z-contour <mode>            auto | manual | off\n"
    "  --bed <WxDxH>                 Bed size in mm (default 370x250x270, Duet 3 6HC printer)\n"
    "  --nozzle <mm>                 Nozzle diameter (default 0.4)\n"
    "  --flavor <name>               duet (RRF 3, default) | marlin | klipper | smoothie | repetier | octoprint\n"
    "  --engine <name>               builtin (default) | prusa (prusa-slicer-console.exe)\n"
    "  --profile <file.json>         Load a printer/filament profile\n"
    "  --repair                      Repair the mesh (weld, fix normals, fill holes) before slicing\n"
    "  --heatmap                     With --screenshot: show the overhang heatmap in Prepare mode\n"
    "  --preview                     Open the window directly in preview mode\n"
    "  --preview-layer <n>           Layer index to show in preview (default: top layer)\n"
    "  --screenshot <file.png>       Save a window screenshot and exit (offscreen render)\n"
    "  --self-test <report.txt>      Automated GUI workflow test (load, slice, export, project save/open, screenshots)\n"
    "  -h, --help                    Show this help\n"
    "  -v, --version                 Show the version\n";

int runSlice(const CliOptions& opts) {
    if (!opts.modelPath || opts.modelPath->empty()) {
        std::cerr << "Error: --slice needs a model file. Example: SlicerStudio --slice part.stl -o part.gcode --supports tree --z-contour auto\n";
        return 2;
    }
    const std::string modelPath = *opts.modelPath;
    ss::Settings s = ss::StarterProcesses::defaultProcesses()[0].settings;
    std::string err;
    if (!CliOptions::applyCommonOptions(s, opts, err)) {
        std::cerr << "Error: " << err << "\n";
        return 2;
    }
    std::string outPath = (!opts.output || opts.output->empty()) ? fileStem(modelPath) + ".gcode" : *opts.output;

    ss::MeshLoadResult r = ss::MeshIo::loadMeshFile(modelPath);
    if (!r.ok) {
        std::cerr << "Error: " << r.error << "\n";
        return 1;
    }
    ss::Mesh mesh = r.mesh;
    ss::RepairReport rep;
    bool repaired = false;
    if (opts.repair) {
        mesh = ss::MeshRepair::repair(mesh, rep);
        repaired = true;
    }
    ss::Aabb b = mesh.bounds();
    // Place the model on the bed, centred at the bed origin.
    ss::Mesh world = ss::MeshOps::transform(mesh,
        ss::Mat4::translation(ss::Vec3(-b.center().x, -b.center().y, -b.min.z)));
    ss::SliceResult res;
    std::string engineError;
    if ((int)std::llround((double)s.slicingEngine) == 1) {
        if (!ss::PrusaEngine::sliceMesh(world, s, res, &engineError)) {
            std::cerr << "Error: " << engineError << "\n";
            return 1;
        }
    } else {
        res = ss::Slicer::sliceMesh(world, s);
    }
    if (!res.ok) {
        std::cerr << "Error: " << res.error << "\n";
        return 1;
    }
    std::string g = !res.gcode.empty() ? res.gcode : ss::GCodeWriter::writeGcode(res, s, fileName(modelPath));
    {
        std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::cerr << "Error: cannot write " << outPath << "\n";
            return 1;
        }
        out.write(g.data(), (std::streamsize)g.size());
        if (!out) {
            std::cerr << "Error: cannot write " << outPath << "\n";
            return 1;
        }
    }

    std::cout << "Sliced " << fileName(modelPath) << " -> " << outPath << "\n";
    std::cout << "  layers: " << res.stats.layers << "\n";
    std::cout << "  moves: " << res.stats.moves << "\n";
    std::cout << "  time: " << ss::Slicer::formatDuration(res.stats.timeSeconds) << "\n";
    std::cout << "  filament: " << ss::Slicer::formatFilament(res.stats.filamentMm)
              << " (" << fixed(res.stats.filamentGrams, 2) << " g)\n";
    if (repaired) std::cout << "  mesh repair: " << rep.summary() << "\n";
    std::cout << "  supports: "
              << (s.getBool("supportEnabled") ? ss::Supports::supportTypeName(s) : std::string("none")) << "\n";
    double zcMode = s.zContourMode;
    std::cout << "  z-contour: "
              << (s.getBool("zContourEnabled") ? (zcMode >= 0.5 ? "manual" : "auto") : "off") << "\n";
    std::cout << "  g-code flavour: " << ss::GCodeWriter::flavorName(s) << ", bed "
              << fixed(s.bedSizeX, 0) << "x" << fixed(s.bedSizeY, 0) << "x" << fixed(s.bedSizeZ, 0)
              << " mm, nozzle " << fixed(s.nozzleDiameter, 2) << " mm\n";
    for (const auto& w : res.warnings) std::cout << "  warning: " << w << "\n";
    return 0;
}

#ifdef SLICERSTUDIO_HAVE_QT

void pumpEvents() {
    for (int i = 0; i < 4; ++i) QApplication::processEvents();
}

std::string absPath(const std::string& p) {
    return std::filesystem::absolute(std::filesystem::path(p)).string();
}

void setProcessEnv(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

// Creates the window, applies the process/CLI options and loads the model if one was given.
std::unique_ptr<MainWindow> prepareWindow(const CliOptions& opts, std::string& error) {
    ss::Settings settings = ss::StarterProcesses::defaultProcesses()[0].settings;
    if (!CliOptions::applyCommonOptions(settings, opts, error)) return nullptr;
    auto w = std::make_unique<MainWindow>();
    w->applyProcessSettings(settings);
    return w;
}

int runScreenshot(const CliOptions& opts) {
    std::string shot = absPath(*opts.screenshotPath);
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(shot).parent_path(), ec);
    // Do not read or overwrite the user configuration during screenshots.
    setProcessEnv("SLICERSTUDIO_CONFIG",
        (std::filesystem::path(shot).parent_path() / "slicerstudio-test-config.json").string());
    std::string error;
    auto w = prepareWindow(opts, error);
    if (!w) {
        std::cerr << "Error: " << error << "\n";
        return 2;
    }
    if (opts.modelPath && !opts.modelPath->empty()) {
        if (!w->loadModel(*opts.modelPath)) {
            std::cerr << "Error: " << w->lastError() << "\n";
            return 1;
        }
    }
    w->show();
    pumpEvents();
    if (opts.heatmap) w->setOverhangHeatmap(true);
    if (opts.preview && opts.modelPath && !opts.modelPath->empty())
        w->showPreviewAtLayer(opts.previewLayer.value_or(1000000));
    pumpEvents();
    if (!w->capturePng(shot)) {
        std::cerr << "Error: cannot save screenshot " << shot << "\n";
        return 1;
    }
    std::cout << "Screenshot saved: " << shot << "\n";
    w->close();
    return 0;
}

int runSelfTest(const CliOptions& opts) {
    std::string reportPath = absPath(*opts.selfTestPath);
    std::filesystem::path reportFile(reportPath);
    std::filesystem::path outDir = reportFile.parent_path();
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);
    // Do not read or overwrite the user configuration during the self-test.
    setProcessEnv("SLICERSTUDIO_CONFIG", (outDir / "selftest-config.json").string());
    std::ostringstream report;
    int fails = 0;
    auto check = [&](bool ok, const std::string& what) {
        report << (ok ? "PASS  " : "FAIL  ") << what << "\n";
        if (!ok) ++fails;
    };
    auto writeReport = [&]() {
        std::ofstream f(reportPath, std::ios::binary | std::ios::trunc);
        f << report.str();
    };
    auto fileSize = [](const std::string& p) -> long long {
        std::error_code e;
        auto n = std::filesystem::file_size(p, e);
        return e ? 0 : (long long)n;
    };
    auto readAll = [](const std::string& p) -> std::string {
        std::ifstream f(p, std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        return ss.str();
    };

    report << "SlicerStudio " << ss::Slicer::VERSION << " self-test\n";
    report << "model: " << (opts.modelPath ? *opts.modelPath : std::string("(none)")) << "\n";

    if (!opts.modelPath || opts.modelPath->empty()) {
        report << "FAIL  no model file given\n";
        report << "RESULT: FAIL\n";
        writeReport();
        std::cout << report.str();
        return 2;
    }
    std::string error;
    auto w = prepareWindow(opts, error);
    if (!w) {
        report << "FAIL  " << error << "\n";
        report << "RESULT: FAIL\n";
        writeReport();
        std::cout << report.str();
        return 2;
    }
    const ss::Settings& settings = w->session().activeProcessObj().settings;
    check(w->loadModel(*opts.modelPath, true), "load model");
    check(w->sliceNow(), "slice (supports/z-contour options from command line)");
    report << "  summary: " << w->lastSlicingSummary() << "\n";
    check(w->layerCount() > 5, "layer count > 5 (" + std::to_string(w->layerCount()) + ")");
    std::string g1 = (outDir / "selftest.gcode").string();
    check(w->exportGcode(g1), "export G-code");
    std::string gcode = readAll(g1);
    check(gcode.size() > 2000, "G-code file has content (" + std::to_string(gcode.size()) + " bytes)");
    check(gcode.find(";LAYER:0") != std::string::npos && gcode.find(";TYPE:") != std::string::npos &&
          gcode.find("G28") != std::string::npos && gcode.find("M84") != std::string::npos,
        "G-code has layer/type markers and start/end code");
    if (settings.getBool("supportEnabled")) check(gcode.find(";TYPE:Support") != std::string::npos, "G-code contains support moves");

    w->show();
    pumpEvents();
    std::string shot = (outDir / "selftest.png").string();
    bool shotOk = w->capturePng(shot);
    check(shotOk && fileSize(shot) > 5000,
        "window renders to PNG (" + std::to_string(fileSize(shot)) + " bytes)");

    std::string proj = (outDir / "selftest.slicerstudio").string();
    check(w->saveProject(proj), "save project");
    check(fileSize(proj) > 100, "project file written");
    check(w->openProject(proj), "open project");
    {
        std::string cfgPath = (outDir / "selftest-config.json").string();
        check(w->session().saveConfig(cfgPath) && fileSize(cfgPath) > 100, "configuration file saves");
        ss::WorkSession cfgSession;
        check(cfgSession.loadConfig(cfgPath) && cfgSession.processes.size() == w->session().processes.size(),
              "configuration file loads");
    }
    check(w->sliceNow(), "slice after reopening project");
    std::string g2 = (outDir / "selftest2.gcode").string();
    check(w->exportGcode(g2), "export G-code after reopening project");
    check(fileSize(g2) > 2000, "second G-code file has content");
    w->showPreviewAtLayer(1);
    pumpEvents();
    std::string shot2 = (outDir / "selftest-preview.png").string();
    bool shot2Ok = w->capturePng(shot2);
    check(shot2Ok && fileSize(shot2) > 5000,
        "preview renders to PNG (" + std::to_string(fileSize(shot2)) + " bytes)");
    // Undo / redo through the window API (the same path as Ctrl+Z / Ctrl+Y).
    if (w->session().objects.empty()) {
        report << "FAIL  no model objects after reopening the project\n";
        report << "RESULT: FAIL\n";
        writeReport();
        std::cout << report.str();
        return 1;
    }
    double x0 = w->session().objects[0].position.x;
    w->markUndoPoint();
    w->session().objects[0].position = ss::Vec3(x0 + 10.0, w->session().objects[0].position.y, w->session().objects[0].position.z);
    check(w->undo() && std::abs(w->session().objects[0].position.x - x0) < 1e-9, "undo restores the previous state");
    check(w->redo() && std::abs(w->session().objects[0].position.x - (x0 + 10.0)) < 1e-9, "redo re-applies the change");
    w->undo();
    pumpEvents();

    // Overhang heatmap in Prepare mode.
    w->setOverhangHeatmap(true);
    pumpEvents();
    std::string shot3 = (outDir / "selftest-heatmap.png").string();
    bool shot3Ok = w->capturePng(shot3);
    check(shot3Ok && fileSize(shot3) > 5000,
        "overhang heatmap renders to PNG (" + std::to_string(fileSize(shot3)) + " bytes)");
    w->setOverhangHeatmap(false);

    // Layout comparison window (Simplify3D 6.0 / PrusaSlicer / OrcaSlicer / SlicerStudio).
    {
        LayoutCompareWindow lc;
        lc.show();
        pumpEvents();
        std::string shot4 = (outDir / "selftest-layouts.png").string();
        bool shot4Ok = lc.grab().save(QString::fromStdString(shot4), "PNG") && fileSize(shot4) > 5000;
        check(shot4Ok, "layout comparison window renders to PNG (" + std::to_string(fileSize(shot4)) + " bytes)");
        lc.close();
    }

    // Printer / filament profile save and load (default profile in a temporary folder).
    {
        std::string pdir = (outDir / "profiles").string();
        ss::PrinterProfile prof = ss::ProfileStore::defaultProfile();
        prof.name = "SelfTest Printer";
        prof.nozzle = 0.6;
        std::string ppath;
        check(ss::ProfileStore::save(prof, pdir, ppath) && std::filesystem::exists(ppath), "printer profile saves");
        ss::PrinterProfile loaded;
        check(ss::PrinterProfile::load(ppath, loaded) && loaded.name == "SelfTest Printer" &&
              std::abs(loaded.nozzle - 0.6) < 1e-9 && loaded.bedX == 370 && loaded.bedY == 250 && loaded.bedZ == 270,
            "printer profile loads the saved values");
    }

    report << "RESULT: " << (fails == 0 ? "PASS" : "FAIL") << "\n";
    writeReport();
    std::cout << report.str();
    w->close();
    return fails == 0 ? 0 : 1;
}

int runGui(QApplication& app, const CliOptions& opts) {
    ss::Settings settings = ss::StarterProcesses::defaultProcesses()[0].settings;
    std::string error;
    if (!CliOptions::applyCommonOptions(settings, opts, error)) {
        std::cerr << "Error: " << error << "\n";
        return 2;
    }
    MainWindow w;
    w.applyProcessSettings(settings);
    if (opts.modelPath && !opts.modelPath->empty()) {
        if (!w.loadModel(*opts.modelPath)) {
            QMessageBox::warning(&w, "SlicerStudio", QString::fromStdString(w.lastError()));
        }
    }
    w.show();
    if (opts.preview && opts.modelPath && !opts.modelPath->empty()) {
        int layer = opts.previewLayer.value_or(1000000);
        QTimer::singleShot(0, &w, [&w, layer]() { w.showPreviewAtLayer(layer); });
    }
    return app.exec();
}

#endif

} // namespace

int main(int argc, char** argv) {
    // Keep logical core 0 for Windows; the app and its slicing workers use the other cores.
    ss::CpuAffinity::reserveSystemCore();
    CliOptions opts = CliOptions::parse(argc, argv);
    if (opts.help || opts.version || opts.slice || opts.selfTestPath || opts.screenshotPath) tryAttachConsole();

    if (opts.help) {
        std::cout << HelpText << "\n";
        return 0;
    }
    if (opts.version) {
        std::cout << "SlicerStudio " << ss::Slicer::VERSION << "\n";
        return 0;
    }
    if (opts.slice) return runSlice(opts);

#ifdef SLICERSTUDIO_HAVE_QT
    if (!opts.screenshotPath && !opts.selfTestPath) {
        QSurfaceFormat fmt;
        fmt.setVersion(2, 0);
        fmt.setProfile(QSurfaceFormat::NoProfile);
        fmt.setDepthBufferSize(24);
        QSurfaceFormat::setDefaultFormat(fmt);
    }
#ifndef _WIN32
    if ((opts.screenshotPath || opts.selfTestPath) &&
        !qEnvironmentVariableIsSet("DISPLAY") && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY") &&
        !qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
#endif
    QApplication app(argc, argv);
    app.setStyleSheet(ssgui::appStyleSheet());
    if (opts.selfTestPath) return runSelfTest(opts);
    if (opts.screenshotPath) return runScreenshot(opts);
    return runGui(app, opts);
#else
    std::cerr << "The C++ GUI needs Qt 6 (Core, Gui, Widgets, OpenGL, OpenGLWidgets). Use --slice.\n";
    return 2;
#endif
}
