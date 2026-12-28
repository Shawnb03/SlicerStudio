// SlicerStudio - application work session: project files (.slicerstudio = JSON)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "WorkSession.hpp"

#include "Mesh.hpp"
#include "Polygons.hpp"

#include <json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace ss {

namespace {

using json = nlohmann::json;

const json* child(const json& o, const char* key) {
    if (!o.is_object()) return nullptr;
    auto it = o.find(key);
    if (it == o.end()) return nullptr;
    return &(*it);
}

std::string strField(const json& o, const char* key, const std::string& def) {
    auto it = o.find(key);
    if (it != o.end() && it->is_string()) return it->get<std::string>();
    return def;
}

bool boolField(const json& o, const char* key, bool def) {
    auto it = o.find(key);
    if (it != o.end() && it->is_boolean()) return it->get<bool>();
    return def;
}

int intField(const json& o, const char* key, int def) {
    auto it = o.find(key);
    if (it != o.end() && it->is_number_integer()) {
        long long v = it->get<long long>();
        if (v >= -2147483648LL && v <= 2147483647LL) return (int)v;
    }
    return def;
}

double dblField(const json& o, const char* key, double def) {
    auto it = o.find(key);
    if (it != o.end() && it->is_number()) return it->get<double>();
    return def;
}

int byteValue(const json& x) {
    if (x.is_number_integer()) {
        long long v = x.get<long long>();
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        return (int)v;
    }
    return 0;
}

double jsonNumber(const json& x) {
    return x.is_number() ? x.get<double>() : 0.0;
}

json deltaToJson(const SettingsDelta& d) {
    json o = json::object();
    for (const auto& kv : d.items()) o[kv.first] = kv.second;
    return o;
}

SettingsDelta deltaFromJson(const json* o) {
    SettingsDelta d;
    if (!o || !o->is_object()) return d;
    for (auto it = o->begin(); it != o->end(); ++it) {
        if (it.value().is_null()) continue;
        if (it.value().is_number()) {
            d[it.key()] = it.value().get<double>();
        } else if (it.value().is_string()) {
            try {
                size_t pos = 0;
                std::string s = it.value().get<std::string>();
                double v = std::stod(s, &pos);
                if (pos > 0) d[it.key()] = v;
            } catch (...) {
            }
        }
    }
    return d;
}

json vecToJson(const Vec3& v) {
    return json::array({v.x, v.y, v.z});
}

Vec3 vecFromJson(const json* n, Vec3 def) {
    if (n && n->is_array() && n->size() == 3) {
        return Vec3(jsonNumber((*n)[0]), jsonNumber((*n)[1]), jsonNumber((*n)[2]));
    }
    return def;
}

json processToJson(const Process& p) {
    json po = json::object();
    po["name"] = p.name;
    json so = json::object();
    for (const auto& def : SettingsTable::Defs) so[def.key] = p.settings.get(def.key);
    po["settings"] = so;
    json prof = json::array();
    for (const auto& v : p.settings.zContourProfile) prof.push_back(json::array({v.x, v.y}));
    po["zContourProfile"] = prof;
    json exs = json::array();
    for (const auto& e : p.settings.extruders) {
        json eo = json::object();
        eo["material"] = e.material;
        eo["color"] = e.color;
        eo["nozzle"] = e.nozzle;
        eo["filamentDiameter"] = e.filamentDiameter;
        eo["filamentDensity"] = e.filamentDensity;
        eo["nozzleTemp"] = e.nozzleTemp;
        eo["nozzleTempFirstLayer"] = e.nozzleTempFirstLayer;
        exs.push_back(eo);
    }
    po["extruders"] = exs;
    json ranges = json::array();
    for (const auto& r : p.zRanges) {
        json ro = json::object();
        ro["startZ"] = r.startZ;
        ro["endZ"] = r.endZ;
        ro["values"] = deltaToJson(r.values);
        ranges.push_back(ro);
    }
    po["zRanges"] = ranges;
    json sc = json::object();
    sc["start"] = p.scripts.start;
    sc["layerChange"] = p.scripts.layerChange;
    sc["retraction"] = p.scripts.retraction;
    sc["toolChange"] = p.scripts.toolChange;
    sc["processChange"] = p.scripts.processChange;
    sc["end"] = p.scripts.end;
    sc["postProcess"] = p.scripts.postProcess;
    po["scripts"] = sc;
    return po;
}

Process processFromJson(const json& pn) {
    Process p;
    p.name = strField(pn, "name", "Process");
    if (const json* so = child(pn, "settings"); so && so->is_object()) {
        for (auto it = so->begin(); it != so->end(); ++it) {
            if (SettingsTable::find(it.key()) == nullptr || it.value().is_null()) continue;
            if (it.value().is_number()) p.settings.set(it.key(), it.value().get<double>());
        }
    }
    if (const json* prof = child(pn, "zContourProfile"); prof && prof->is_array()) {
        std::vector<Vec2> list;
        for (const auto& pv : *prof) {
            if (pv.is_array() && pv.size() == 2)
                list.emplace_back(jsonNumber(pv[0]), jsonNumber(pv[1]));
        }
        p.settings.zContourProfile = list;
    }
    if (const json* exs = child(pn, "extruders"); exs && exs->is_array()) {
        std::vector<Extruder> list;
        for (const auto& en : *exs) {
            if (!en.is_object()) continue;
            Extruder e;
            e.material = strField(en, "material", e.material);
            e.color = strField(en, "color", e.color);
            e.nozzle = dblField(en, "nozzle", e.nozzle);
            e.filamentDiameter = dblField(en, "filamentDiameter", e.filamentDiameter);
            e.filamentDensity = dblField(en, "filamentDensity", e.filamentDensity);
            e.nozzleTemp = dblField(en, "nozzleTemp", e.nozzleTemp);
            e.nozzleTempFirstLayer = dblField(en, "nozzleTempFirstLayer", e.nozzleTempFirstLayer);
            list.push_back(e);
        }
        if (list.size() > 16) list.resize(16);
        while (list.size() < 16) list.push_back(Extruder());
        p.settings.extruders = list;
    }
    if (const json* ranges = child(pn, "zRanges"); ranges && ranges->is_array()) {
        for (const auto& rn : *ranges) {
            if (!rn.is_object()) continue;
            ZRangeOverride r;
            r.startZ = dblField(rn, "startZ", 0.0);
            r.endZ = dblField(rn, "endZ", 0.0);
            r.values = deltaFromJson(child(rn, "values"));
            p.zRanges.push_back(r);
        }
    }
    if (const json* sc = child(pn, "scripts"); sc && sc->is_object()) {
        p.scripts.start = strField(*sc, "start", "");
        p.scripts.layerChange = strField(*sc, "layerChange", "");
        p.scripts.retraction = strField(*sc, "retraction", "");
        p.scripts.toolChange = strField(*sc, "toolChange", "");
        p.scripts.processChange = strField(*sc, "processChange", "");
        p.scripts.end = strField(*sc, "end", "");
        p.scripts.postProcess = strField(*sc, "postProcess", "");
    }
    return p;
}

std::string resolveRelative(const std::filesystem::path& dir, const std::string& file) {
    std::filesystem::path p(file);
    if (p.is_absolute()) return p.string();
    std::string rel = file;
    std::replace(rel.begin(), rel.end(), '/', static_cast<char>(std::filesystem::path::preferred_separator));
    return (dir / rel).string();
}

} // namespace

bool WorkSession::saveProject(const std::string& path) {
    namespace fs = std::filesystem;
    try {
        fs::path fullPath = fs::absolute(path);
        fs::path dir = fullPath.parent_path();
        if (dir.empty()) dir = ".";
        fs::path fullFile = fullPath.filename();
        std::string assetDirName = fullFile.stem().string() + "_assets";
        fs::path assetDir = dir / assetDirName;

        json root = json::object();
        root["app"] = "SlicerStudio";
        root["version"] = Slicer::VERSION;
        root["activeProcess"] = activeProcess;
        root["plateCount"] = plateCount;
        root["activePlate"] = activePlate;

        json procs = json::array();
        for (const auto& p : processes) procs.push_back(processToJson(p));
        root["processes"] = procs;

        json objs = json::array();
        for (size_t i = 0; i < objects.size(); ++i) {
            const SceneObject& o = objects[i];
            json jo = json::object();
            jo["name"] = o.name;
            std::string file;
            if (o.filePath.empty()) {
                // Mesh was modified or cut: store it next to the project file.
                std::error_code ec;
                fs::create_directories(assetDir, ec);
                std::string rel = assetDirName + "/mesh_" + std::to_string(i) + ".stl";
                fs::path assetPath = assetDir / ("mesh_" + std::to_string(i) + ".stl");
                if (!MeshIo::writeBinaryStl(o.mesh, assetPath.string())) {
                    lastError = "Cannot write mesh asset " + assetPath.string();
                    return false;
                }
                file = rel;
            } else {
                file = o.filePath;
            }
            jo["file"] = file;
            jo["position"] = vecToJson(o.position);
            jo["rotation"] = vecToJson(o.rotation);
            jo["scale"] = vecToJson(o.scale);
            jo["visible"] = o.visible;
            jo["processIndex"] = o.processIndex;
            jo["overrides"] = deltaToJson(o.overrides);
            jo["color"] = json::array({(int)o.color.r, (int)o.color.g, (int)o.color.b});
            jo["plateIndex"] = o.plateIndex;
            jo["extruder"] = o.extruder;

            // Modifier volumes: their meshes are always stored as project assets.
            json mods = json::array();
            for (size_t j = 0; j < o.modifiers.size(); ++j) {
                const ModifierVolume& mv = o.modifiers[j];
                std::error_code ec;
                fs::create_directories(assetDir, ec);
                std::string stem = "mesh_" + std::to_string(i) + "_mod_" + std::to_string(j);
                std::string rel = assetDirName + "/" + stem + ".stl";
                fs::path assetPath = assetDir / (stem + ".stl");
                if (!MeshIo::writeBinaryStl(mv.mesh, assetPath.string())) {
                    lastError = "Cannot write modifier mesh asset " + stem + ".stl";
                    return false;
                }
                json mo = json::object();
                mo["name"] = mv.name;
                mo["kind"] = (int)mv.kind;
                mo["file"] = rel;
                mo["position"] = vecToJson(mv.position);
                mo["rotation"] = vecToJson(mv.rotation);
                mo["scale"] = vecToJson(mv.scale);
                mo["overrides"] = deltaToJson(mv.overrides);
                mods.push_back(mo);
            }
            jo["modifiers"] = mods;

            json paints = json::array();
            for (const auto& sp : o.supportPaints) {
                json pts = json::array();
                const bool hasZ = sp.zs.size() == sp.points.size();
                for (size_t i = 0; i < sp.points.size(); ++i) {
                    const Vec2& p = sp.points[i];
                    if (hasZ) pts.push_back(json::array({p.x, p.y, sp.zs[i]}));
                    else pts.push_back(json::array({p.x, p.y}));
                }
                json po = json::object();
                po["blocker"] = sp.blocker;
                po["radius"] = sp.radius;
                po["points"] = pts;
                paints.push_back(po);
            }
            jo["supportPaints"] = paints;

            json seams = json::array();
            for (const auto& p : o.seamPaints) seams.push_back(json::array({p.x, p.y}));
            jo["seamPaints"] = seams;

            json mpaints = json::array();
            for (const auto& mp : o.materialPaints) {
                json pts = json::array();
                for (const auto& p : mp.points) pts.push_back(json::array({p.x, p.y}));
                json mo = json::object();
                mo["tool"] = mp.tool;
                mo["radius"] = mp.radius;
                mo["points"] = pts;
                mpaints.push_back(mo);
            }
            jo["materialPaints"] = mpaints;
            objs.push_back(jo);
        }
        root["objects"] = objs;

        std::ofstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("cannot open file");
        std::string out = root.dump(2);
        f.write(out.data(), (std::streamsize)out.size());
        if (!f) throw std::runtime_error("write failed");
        projectPath = path;
        modified = false;
        return true;
    } catch (const std::exception& ex) {
        lastError = "Cannot write project file " + path + ": " + ex.what();
        return false;
    } catch (...) {
        lastError = "Cannot write project file " + path;
        return false;
    }
}

bool WorkSession::openProject(const std::string& path) {
    namespace fs = std::filesystem;
    json root;
    try {
        std::ifstream f(path);
        if (!f) throw std::runtime_error("file not found");
        root = json::parse(f);
    } catch (const std::exception& ex) {
        lastError = std::string("Project file is not valid JSON: ") + ex.what();
        return false;
    }
    if (!root.is_object() || strField(root, "app", "") != "SlicerStudio") {
        lastError = "Not a SlicerStudio project file.";
        return false;
    }

    std::vector<Process> procs;
    if (const json* pa = child(root, "processes"); pa && pa->is_array()) {
        for (const auto& pn : *pa) {
            if (!pn.is_object()) continue;
            procs.push_back(processFromJson(pn));
        }
    }
    if (procs.empty()) procs = StarterProcesses::defaultProcesses();

    fs::path fullPath = fs::absolute(path);
    fs::path dir = fullPath.parent_path();
    if (dir.empty()) dir = ".";
    std::vector<SceneObject> objs;
    std::vector<std::string> failed;
    if (const json* ja = child(root, "objects"); ja && ja->is_array()) {
        for (const auto& jo : *ja) {
            if (!jo.is_object()) continue;
            std::string file = strField(jo, "file", "");
            std::string full = resolveRelative(dir, file);
            MeshLoadResult r = MeshIo::loadMeshFile(full);
            if (!r.ok) {
                failed.push_back(file + " (" + r.error + ")");
                continue;
            }
            bool isAsset = fs::path(file).is_absolute() || file.find("_assets/") != std::string::npos;
            SceneObject o;
            o.name = strField(jo, "name", fs::path(file).stem().string());
            o.filePath = isAsset ? "" : full;
            o.mesh = std::move(r.mesh);
            o.position = vecFromJson(child(jo, "position"), Vec3(0, 0, 0));
            o.rotation = vecFromJson(child(jo, "rotation"), Vec3(0, 0, 0));
            o.scale = vecFromJson(child(jo, "scale"), Vec3(1, 1, 1));
            o.visible = boolField(jo, "visible", true);
            o.processIndex = intField(jo, "processIndex", -1);
            o.overrides = deltaFromJson(child(jo, "overrides"));
            o.plateIndex = std::max(0, intField(jo, "plateIndex", 0));
            o.extruder = std::max(0, std::min(15, intField(jo, "extruder", 0)));
            if (o.processIndex >= (int)procs.size()) o.processIndex = -1;
            if (const json* col = child(jo, "color"); col && col->is_array() && col->size() == 3) {
                o.color = Rgb((unsigned char)byteValue((*col)[0]), (unsigned char)byteValue((*col)[1]),
                    (unsigned char)byteValue((*col)[2]));
            }
            if (const json* mods = child(jo, "modifiers"); mods && mods->is_array()) {
                for (const auto& mn : *mods) {
                    if (!mn.is_object()) continue;
                    std::string mfile = strField(mn, "file", "");
                    std::string mfull = resolveRelative(dir, mfile);
                    MeshLoadResult mr = MeshIo::loadMeshFile(mfull);
                    if (!mr.ok) {
                        failed.push_back(mfile + " (" + mr.error + ")");
                        continue;
                    }
                    int kind = std::clamp(intField(mn, "kind", 0), 0, 2);
                    ModifierVolume mv;
                    mv.name = strField(mn, "name", "Modifier");
                    mv.kind = (ModifierKind)kind;
                    mv.mesh = std::move(mr.mesh);
                    mv.position = vecFromJson(child(mn, "position"), Vec3(0, 0, 0));
                    mv.rotation = vecFromJson(child(mn, "rotation"), Vec3(0, 0, 0));
                    mv.scale = vecFromJson(child(mn, "scale"), Vec3(1, 1, 1));
                    mv.overrides = deltaFromJson(child(mn, "overrides"));
                    o.modifiers.push_back(std::move(mv));
                }
            }
            if (const json* paints = child(jo, "supportPaints"); paints && paints->is_array()) {
                for (const auto& pj : *paints) {
                    if (!pj.is_object()) continue;
                    SupportPaint sp;
                    sp.blocker = boolField(pj, "blocker", false);
                    sp.radius = dblField(pj, "radius", 2.5);
                    if (const json* pts = child(pj, "points"); pts && pts->is_array()) {
                        for (const auto& q : *pts) {
                            if (q.is_array() && (q.size() == 2 || q.size() == 3)) {
                                sp.points.emplace_back(jsonNumber(q[0]), jsonNumber(q[1]));
                                if (q.size() == 3) sp.zs.push_back(jsonNumber(q[2]));
                            }
                        }
                        if (sp.zs.size() != sp.points.size()) sp.zs.clear();
                    }
                    if (!sp.points.empty()) o.supportPaints.push_back(std::move(sp));
                }
            }
            if (const json* seams = child(jo, "seamPaints"); seams && seams->is_array()) {
                for (const auto& q : *seams) {
                    if (q.is_array() && q.size() == 2)
                        o.seamPaints.emplace_back(jsonNumber(q[0]), jsonNumber(q[1]));
                }
            }
            if (const json* mpaints = child(jo, "materialPaints"); mpaints && mpaints->is_array()) {
                for (const auto& mj : *mpaints) {
                    if (!mj.is_object()) continue;
                    MaterialPaint mp;
                    mp.tool = std::max(0, std::min(15, intField(mj, "tool", 0)));
                    mp.radius = dblField(mj, "radius", 2.5);
                    if (const json* pts = child(mj, "points"); pts && pts->is_array()) {
                        for (const auto& q : *pts) {
                            if (q.is_array() && q.size() == 2)
                                mp.points.emplace_back(jsonNumber(q[0]), jsonNumber(q[1]));
                        }
                    }
                    if (!mp.points.empty()) o.materialPaints.push_back(std::move(mp));
                }
            }
            objs.push_back(std::move(o));
        }
    }

    processes = std::move(procs);
    objects = std::move(objs);
    activeProcess = intField(root, "activeProcess", 0);
    if (activeProcess < 0 || activeProcess >= (int)processes.size()) activeProcess = 0;
    plateCount = std::max(1, intField(root, "plateCount", 1));
    activePlate = (int)Math::clamp((double)intField(root, "activePlate", 0), 0.0, (double)(plateCount - 1));
    for (auto& o : objects)
        if (o.plateIndex >= plateCount) o.plateIndex = plateCount - 1;
    projectPath = path;
    modified = false;
    result.reset();
    if (!failed.empty()) {
        std::string joined;
        for (size_t i = 0; i < failed.size(); ++i) {
            if (i > 0) joined += "; ";
            joined += failed[i];
        }
        lastError = "Some models could not be loaded: " + joined;
    } else {
        lastError = "";
    }
    return true;
}

bool WorkSession::saveConfig(const std::string& path) {
    namespace fs = std::filesystem;
    try {
        fs::path fullPath = fs::absolute(path);
        fs::path dir = fullPath.parent_path();
        if (!dir.empty()) {
            std::error_code ec;
            fs::create_directories(dir, ec);
        }
        json root = json::object();
        root["app"] = "SlicerStudio";
        root["version"] = Slicer::VERSION;
        root["kind"] = "configuration";
        root["activeProcess"] = activeProcess;
        json procs = json::array();
        for (const auto& p : processes) procs.push_back(processToJson(p));
        root["processes"] = procs;
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f) throw std::runtime_error("cannot open file");
        std::string out = root.dump(2);
        f.write(out.data(), (std::streamsize)out.size());
        if (!f) throw std::runtime_error("write failed");
        return true;
    } catch (const std::exception& ex) {
        lastError = "Cannot write configuration file " + path + ": " + ex.what();
        return false;
    } catch (...) {
        lastError = "Cannot write configuration file " + path;
        return false;
    }
}

bool WorkSession::loadConfig(const std::string& path) {
    json root;
    try {
        std::ifstream f(path);
        if (!f) return false;
        root = json::parse(f);
    } catch (...) {
        return false;
    }
    if (!root.is_object() || strField(root, "app", "") != "SlicerStudio") return false;
    std::vector<Process> procs;
    if (const json* pa = child(root, "processes"); pa && pa->is_array()) {
        for (const auto& pn : *pa) {
            if (pn.is_object()) procs.push_back(processFromJson(pn));
        }
    }
    if (procs.empty()) return false;
    processes = std::move(procs);
    activeProcess = intField(root, "activeProcess", 0);
    if (activeProcess < 0 || activeProcess >= (int)processes.size()) activeProcess = 0;
    for (auto& o : objects) {
        if (o.processIndex >= (int)processes.size()) o.processIndex = -1;
    }
    modified = true;
    result.reset();
    lastError.clear();
    return true;
}

} // namespace ss
