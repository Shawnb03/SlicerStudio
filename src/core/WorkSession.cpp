// SlicerStudio - application work session (models, modifiers, processes, plates, slicing, project files)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "WorkSession.hpp"

#include "CpuAffinity.hpp"
#include "GCode3mf.hpp"
#include "Mesh.hpp"
#include "Polygons.hpp"
#include "PrusaEngine.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#else
#include <cstdio>
#include <windows.h>
#endif

namespace ss {

namespace {

bool isBlank(const std::string& s) {
    for (unsigned char c : s)
        if (!std::isspace(c)) return false;
    return true;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

bool pointInPaintStroke(const MaterialPaint& paint, Vec2 p) {
    double r2 = paint.radius * paint.radius;
    for (const auto& q : paint.points)
        if ((p - q).lengthSq() <= r2) return true;
    return false;
}

// Multi-material painting: moves whose XY midpoint lies inside a painted stroke use that tool.
void applyMaterialPaints(SliceResult& r, const std::vector<MaterialPaint>& paints) {
    if (paints.empty()) return;
    for (auto& m : r.moves) {
        if (m.feature == Feature::Travel || m.extrusion <= 0.0) continue;
        // Sample several points along the move so long infill lines can cross a paint stroke.
        for (int k = 1; k <= 7; ++k) {
            double t = (double)k / 8.0;
            Vec2 p((m.from.x + (m.to.x - m.from.x) * t), (m.from.y + (m.to.y - m.from.y) * t));
            bool hit = false;
            for (const auto& paint : paints) {
                if (pointInPaintStroke(paint, p)) {
                    m.tool = (int)Math::clamp((double)paint.tool, 0.0, 15.0);
                    hit = true;
                    break;
                }
            }
            if (hit) break;
        }
    }
}

// Prime tower: after each layer change every used tool primes on a small square at the bed corner.
void appendPrimeTower(SliceResult& combined, const Settings& s) {
    if (!s.getBool("primeTowerEnabled") || combined.layers.empty() || combined.moves.empty()) return;
    std::vector<int> tools;
    for (const auto& m : combined.moves) {
        if (m.tool >= 0 && m.tool < 16 && std::find(tools.begin(), tools.end(), m.tool) == tools.end())
            tools.push_back(m.tool);
    }
    std::sort(tools.begin(), tools.end());
    if (tools.size() < 2) return;
    double size = Math::clamp((double)s.primeTowerSize, 5.0, 40.0);
    double hx = (double)s.bedSizeX * 0.5, hy = (double)s.bedSizeY * 0.5;
    size = std::min(size, std::min(hx, hy) - 4.0);
    if (size < 3.0) return;
    double cx = hx - 12.0 - size * 0.5;
    double cy = -hy + 12.0 + size * 0.5;
    if (cx - size * 0.5 < -hx || cx + size * 0.5 > hx || cy - size * 0.5 < -hy || cy + size * 0.5 > hy) {
        cx = 0.0;
        cy = 0.0;
    }
    double lw = std::max(0.1, (double)s.lineWidth);
    double fd = std::max(0.5, (double)s.filamentDiameter);
    double area = Math::PI * (fd * 0.5) * (fd * 0.5);
    double speed = std::max(5.0, (double)s.outerPerimeterSpeed);
    std::vector<ToolMove> tower;
    for (int li = 0; li < (int)combined.layers.size(); ++li) {
        double z = combined.layers[li].z;
        double h = combined.layers[li].height > 1e-6 ? combined.layers[li].height : (double)s.layerHeight;
        for (int tool : tools) {
            Vec2 corners[4] = {
                Vec2(cx - size * 0.5, cy - size * 0.5), Vec2(cx + size * 0.5, cy - size * 0.5),
                Vec2(cx + size * 0.5, cy + size * 0.5), Vec2(cx - size * 0.5, cy + size * 0.5)
            };
            Vec3 pos(corners[0].x, corners[0].y, z);
            for (int e = 0; e < 4; ++e) {
                Vec3 next(corners[(e + 1) % 4].x, corners[(e + 1) % 4].y, z);
                ToolMove m;
                m.from = pos;
                m.to = next;
                m.speed = speed;
                double len = (next - pos).length();
                m.extrusion = len * lw * h / area * (double)s.extrusionMultiplier;
                m.feature = Feature::PrimeTower;
                m.layer = li;
                m.tool = tool;
                tower.push_back(m);
                pos = next;
            }
        }
    }
    for (const auto& m : tower) {
        combined.moves.push_back(m);
        double len = (m.to - m.from).length();
        combined.stats.byFeature[(int)Feature::PrimeTower].timeSeconds += len / std::max(1.0, m.speed);
        combined.stats.byFeature[(int)Feature::PrimeTower].filamentMm += m.extrusion;
    }
}

} // namespace

Process& WorkSession::activeProcessObj() {
    if (processes.empty()) processes = StarterProcesses::defaultProcesses();
    int idx = (int)Math::clamp((double)activeProcess, 0.0, (double)((int)processes.size() - 1));
    return processes[idx];
}

const Process& WorkSession::activeProcessObj() const {
    int idx = (int)Math::clamp((double)activeProcess, 0.0, (double)((int)processes.size() - 1));
    return processes[idx];
}

Process& WorkSession::processFor(SceneObject& obj) {
    int idx = obj.processIndex >= 0 && obj.processIndex < (int)processes.size() ? obj.processIndex : activeProcess;
    if (idx < 0 || idx >= (int)processes.size()) idx = 0;
    return processes[idx];
}

void WorkSession::newProject() {
    objects.clear();
    processes = StarterProcesses::defaultProcesses();
    activeProcess = 0;
    projectPath = "";
    modified = false;
    plateCount = 1;
    activePlate = 0;
    result.reset();
    lastError = "";
}

// ---------------------------------------------------------------------------------------
// Undo / redo snapshots

SessionSnapshot WorkSession::snapshot() const {
    SessionSnapshot s;
    s.activeProcess = activeProcess;
    s.plateCount = plateCount;
    s.activePlate = activePlate;
    s.projectPath = projectPath;
    s.modified = modified;
    for (const auto& o : objects) s.objects.push_back(o.clone());
    for (const auto& p : processes) s.processes.push_back(p.clone());
    return s;
}

void WorkSession::restore(const SessionSnapshot& s) {
    objects = s.objects;
    processes = s.processes;
    activeProcess = (int)Math::clamp((double)s.activeProcess, 0.0, (double)std::max(0, (int)processes.size() - 1));
    plateCount = std::max(1, s.plateCount);
    activePlate = (int)Math::clamp((double)s.activePlate, 0.0, (double)(plateCount - 1));
    projectPath = s.projectPath;
    modified = s.modified;
    result.reset();
    lastError = "";
}

// ---------------------------------------------------------------------------------------
// Plates

void WorkSession::setActivePlate(int plate) {
    activePlate = (int)Math::clamp((double)plate, 0.0, (double)(plateCount - 1));
    result.reset();
}

int WorkSession::addPlate() {
    plateCount++;
    return plateCount - 1;
}

bool WorkSession::removeLastPlate() {
    if (plateCount <= 1) return false;
    int last = plateCount - 1;
    // Move models of the removed plate to the previous plate.
    for (auto& o : objects)
        if (o.plateIndex >= last) o.plateIndex = last - 1;
    plateCount--;
    if (activePlate >= plateCount) activePlate = plateCount - 1;
    result.reset();
    modified = true;
    return true;
}

void WorkSession::moveObjectToPlate(SceneObject& o, int plate) {
    o.plateIndex = (int)Math::clamp((double)plate, 0.0, (double)(plateCount - 1));
    result.reset();
    modified = true;
}

// ---------------------------------------------------------------------------------------
// Models

SceneObject* WorkSession::loadModel(const std::string& path, bool repair) {
    static const Rgb palette[] = {
        Rgb(120, 170, 230), Rgb(135, 200, 155), Rgb(232, 180, 110),
        Rgb(205, 140, 200), Rgb(120, 200, 212), Rgb(220, 150, 150),
    };
    MeshLoadResult r = MeshIo::loadMeshFile(path);
    std::filesystem::path p(path);
    std::string fileName = p.filename().string();
    if (!r.ok) {
        lastError = "Cannot load " + fileName + ": " + r.error;
        return nullptr;
    }
    Mesh mesh = r.mesh;
    if (repair) {
        RepairReport rep;
        mesh = MeshRepair::repair(mesh, rep);
        if (rep.changed()) lastError = "Repaired " + fileName + ": " + rep.summary();
    }
    SceneObject o;
    o.name = p.stem().string();
    o.filePath = repair ? "" : path;
    o.mesh = std::move(mesh);
    o.color = palette[objects.size() % 6];
    o.plateIndex = activePlate;
    Aabb b = o.mesh.bounds();
    o.position = Vec3(-b.center().x, -b.center().y, -b.min.z);
    objects.push_back(std::move(o));
    modified = true;
    return &objects.back();
}

SceneObject* WorkSession::addMeshObject(const Mesh& mesh, const std::string& name) {
    if (mesh.empty()) {
        lastError = "The generated mesh is empty.";
        return nullptr;
    }
    SceneObject o;
    o.name = name;
    o.mesh = mesh;
    o.filePath = "";
    Aabb b = o.mesh.bounds();
    if (b.valid()) o.position = Vec3(-b.center().x, -b.center().y, -b.min.z);
    o.plateIndex = activePlate;
    o.color = Rgb(230, 200, 120);
    objects.push_back(std::move(o));
    result.reset();
    modified = true;
    return &objects.back();
}

bool WorkSession::placeOnFace(SceneObject& o, int faceIndex) {
    if (o.mesh.empty() || faceIndex < 0 || faceIndex >= o.mesh.triangleCount()) {
        lastError = "Choose a valid face of the model.";
        return false;
    }
    o.mesh = MeshOps::placeOnFace(o.mesh, faceIndex);
    o.filePath = "";
    o.rotation = Vec3(0, 0, 0);
    o.scale = Vec3(1, 1, 1);
    o.position = Vec3(0, 0, 0);
    o.placeOnBed();
    o.centerOnBed();
    result.reset();
    modified = true;
    return true;
}

bool WorkSession::reduceObject(SceneObject& o, double ratio) {
    if (o.mesh.empty()) return false;
    double r = Math::clamp(ratio, 0.05, 1.0);
    Mesh reduced = MeshOps::reduce(o.mesh, r);
    if (reduced.triangles.empty()) {
        lastError = "Mesh reduction failed.";
        return false;
    }
    o.mesh = std::move(reduced);
    o.filePath = "";
    o.placeOnBed();
    result.reset();
    modified = true;
    return true;
}

bool WorkSession::cutObject(SceneObject& o, Vec3 planePointWorld, Vec3 planeNormalWorld, bool keepPositive,
    bool keepBoth, bool addDowels, double dowelDiameter, double dowelLength) {
    if (o.mesh.empty()) {
        lastError = "The selected model has no mesh.";
        return false;
    }
    Vec3 normal = planeNormalWorld.normalized();
    if (normal.length() < 1e-9) {
        lastError = "The cut plane normal must not be zero.";
        return false;
    }
    Mesh world = MeshOps::transform(o.mesh, o.matrix());
    Aabb wb = world.bounds();
    bool capOk = false;
    Mesh partA = MeshOps::cut(world, planePointWorld, normal, keepPositive, capOk);
    if (partA.triangles.empty()) {
        lastError = "The cut plane does not cross the model.";
        return false;
    }
    std::string oldName = o.name;
    int procIdx = o.processIndex;
    int plate = o.plateIndex;
    int extruder = o.extruder;
    Mesh partB;
    if (keepBoth) {
        bool dummy = false;
        partB = MeshOps::cut(world, planePointWorld, normal, !keepPositive, dummy);
    }
    o.mesh = std::move(partA);
    o.position = Vec3(0, 0, 0);
    o.rotation = Vec3(0, 0, 0);
    o.scale = Vec3(1, 1, 1);
    o.filePath = "";
    o.name = oldName + " (A)";
    if (keepBoth && !partB.triangles.empty()) {
        SceneObject nb;
        nb.name = oldName + " (B)";
        nb.mesh = std::move(partB);
        nb.position = Vec3(0, 0, 0);
        nb.color = Rgb(210, 160, 110);
        nb.processIndex = procIdx;
        nb.plateIndex = plate;
        nb.extruder = extruder;
        objects.push_back(std::move(nb));
    }
    if (addDowels && wb.valid()) {
        Mesh pins = MeshOps::dowelPins(wb, planePointWorld, normal, 4, std::max(1.0, dowelDiameter), std::max(2.0, dowelLength));
        if (!pins.triangles.empty()) {
            SceneObject d;
            d.name = oldName + " dowels";
            d.mesh = std::move(pins);
            d.color = Rgb(180, 180, 190);
            d.processIndex = procIdx;
            d.plateIndex = plate;
            d.extruder = extruder;
            objects.push_back(std::move(d));
        }
    }
    result.reset();
    modified = true;
    lastError = capOk ? "" : "The cut surface could not be capped (open mesh).";
    return true;
}

std::string WorkSession::repairObject(SceneObject& o) {
    RepairReport rep;
    Mesh fixedMesh = MeshRepair::repair(o.mesh, rep);
    o.mesh = std::move(fixedMesh);
    o.filePath = ""; // the mesh no longer matches the imported file; projects store the mesh as an asset
    result.reset();
    modified = true;
    std::string s = rep.summary();
    lastError = s;
    return s;
}

ModifierVolume* WorkSession::addModifier(SceneObject& parent, const std::string& meshPath, ModifierKind kind) {
    MeshLoadResult r = MeshIo::loadMeshFile(meshPath);
    std::filesystem::path mp(meshPath);
    if (!r.ok) {
        lastError = "Cannot load modifier " + mp.filename().string() + ": " + r.error;
        return nullptr;
    }
    ModifierVolume mv;
    mv.name = mp.stem().string();
    mv.kind = kind;
    mv.mesh = std::move(r.mesh);
    // Put the modifier at the parent's position so it overlaps the parent in world space.
    Aabb pb = parent.worldBounds();
    mv.position = Vec3(parent.position.x, parent.position.y, pb.min.z);
    parent.modifiers.push_back(std::move(mv));
    result.reset();
    modified = true;
    return &parent.modifiers.back();
}

// ---------------------------------------------------------------------------------------
// Slicing

bool WorkSession::sliceAll() {
    lastError = "";
    SliceResult combined;
    bool any = false;

    // PrusaSlicer engine (per process): run the console tool for the whole plate as one mesh.
    if ((int)std::llround((double)activeProcessObj().settings.slicingEngine) == 1) {
        Mesh plateMesh;
        bool haveMesh = false;
        for (const auto& o : objects) {
            if (!o.visible || o.mesh.empty()) continue;
            if (o.plateIndex != activePlate) continue;
            plateMesh.appendTransformed(o.mesh, o.matrix());
            haveMesh = true;
        }
        if (!haveMesh) {
            result.reset();
            lastError = "Nothing to slice. Import a model first.";
            return false;
        }
        const Settings& eff = activeProcessObj().settings;
        SliceResult r;
        std::string err;
        if (!PrusaEngine::sliceMesh(plateMesh, eff, r, &err)) {
            result.reset();
            lastError = err.empty() ? "PrusaSlicer slicing failed." : err;
            return false;
        }
        r.used = eff;
        result = std::move(r);
        return true;
    }

    struct Job {
        SceneObject* o = nullptr;
        Process* p = nullptr;
        Settings eff;
        Mesh world;
    };
    std::vector<Job> jobs;
    for (auto& o : objects) {
        if (!o.visible || o.mesh.empty()) continue;
        if (o.plateIndex != activePlate) continue;
        Process& proc = processFor(o);
        Job j;
        j.o = &o;
        j.p = &proc;
        j.eff = SettingsOps::applyDelta(proc.settings, o.overrides);
        j.world = MeshOps::transform(o.mesh, o.matrix());
        jobs.push_back(std::move(j));
    }

    size_t count = jobs.size();
    std::vector<std::optional<SliceResult>> results(count);
    std::vector<std::string> errors(count);

    auto runJob = [&jobs, &results, &errors](size_t idx) {
        try {
            SceneObject& o = *jobs[idx].o;
            std::vector<ModifierVolume> mods = o.worldModifiers();
            std::vector<PaintRegion> paints = o.worldSupportPaints();
            std::vector<Vec2> seams = o.worldSeamPaints();
            int tool = (int)Math::clamp((double)o.extruder, 0.0, 15.0);
            results[idx] = Slicer::sliceMesh(jobs[idx].world, jobs[idx].eff, &jobs[idx].p->zRanges, nullptr,
                &mods, &paints, &seams, tool);
            if (results[idx] && results[idx]->ok) {
                std::vector<MaterialPaint> mp = o.worldMaterialPaints();
                applyMaterialPaints(*results[idx], mp);
            }
        } catch (const std::exception& ex) {
            errors[idx] = ex.what();
        } catch (...) {
            errors[idx] = "slicing failed";
        }
    };

    if (count > 1) {
        int cores = std::max(1, CpuAffinity::usableCores());
        std::vector<std::thread> threads;
        threads.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            threads.emplace_back([&runJob, cores, i]() {
                CpuAffinity::pinCurrentThread((int)(i % (size_t)cores));
                runJob(i);
            });
        }
        for (auto& t : threads) t.join();
    } else {
        for (size_t i = 0; i < count; ++i) runJob(i);
    }

    for (size_t i = 0; i < count; ++i) {
        SceneObject& o = *jobs[i].o;
        if (!results[i].has_value()) {
            lastError = errors[i].empty() ? ("Slicing failed for " + o.name + ".") : errors[i];
            continue;
        }
        SliceResult& r = *results[i];
        if (!r.ok) {
            lastError = r.error.empty() ? ("Slicing failed for " + o.name + ".") : r.error;
            continue;
        }
        any = true;
        while (combined.layers.size() < r.layers.size())
            combined.layers.push_back(LayerInfo{(int)combined.layers.size(), 0, 0});
        for (size_t li = 0; li < r.layers.size(); ++li) {
            if (r.layers[li].z > combined.layers[li].z)
                combined.layers[li] = LayerInfo{(int)li, r.layers[li].z, r.layers[li].height};
        }
        combined.moves.insert(combined.moves.end(), r.moves.begin(), r.moves.end());
        for (int f = 0; f < FEATURE_COUNT; ++f) {
            combined.stats.byFeature[f].timeSeconds += r.stats.byFeature[f].timeSeconds;
            combined.stats.byFeature[f].filamentMm += r.stats.byFeature[f].filamentMm;
        }
        combined.warnings.insert(combined.warnings.end(), r.warnings.begin(), r.warnings.end());
    }

    if (!any) {
        if (lastError.empty()) {
            bool anyVisible = false;
            for (const auto& o : objects)
                if (o.visible && !o.mesh.empty()) anyVisible = true;
            lastError = anyVisible
                ? "Plate " + std::to_string(activePlate + 1) + " has no visible models to slice. Switch plates to slice the other models."
                : "Nothing to slice. Import a model first.";
        }
        return false;
    }
    Settings activeSettings = activeProcessObj().settings;
    appendPrimeTower(combined, activeSettings);
    // Group moves by layer index so the preview and G-code see one ordered stream.
    std::stable_sort(combined.moves.begin(), combined.moves.end(),
        [](const ToolMove& a, const ToolMove& b) { return a.layer < b.layer; });
    combined.stats.moves = (int)combined.moves.size();
    combined.stats.layers = (int)combined.layers.size();
    Slicer::finalizeStats(combined.stats, activeSettings);
    combined.featureOrder.clear();
    for (int f = 0; f < FEATURE_COUNT; ++f)
        if (combined.stats.byFeature[f].timeSeconds > 0.0 || combined.stats.byFeature[f].filamentMm > 0.0)
            combined.featureOrder.push_back((Feature)f);
    combined.ok = true;
    combined.used = activeSettings;
    result = std::move(combined);
    return true;
}

std::string WorkSession::slicingSummary() const {
    if (!hasResult() || !result) return "";
    char buf[256];
    std::snprintf(buf, sizeof buf, "layers=%d moves=%d time=%s filament_mm=%.1f filament_g=%.2f",
        result->stats.layers, result->stats.moves,
        Slicer::formatDuration(result->stats.timeSeconds).c_str(),
        result->stats.filamentMm, result->stats.filamentGrams);
    return std::string(buf);
}

std::string WorkSession::visibleModelNames() const {
    std::string out;
    for (const auto& o : objects) {
        if (!o.visible || o.mesh.empty() || o.plateIndex != activePlate) continue;
        if (!out.empty()) out += ", ";
        out += o.name;
    }
    return out;
}

// ---------------------------------------------------------------------------------------
// Arrange and printer profiles

std::vector<Arranger::Placement> WorkSession::arrangeObjects(double gap) {
    Settings s = activeProcessObj().settings;
    std::vector<SceneObject*> onPlate;
    for (auto& o : objects)
        if (o.plateIndex == activePlate) onPlate.push_back(&o);
    std::vector<Arranger::Placement> placements = Arranger::arrange(onPlate, (double)s.bedSizeX, (double)s.bedSizeY, gap);
    result.reset();
    modified = true;
    return placements;
}

void WorkSession::applyPrinterProfile(const PrinterProfile& profile) {
    for (auto& p : processes) profile.applyTo(p.settings);
    result.reset();
    modified = true;
}

// ---------------------------------------------------------------------------------------
// G-code

std::string WorkSession::buildGcode() {
    if (!hasResult() || !result) sliceAll();
    if (!result) return "";
    if (!result->gcode.empty()) return result->gcode;
    return GCodeWriter::writeGcode(*result, activeProcessObj().settings, visibleModelNames(), &activeProcessObj());
}

bool WorkSession::exportGcode(const std::string& path) {
    lastError = "";
    if (!hasResult() || !result) {
        if (!sliceAll()) return false;
    }
    try {
        std::ofstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("cannot open file");
        std::string gcode = buildGcode();
        f.write(gcode.data(), (std::streamsize)gcode.size());
        if (!f) throw std::runtime_error("write failed");
    } catch (...) {
        lastError = "Cannot write " + path;
        return false;
    }
    // Post-processing script: an external command that runs after the G-code file is saved.
    const std::string post = activeProcessObj().scripts.postProcess;
    if (!isBlank(post)) {
        std::string err = runPostProcess(post, path, activeProcessObj().settings, visibleModelNames());
        if (!err.empty()) lastError = "Post-processing failed: " + err;
    }
    return true;
}

bool WorkSession::exportGcode3mf(const std::string& path) {
    lastError = "";
    if (!hasResult() || !result) {
        if (!sliceAll()) return false;
    }
    try {
        std::string gcode = buildGcode();
        if (!GCode3mf::write(gcode, activeProcessObj().settings, visibleModelNames(), path)) {
            lastError = "Cannot write " + path;
            return false;
        }
    } catch (...) {
        lastError = "Cannot write " + path;
        return false;
    }
    return true;
}

// Runs the post-processing command. {file} (or the argument) is the saved G-code path.
std::string WorkSession::runPostProcess(const std::string& script, const std::string& gcodePath,
    const Settings& s, const std::string& modelName) {
    try {
        std::string quoted = "\"" + gcodePath + "\"";
        std::string expanded = GCodeWriter::applyScript(script, s, modelName, 0, 0.0, gcodePath);
        std::string cmd = script.find("{file}") != std::string::npos ? expanded : expanded + " " + quoted;
#ifdef _WIN32
        // Run cmd.exe hidden so no command prompt window pops up during export.
        auto widen = [](const std::string& s) {
            if (s.empty()) return std::wstring();
            int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
            std::wstring w((size_t)n, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
            return w;
        };
        std::wstring wfull = L"cmd.exe /c " + widen(cmd) + L" 2>&1";
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        HANDLE hRead = nullptr, hWrite = nullptr;
        if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return "cannot start the command";
        SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
        HANDLE hNul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
            &sa, OPEN_EXISTING, 0, nullptr);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = hWrite;
        si.hStdError = hWrite;
        si.hStdInput = hNul;
        PROCESS_INFORMATION pi{};
        BOOL started = CreateProcessW(nullptr, wfull.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        CloseHandle(hWrite);
        if (hNul != INVALID_HANDLE_VALUE) CloseHandle(hNul);
        if (!started) {
            CloseHandle(hRead);
            return "cannot start the command";
        }
        std::string out;
        auto start = std::chrono::steady_clock::now();
        bool timedOut = false;
        for (;;) {
            DWORD avail = 0;
            while (PeekNamedPipe(hRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                char buf[4096];
                DWORD want = avail < (DWORD)sizeof(buf) ? avail : (DWORD)sizeof(buf);
                DWORD got = 0;
                if (!ReadFile(hRead, buf, want, &got, nullptr) || got == 0) break;
                out.append(buf, got);
                avail -= got;
            }
            if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) break;
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count();
            if (elapsed >= 60) {
                TerminateProcess(pi.hProcess, 124);
                WaitForSingleObject(pi.hProcess, 2000);
                timedOut = true;
                break;
            }
        }
        // Drain any output left in the pipe after the process exits.
        for (;;) {
            DWORD avail = 0;
            if (!PeekNamedPipe(hRead, nullptr, 0, nullptr, &avail, nullptr) || avail == 0) break;
            char buf[4096];
            DWORD want = avail < (DWORD)sizeof(buf) ? avail : (DWORD)sizeof(buf);
            DWORD got = 0;
            if (!ReadFile(hRead, buf, want, &got, nullptr) || got == 0) break;
            out.append(buf, got);
        }
        DWORD rc = 1;
        GetExitCodeProcess(pi.hProcess, &rc);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(hRead);
        if (timedOut) return "exit code 124 command timed out";
        if (rc == 0) return "";
        std::string msg = "exit code " + std::to_string((int)rc) + " " + out;
        return trim(msg);
#else
        int pipefd[2];
        if (pipe(pipefd) != 0) return "cannot start the command";
        pid_t pid = fork();
        if (pid < 0) {
            close(pipefd[0]);
            close(pipefd[1]);
            return "cannot start the command";
        }
        if (pid == 0) {
            dup2(pipefd[1], STDOUT_FILENO);
            dup2(pipefd[1], STDERR_FILENO);
            close(pipefd[0]);
            close(pipefd[1]);
            execl("/bin/sh", "sh", "-c", cmd.c_str(), (char*)nullptr);
            _exit(127);
        }
        close(pipefd[1]);
        fcntl(pipefd[0], F_SETFL, fcntl(pipefd[0], F_GETFL) | O_NONBLOCK);
        std::string out;
        char buf[4096];
        auto start = std::chrono::steady_clock::now();
        int status = 0;
        bool exited = false;
        for (;;) {
            pollfd pfd{pipefd[0], POLLIN, 0};
            int pr = poll(&pfd, 1, 100);
            if (pr > 0) {
                for (;;) {
                    ssize_t n = read(pipefd[0], buf, sizeof buf);
                    if (n > 0) out.append(buf, (size_t)n);
                    else break;
                }
            }
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid) {
                exited = true;
                // Drain remaining output.
                for (;;) {
                    ssize_t n = read(pipefd[0], buf, sizeof buf);
                    if (n > 0) out.append(buf, (size_t)n);
                    else if (errno == EINTR) continue;
                    else break;
                }
                break;
            }
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count();
            if (elapsed >= 60) break;
        }
        close(pipefd[0]);
        if (!exited) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            return "exit code 124 command timed out";
        }
        int code = 1;
        if (WIFEXITED(status)) code = WEXITSTATUS(status);
        else if (WIFSIGNALED(status)) code = 128 + WTERMSIG(status);
        if (code == 0) return "";
        std::string msg = "exit code " + std::to_string(code) + " " + out;
        return trim(msg);
#endif
    } catch (const std::exception& ex) {
        return ex.what();
    } catch (...) {
        return "post-processing failed";
    }
}

} // namespace ss
