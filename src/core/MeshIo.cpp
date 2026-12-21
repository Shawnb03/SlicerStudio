// SlicerStudio - mesh file loaders (STL binary/ASCII, OBJ, 3MF) and binary STL writer
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Mesh.hpp"

#include "miniz.h"
#include "tinyxml2.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace ss {
namespace MeshIo {

namespace {

std::string toLower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string extension(const std::string& path) {
    auto slash = path.find_last_of("/\\");
    auto dot = path.find_last_of('.');
    if (dot == std::string::npos) return "";
    if (slash != std::string::npos && dot < slash) return "";
    return toLower(path.substr(dot + 1));
}

bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    const char* start = s.c_str();
    char* end = nullptr;
    double v = std::strtod(start, &end);
    if (end == start) return false;
    while (*end && std::isspace((unsigned char)*end)) ++end;
    if (*end != '\0') return false;
    if (!std::isfinite(v)) return false;
    out = v;
    return true;
}

bool parseInt(const std::string& s, long long& out) {
    if (s.empty()) return false;
    const char* start = s.c_str();
    char* end = nullptr;
    long long v = std::strtoll(start, &end, 10);
    if (end == start) return false;
    while (*end && std::isspace((unsigned char)*end)) ++end;
    if (*end != '\0') return false;
    out = v;
    return true;
}

std::vector<std::string> splitWhitespace(const std::string& s) {
    std::vector<std::string> out;
    size_t i = 0, n = s.size();
    while (i < n) {
        while (i < n && std::isspace((unsigned char)s[i])) ++i;
        size_t start = i;
        while (i < n && !std::isspace((unsigned char)s[i])) ++i;
        if (i > start) out.push_back(s.substr(start, i - start));
    }
    return out;
}

// C# "0.######": at least one integer digit, up to 6 decimals, no trailing zeros.
std::string fmt6(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6f", v);
    std::string s = buf;
    auto dot = s.find('.');
    if (dot != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}

// ---------------------------------------------------------------------------------------
// 3MF helpers

struct Object3mf {
    Mesh mesh;
    std::vector<std::pair<std::string, Mat4>> components;
};

bool parse3mfMatrix(const std::string& s, Mat4& m) {
    std::vector<double> v;
    for (const auto& tok : splitWhitespace(s)) {
        double d;
        if (parseDouble(tok, d)) v.push_back(d);
    }
    if (v.size() != 12) return false;
    // 3MF uses row vectors [x y z 1] * M; our Mat4 uses column vectors.
    m.m[0][0] = v[0]; m.m[0][1] = v[3]; m.m[0][2] = v[6]; m.m[0][3] = v[9];
    m.m[1][0] = v[1]; m.m[1][1] = v[4]; m.m[1][2] = v[7]; m.m[1][3] = v[10];
    m.m[2][0] = v[2]; m.m[2][1] = v[5]; m.m[2][2] = v[8]; m.m[2][3] = v[11];
    m.m[3][0] = 0; m.m[3][1] = 0; m.m[3][2] = 0; m.m[3][3] = 1;
    return true;
}

std::string localName(const char* n) {
    std::string s = n ? n : "";
    auto p = s.rfind(':');
    return p == std::string::npos ? s : s.substr(p + 1);
}

bool getAttr(tinyxml2::XMLElement* e, const char* name, std::string& out) {
    for (auto* a = e->FirstAttribute(); a; a = a->Next()) {
        if (localName(a->Name()) == name) {
            out = a->Value() ? a->Value() : "";
            return true;
        }
    }
    return false;
}

std::string attrOr(tinyxml2::XMLElement* e, const char* name, const std::string& def) {
    std::string v;
    return getAttr(e, name, v) ? v : def;
}

void collectAll(tinyxml2::XMLElement* el, const char* local, std::vector<tinyxml2::XMLElement*>& out) {
    if (!el) return;
    if (localName(el->Name()) == local) out.push_back(el);
    for (auto* c = el->FirstChildElement(); c; c = c->NextSiblingElement()) collectAll(c, local, out);
}

bool parseIntAttr(tinyxml2::XMLElement* e, const char* name, long long& out) {
    std::string s;
    if (!getAttr(e, name, s)) return false;
    return parseInt(s, out);
}

} // namespace

MeshLoadResult loadMeshFile(const std::string& path) {
    MeshLoadResult res;
    std::string ext = extension(path);
    if (ext == "3mf") return load3mfFromFile(path);
    if (ext != "stl" && ext != "obj") {
        res.error = "Unsupported file type '." + ext + "' (supported: STL, OBJ, 3MF)";
        return res;
    }
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        res.error = "Cannot read file: " + path;
        return res;
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (!f.good() && !f.eof()) {
        res.error = "Cannot read file: " + path;
        return res;
    }
    if (ext == "stl") return loadStlFromMemory(data);
    return loadObjFromMemory(std::string(data.begin(), data.end()));
}

MeshLoadResult loadStlFromMemory(const std::vector<uint8_t>& data) {
    MeshLoadResult res;
    if (data.size() < 15) {
        res.error = "STL file is empty or too small";
        return res;
    }
    bool binary = false;
    uint32_t n = 0;
    if (data.size() >= 84) {
        std::memcpy(&n, data.data() + 80, 4);
        if (84ULL + (unsigned long long)n * 50ULL == (unsigned long long)data.size()) binary = true;
    }
    if (binary) {
        if (n == 0) {
            res.error = "STL file has no triangles";
            return res;
        }
        Mesh& m = res.mesh;
        size_t off = 84;
        for (uint32_t i = 0; i < n; ++i, off += 50) {
            int b = (int)m.vertices.size();
            for (int k = 0; k < 3; ++k) {
                size_t o = off + 12 + (size_t)k * 12;
                float x, y, z;
                std::memcpy(&x, data.data() + o, 4);
                std::memcpy(&y, data.data() + o + 4, 4);
                std::memcpy(&z, data.data() + o + 8, 4);
                m.vertices.emplace_back((double)x, (double)y, (double)z);
            }
            m.triangles.emplace_back(b, b + 1, b + 2);
        }
        res.ok = true;
        res.format = "stl-binary";
        return res;
    }
    // ASCII STL
    std::string text(data.begin(), data.end());
    std::vector<std::string> tokens = splitWhitespace(text);
    std::vector<Vec3> current;
    for (size_t i = 0; i < tokens.size(); ++i) {
        const std::string& tok = tokens[i];
        if (tok == "vertex") {
            if (i + 3 >= tokens.size()) break;
            double x, y, z;
            if (parseDouble(tokens[i + 1], x) && parseDouble(tokens[i + 2], y) && parseDouble(tokens[i + 3], z)) {
                current.emplace_back(x, y, z);
                if (current.size() == 3) {
                    int b = (int)res.mesh.vertices.size();
                    res.mesh.vertices.insert(res.mesh.vertices.end(), current.begin(), current.end());
                    res.mesh.triangles.emplace_back(b, b + 1, b + 2);
                    current.clear();
                }
                i += 3;
            }
        } else if (tok == "endfacet") {
            current.clear();
        }
    }
    if (res.mesh.triangles.empty()) {
        res.error = "No triangles found in STL file";
        return res;
    }
    res.ok = true;
    res.format = "stl-ascii";
    return res;
}

MeshLoadResult loadObjFromMemory(const std::string& text) {
    MeshLoadResult res;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string rawLine = nl == std::string::npos ? text.substr(pos) : text.substr(pos, nl - pos);
        if (nl == std::string::npos) pos = text.size() + 1;
        else pos = nl + 1;

        std::string line = rawLine;
        while (!line.empty() && line.back() == '\r') line.pop_back();
        auto hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        std::vector<std::string> parts = splitWhitespace(line);
        if (parts.empty()) continue;
        if (parts[0] == "v") {
            double x, y, z;
            if (parts.size() >= 4 && parseDouble(parts[1], x) && parseDouble(parts[2], y) && parseDouble(parts[3], z))
                res.mesh.vertices.emplace_back(x, y, z);
        } else if (parts[0] == "f") {
            std::vector<int> idx;
            bool bad = false;
            for (size_t k = 1; k < parts.size(); ++k) {
                const std::string& item = parts[k];
                auto slash = item.find('/');
                std::string vs = slash != std::string::npos ? item.substr(0, slash) : item;
                if (vs.empty()) continue;
                long long vi;
                if (!parseInt(vs, vi)) continue;
                long long count = (long long)res.mesh.vertices.size();
                vi = vi < 0 ? count + vi : vi - 1;
                if (vi < 0 || vi >= count) {
                    res.error = "OBJ face refers to a missing vertex";
                    res.mesh = Mesh();
                    return res;
                }
                idx.push_back((int)vi);
            }
            (void)bad;
            for (size_t k = 1; k + 1 < idx.size(); ++k)
                res.mesh.triangles.emplace_back(idx[0], idx[k], idx[k + 1]);
        }
    }
    if (res.mesh.triangles.empty()) {
        res.error = "No faces found in OBJ file";
        return res;
    }
    res.ok = true;
    res.format = "obj";
    return res;
}

MeshLoadResult load3mfFromFile(const std::string& path) {
    MeshLoadResult res;
    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_file(&zip, path.c_str(), 0)) {
        res.error = "Cannot open 3MF archive";
        return res;
    }
    mz_uint num = mz_zip_reader_get_num_files(&zip);
    int best = -1;
    int bestScore = -1;
    for (mz_uint i = 0; i < num; ++i) {
        char nameBuf[1024];
        if (mz_zip_reader_get_filename(&zip, i, nameBuf, sizeof(nameBuf)) == 0) continue;
        std::string n = toLower(nameBuf);
        if (!endsWith(n, ".model")) continue;
        int score = n.find("3dmodel.model") != std::string::npos ? 2 : 1;
        if (score > bestScore) {
            bestScore = score;
            best = (int)i;
        }
    }
    if (best < 0) {
        mz_zip_reader_end(&zip);
        res.error = "3MF archive has no 3D model part";
        return res;
    }
    size_t size = 0;
    void* p = mz_zip_reader_extract_to_heap(&zip, (mz_uint)best, &size, 0);
    if (!p) {
        mz_zip_reader_end(&zip);
        res.error = "Cannot open 3MF archive";
        return res;
    }
    std::string xml((const char*)p, size);
    mz_free(p);
    mz_zip_reader_end(&zip);
    return parse3mfXml(xml);
}

MeshLoadResult parse3mfXml(const std::string& xml) {
    MeshLoadResult res;
    tinyxml2::XMLDocument doc;
    if (doc.Parse(xml.c_str(), xml.size()) != tinyxml2::XML_SUCCESS) {
        res.error = "3MF model part is not valid XML";
        return res;
    }

    std::vector<tinyxml2::XMLElement*> models, objectEls, itemEls;
    for (auto* root = doc.FirstChildElement(); root; root = root->NextSiblingElement())
        collectAll(root, "model", models);
    for (auto* root = doc.FirstChildElement(); root; root = root->NextSiblingElement())
        collectAll(root, "object", objectEls);
    for (auto* root = doc.FirstChildElement(); root; root = root->NextSiblingElement())
        collectAll(root, "item", itemEls);

    std::map<std::string, Object3mf> objects;
    std::vector<std::string> objectOrder;
    struct Item {
        std::string objectId;
        Mat4 transform;
    };
    std::vector<Item> items;
    double unitScale = 1.0;

    for (auto* model : models) {
        std::string unit = attrOr(model, "unit", "");
        if (unit == "micron") unitScale = 0.001;
        else if (unit == "centimeter") unitScale = 10.0;
        else if (unit == "inch") unitScale = 25.4;
        else if (unit == "foot") unitScale = 304.8;
        else if (unit == "meter") unitScale = 1000.0;
        else unitScale = 1.0;
    }

    for (auto* objEl : objectEls) {
        std::string id;
        if (!getAttr(objEl, "id", id)) continue;
        if (objects.find(id) == objects.end()) {
            objects[id] = Object3mf();
            objectOrder.push_back(id);
        }
        Object3mf& obj = objects[id];
        for (auto* child = objEl->FirstChildElement(); child; child = child->NextSiblingElement()) {
            if (localName(child->Name()) != "mesh") continue;
            std::vector<tinyxml2::XMLElement*> vertices, triangles;
            collectAll(child, "vertex", vertices);
            collectAll(child, "triangle", triangles);
            for (auto* v : vertices) {
                std::string xs, ys, zs;
                if (getAttr(v, "x", xs) && getAttr(v, "y", ys) && getAttr(v, "z", zs)) {
                    double x = 0, y = 0, z = 0;
                    parseDouble(xs, x); parseDouble(ys, y); parseDouble(zs, z);
                    obj.mesh.vertices.emplace_back(x, y, z);
                }
            }
            for (auto* t : triangles) {
                long long v1 = 0, v2 = 0, v3 = 0;
                if (parseIntAttr(t, "v1", v1) && parseIntAttr(t, "v2", v2) && parseIntAttr(t, "v3", v3) &&
                    v1 >= 0 && v2 >= 0 && v3 >= 0 &&
                    v1 < (long long)obj.mesh.vertices.size() && v2 < (long long)obj.mesh.vertices.size() &&
                    v3 < (long long)obj.mesh.vertices.size()) {
                    obj.mesh.triangles.emplace_back((int)v1, (int)v2, (int)v3);
                }
            }
        }
        std::vector<tinyxml2::XMLElement*> comps;
        for (auto* child = objEl->FirstChildElement(); child; child = child->NextSiblingElement())
            collectAll(child, "component", comps);
        for (auto* comp : comps) {
            std::string oid;
            if (!getAttr(comp, "objectid", oid)) continue;
            Mat4 xf;
            std::string tr;
            if (getAttr(comp, "transform", tr)) parse3mfMatrix(tr, xf);
            obj.components.emplace_back(oid, xf);
        }
    }

    for (auto* item : itemEls) {
        std::string oid;
        if (!getAttr(item, "objectid", oid)) continue;
        Mat4 xf;
        std::string tr;
        if (getAttr(item, "transform", tr)) parse3mfMatrix(tr, xf);
        items.push_back({oid, xf});
    }

    Mesh output;
    std::function<void(const std::string&, const Mat4&, int)> buildObject =
        [&](const std::string& id, const Mat4& xf, int depth) {
            if (depth > 8) return;
            auto it = objects.find(id);
            if (it == objects.end()) return;
            const Object3mf& obj = it->second;
            if (!obj.mesh.triangles.empty()) output.appendTransformed(obj.mesh, xf);
            for (const auto& c : obj.components) buildObject(c.first, xf * c.second, depth + 1);
        };

    std::vector<Item> validItems;
    for (const auto& it : items)
        if (objects.find(it.objectId) != objects.end()) validItems.push_back(it);
    if (!validItems.empty()) {
        for (const auto& it : validItems) buildObject(it.objectId, it.transform, 0);
    } else {
        Mat4 ident;
        for (const auto& id : objectOrder) buildObject(id, ident, 0);
    }
    if (std::abs(unitScale - 1.0) > 1e-12)
        output = MeshOps::transform(output, Mat4::scaling(Vec3(unitScale, unitScale, unitScale)));
    if (output.triangles.empty()) {
        res.error = "No mesh data found in 3MF file";
        return res;
    }
    res.ok = true;
    res.format = "3mf";
    res.mesh = output;
    return res;
}

bool writeBinaryStl(const Mesh& mesh, const std::string& path) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    unsigned char header[80] = {0};
    const char* sig = "SlicerStudio binary STL";
    std::memcpy(header, sig, std::strlen(sig));
    f.write((const char*)header, 80);
    uint32_t count = (uint32_t)mesh.triangles.size();
    f.write((const char*)&count, 4);
    const float zero = 0.0f;
    const uint16_t attr = 0;
    for (const auto& t : mesh.triangles) {
        f.write((const char*)&zero, 4);
        f.write((const char*)&zero, 4);
        f.write((const char*)&zero, 4);
        for (int k = 0; k < 3; ++k) {
            const Vec3& v = mesh.vertices[t[k]];
            float x = (float)v.x, y = (float)v.y, z = (float)v.z;
            f.write((const char*)&x, 4);
            f.write((const char*)&y, 4);
            f.write((const char*)&z, 4);
        }
        f.write((const char*)&attr, 2);
    }
    f.flush();
    return f.good();
}

std::string toAsciiStl(const Mesh& mesh, const std::string& name) {
    std::string sb;
    sb.reserve(mesh.triangles.size() * 200 + 64);
    sb += "solid " + name + "\n";
    for (const auto& t : mesh.triangles) {
        Vec3 a = mesh.vertices[t.a], b = mesh.vertices[t.b], c = mesh.vertices[t.c];
        Vec3 n = (b - a).cross(c - a).normalized();
        sb += "facet normal " + fmt6(n.x) + " " + fmt6(n.y) + " " + fmt6(n.z) + "\n";
        sb += " outer loop\n";
        const Vec3 vs[3] = {a, b, c};
        for (int k = 0; k < 3; ++k)
            sb += "  vertex " + fmt6(vs[k].x) + " " + fmt6(vs[k].y) + " " + fmt6(vs[k].z) + "\n";
        sb += " endloop\nendfacet\n";
    }
    sb += "endsolid " + name + "\n";
    return sb;
}

} // namespace MeshIo
} // namespace ss
