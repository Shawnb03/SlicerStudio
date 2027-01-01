// SlicerStudio core tests: loaders, mesh operations, slicing, supports, Z contouring, G-code, session.
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Arranger.hpp"
#include "Calibration.hpp"
#include "GCode.hpp"
#include "GCode3mf.hpp"
#include "TextEmboss.hpp"
#include "Mesh.hpp"
#include "Polygons.hpp"
#include "PrusaEngine.hpp"
#include "Scene.hpp"
#include "Settings.hpp"
#include "Slicer.hpp"
#include "WorkSession.hpp"

#include "miniz.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#ifdef _WIN32
#include <process.h>
static int pid() { return _getpid(); }
#else
#include <unistd.h>
static int pid() { return (int)getpid(); }
#endif

namespace fs = std::filesystem;
using namespace ss;

static int g_checks = 0;
static int g_failures = 0;

static void check(bool cond, const std::string& msg) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::cout << "FAIL: " << msg << std::endl;
    }
}

static bool hasFeature(const SliceResult& r, Feature f) {
    return std::find(r.featureOrder.begin(), r.featureOrder.end(), f) != r.featureOrder.end();
}

// Min/max X and Y of all G1 moves in a G-code string.
struct GcodeXY {
    double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
};

static GcodeXY gcodeXY(const std::string& g) {
    GcodeXY b;
    size_t pos = 0;
    while (true) {
        size_t nl = g.find('\n', pos);
        std::string row = nl == std::string::npos ? g.substr(pos) : g.substr(pos, nl - pos);
        if (row.rfind("G1 ", 0) == 0) {
            size_t px = row.find(" X"), py = row.find(" Y");
            if (px != std::string::npos) {
                double x = std::atof(row.c_str() + px + 2);
                b.minX = std::min(b.minX, x); b.maxX = std::max(b.maxX, x);
            }
            if (py != std::string::npos) {
                double y = std::atof(row.c_str() + py + 2);
                b.minY = std::min(b.minY, y); b.maxY = std::max(b.maxY, y);
            }
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return b;
}

// ---------------------------------------------------------------------------------------
// Test meshes
// ---------------------------------------------------------------------------------------

static Mesh makeBox(double sx, double sy, double sz, double cx = 0.0, double cy = 0.0, double z0 = 0.0) {
    Mesh m;
    double x0 = cx - sx / 2, x1 = cx + sx / 2, y0 = cy - sy / 2, y1 = cy + sy / 2, z1 = z0 + sz;
    m.vertices = {
        Vec3(x0, y0, z0), Vec3(x1, y0, z0), Vec3(x1, y1, z0), Vec3(x0, y1, z0),
        Vec3(x0, y0, z1), Vec3(x1, y0, z1), Vec3(x1, y1, z1), Vec3(x0, y1, z1),
    };
    const int t[] = {
        0, 2, 1, 0, 3, 2,  // bottom (z0)
        4, 5, 6, 4, 6, 7,  // top
        0, 1, 5, 0, 5, 4,  // front (y0)
        1, 2, 6, 1, 6, 5,  // right (x1)
        2, 3, 7, 2, 7, 6,  // back (y1)
        3, 0, 4, 3, 4, 7,  // left (x0)
    };
    for (int i = 0; i < 36; i += 3) m.triangles.emplace_back(t[i], t[i + 1], t[i + 2]);
    return m;
}

// A table: a narrow column with a wide slab on top. The slab's underside is a big overhang.
static Mesh makeTable() {
    Mesh m = makeBox(12, 12, 16, 0, 0, 0);
    m.append(makeBox(40, 40, 4, 0, 0, 16));
    return m;
}

// A solid with a sloped underside: the overhang is low at x = -10 and high at x = 10.
static Mesh makeWedgeOverhang() {
    Mesh m;
    double x0 = -10, x1 = 10, y0 = -5, y1 = 5, zb0 = 8, zb1 = 10, zt = 12;
    m.vertices = {
        Vec3(x0, y0, zb0), Vec3(x1, y0, zb1), Vec3(x1, y1, zb1), Vec3(x0, y1, zb0),
        Vec3(x0, y0, zt), Vec3(x1, y0, zt), Vec3(x1, y1, zt), Vec3(x0, y1, zt),
    };
    const int t[] = {
        0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4,
        1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7,
    };
    for (int i = 0; i < 36; i += 3) m.triangles.emplace_back(t[i], t[i + 1], t[i + 2]);
    return m;
}

// A box with a small 1 mm ledge on top: tips near the edge must not be pushed off it.
static Mesh makeLedgeOverhang() {
    Mesh m = makeBox(20, 20, 8, 0, 0, 0);
    m.append(makeBox(22, 22, 2, 0, 0, 8));
    return m;
}

// A box with a front recess: the ceiling inside the recess is an overhang above a
// solid floor. A tree support must lean out through the opening to reach the bed.
static Mesh makeRecessOverhang() {
    Mesh m = makeBox(20, 15, 20, 0, 2.5, 0); // back body, y = -5..10
    m.append(makeBox(20, 5, 6, 0, -7.5, 14)); // top front, z = 14..20
    m.append(makeBox(20, 5, 5, 0, -7.5, 0));  // bottom front, z = 0..5
    m.append(makeBox(6, 5, 9, -7, -7.5, 5));  // left jamb, x = -10..-4
    m.append(makeBox(6, 5, 9, 7, -7.5, 5));   // right jamb, x = 4..10
    return m;
}

static bool allTreeTopsAttached(const Mesh& mesh, const Settings& s, int& topCount) {
    topCount = 0;
    bool attached = true;
    auto layers = Slicer::computeLayers(mesh, s);
    std::vector<double> lz, lh;
    std::vector<Paths2> contours;
    for (const auto& li : layers) {
        lz.push_back(li.z);
        lh.push_back(li.height);
        Slice2D sl = MeshOps::sliceAtZ(mesh, li.z);
        contours.push_back(!sl.loops.empty() ? Polygons::unite(sl.loops) : Paths2());
    }
    auto sup = Supports::generate(mesh, s, lz, lh, contours);
    for (int i = 0; i < (int)sup.size(); ++i) {
        for (const auto& poly : sup[i]) {
            Paths2 one{poly};
            double aboveOverlap = i + 1 < (int)sup.size()
                ? Polygons::pathsArea(Polygons::intersect(one, sup[i + 1])) : 0.0;
            if (aboveOverlap > 1e-3) continue;
            ++topCount;
            double zAbove = lz[i] + (double)s.supportZGap + lh[i] + 0.02;
            Slice2D up = MeshOps::sliceAtZ(mesh, zAbove);
            Paths2 upPoly = !up.loops.empty() ? Polygons::unite(up.loops) : Paths2();
            if (Polygons::pathsArea(Polygons::intersect(one, upPoly)) < 0.01) attached = false;
        }
    }
    return attached;
}

// A UV sphere with radius r sitting at z = z0.
static Mesh makeSphere(double r, int rings, int sectors, double z0) {
    Mesh m;
    for (int i = 0; i <= rings; ++i) {
        double phi = Math::PI * i / rings;
        for (int j = 0; j < sectors; ++j) {
            double theta = 2 * Math::PI * j / sectors;
            m.vertices.emplace_back(r * std::sin(phi) * std::cos(theta), r * std::sin(phi) * std::sin(theta),
                                    z0 + r - r * std::cos(phi));
        }
    }
    for (int i = 0; i < rings; ++i) {
        for (int j = 0; j < sectors; ++j) {
            int a = i * sectors + j;
            int b = i * sectors + (j + 1) % sectors;
            int c = (i + 1) * sectors + j;
            int d = (i + 1) * sectors + (j + 1) % sectors;
            if (i > 0) m.triangles.emplace_back(a, c, b);
            if (i < rings - 1) m.triangles.emplace_back(b, c, d);
        }
    }
    return m;
}

// ---------------------------------------------------------------------------------------
// Loader tests
// ---------------------------------------------------------------------------------------

static std::vector<uint8_t> writeBinaryStl(const Mesh& m) {
    std::vector<uint8_t> out;
    auto put = [&](const void* p, size_t n) {
        const uint8_t* b = (const uint8_t*)p;
        out.insert(out.end(), b, b + n);
    };
    uint8_t header[80] = {0};
    put(header, 80);
    uint32_t n = (uint32_t)m.triangles.size();
    put(&n, 4);
    for (const auto& t : m.triangles) {
        float z3[3] = {0, 0, 0};
        put(z3, 12);
        for (int k = 0; k < 3; ++k) {
            const Vec3& v = m.vertices[t[k]];
            float f[3] = {(float)v.x, (float)v.y, (float)v.z};
            put(f, 12);
        }
        uint16_t attr = 0;
        put(&attr, 2);
    }
    return out;
}

static void testLoaders() {
    Mesh box = makeBox(20, 20, 10);
    // Binary STL
    {
        MeshLoadResult r = MeshIo::loadStlFromMemory(writeBinaryStl(box));
        check(r.ok, "binary STL loads");
        check(r.mesh.triangles.size() == box.triangles.size(), "binary STL triangle count");
        check(r.format == "stl-binary", "binary STL detected");
        check(std::abs(r.mesh.bounds().max.z - 10.0) < 1e-4, "binary STL bounds");
    }
    // ASCII STL
    {
        std::string s = MeshIo::toAsciiStl(box, "cube");
        std::vector<uint8_t> data(s.begin(), s.end());
        MeshLoadResult r = MeshIo::loadStlFromMemory(data);
        check(r.ok, "ASCII STL loads");
        check(r.mesh.triangles.size() == 12, "ASCII STL triangle count");
        check(r.format == "stl-ascii", "ASCII STL detected");
    }
    // OBJ with quads
    {
        std::string obj =
            "# test cube\n"
            "v -5 -5 0\nv 5 -5 0\nv 5 5 0\nv -5 5 0\n"
            "v -5 -5 8\nv 5 -5 8\nv 5 5 8\nv -5 5 8\n"
            "f 1 4 3 2\nf 5 6 7 8\nf 1 2 6 5\nf 2 3 7 6\nf 3 4 8 7\nf 4 1 5 8\n";
        MeshLoadResult r = MeshIo::loadObjFromMemory(obj);
        check(r.ok, "OBJ loads");
        check(r.mesh.triangles.size() == 12, "OBJ quad triangulation");
        check(std::abs(r.mesh.bounds().max.z - 8.0) < 1e-4, "OBJ bounds");
    }
    // 3MF (zip with model part)
    {
        std::string xml =
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<model unit=\"millimeter\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">\n"
            "<resources><object id=\"1\" type=\"model\"><mesh><vertices>\n"
            "<vertex x=\"-5\" y=\"-5\" z=\"0\"/><vertex x=\"5\" y=\"-5\" z=\"0\"/><vertex x=\"5\" y=\"5\" z=\"0\"/><vertex x=\"-5\" y=\"5\" z=\"0\"/>\n"
            "<vertex x=\"-5\" y=\"-5\" z=\"6\"/><vertex x=\"5\" y=\"-5\" z=\"6\"/><vertex x=\"5\" y=\"5\" z=\"6\"/><vertex x=\"-5\" y=\"5\" z=\"6\"/>\n"
            "</vertices><triangles>\n"
            "<triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/>"
            "<triangle v1=\"4\" v2=\"5\" v3=\"6\"/><triangle v1=\"4\" v2=\"6\" v3=\"7\"/>"
            "<triangle v1=\"0\" v2=\"1\" v3=\"5\"/><triangle v1=\"0\" v2=\"5\" v3=\"4\"/>"
            "<triangle v1=\"1\" v2=\"2\" v3=\"6\"/><triangle v1=\"1\" v2=\"6\" v3=\"5\"/>"
            "<triangle v1=\"2\" v2=\"3\" v3=\"7\"/><triangle v1=\"2\" v2=\"7\" v3=\"6\"/>"
            "<triangle v1=\"3\" v2=\"0\" v3=\"4\"/><triangle v1=\"3\" v2=\"4\" v3=\"7\"/>"
            "</triangles></mesh></object></resources>\n"
            "<build><item objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 10 0 0\"/></build>\n"
            "</model>\n";
        fs::path path = fs::temp_directory_path() / ("ss_test_cube_" + std::to_string(pid()) + ".3mf");
        mz_zip_archive zip;
        memset(&zip, 0, sizeof(zip));
        if (mz_zip_writer_init_file(&zip, path.string().c_str(), 0)) {
            mz_zip_writer_add_mem(&zip, "3D/3dmodel.model", xml.data(), xml.size(), MZ_DEFAULT_COMPRESSION);
            mz_zip_writer_finalize_archive(&zip);
            mz_zip_writer_end(&zip);
        }
        MeshLoadResult r = MeshIo::load3mfFromFile(path.string());
        check(r.ok, "3MF loads");
        check(r.mesh.triangles.size() == 12, "3MF triangle count");
        Aabb b = r.mesh.bounds();
        check(std::abs(b.min.x - 5.0) < 1e-3 && std::abs(b.max.x - 15.0) < 1e-3, "3MF build item transform");
        check(std::abs(b.max.z - 6.0) < 1e-3, "3MF bounds z");
        std::error_code ec;
        fs::remove(path, ec);
    }
    // Error paths
    {
        MeshLoadResult r = MeshIo::loadStlFromMemory(std::vector<uint8_t>(3, 0));
        check(!r.ok && !r.error.empty(), "tiny STL is rejected");
        MeshLoadResult r2 = MeshIo::loadMeshFile("does_not_exist.xyz");
        check(!r2.ok && r2.error.find("Unsupported") != std::string::npos, "unknown extension is rejected");
    }
}

// ---------------------------------------------------------------------------------------
// Mesh operation tests
// ---------------------------------------------------------------------------------------

static void testMeshOps() {
    Mesh box = makeBox(20, 20, 10);
    check(MeshOps::isWatertight(box), "box is watertight");
    check(std::abs(MeshOps::signedVolume(box) - 4000.0) < 1e-6, "box volume");

    // Mirror X keeps volume and orientation consistent.
    Mesh mirrored = MeshOps::transform(box, Mat4::mirror(0));
    check(std::abs(MeshOps::signedVolume(mirrored) - 4000.0) < 1e-6, "mirrored box volume");
    Aabb mb = mirrored.bounds();
    check(std::abs(mb.min.x + 10.0) < 1e-9 && std::abs(mb.max.x - 10.0) < 1e-9, "mirrored bounds");

    // Rotate 90 degrees about X then translate.
    Mat4 xf = Mat4::translation(Vec3(0, 0, 5)) * Mat4::rotationAxis(Vec3(1, 0, 0), 90);
    Mesh rot = MeshOps::transform(box, xf);
    check(std::abs(rot.bounds().max.z - 15.0) < 1e-6, "rotated bounds");

    // Ray cast.
    double t = 0;
    Vec3 hit;
    int hitTri = -1;
    bool h = MeshOps::rayMesh(box, Vec3(0, 0, 30), Vec3(0, 0, -1), t, hit, hitTri);
    check(h && std::abs(hit.z - 10.0) < 1e-9, "ray hits box top");

    // Cut at z = 4, keep the top part.
    bool capOk = false;
    Mesh top = MeshOps::cut(box, Vec3(0, 0, 4), Vec3(0, 0, 1), true, capOk);
    check(capOk, "cut cap created");
    check(MeshOps::isWatertight(top), "cut result is watertight");
    check(std::abs(MeshOps::signedVolume(top) - 2400.0) < 1e-3, "cut volume");
    Aabb cb = top.bounds();
    check(std::abs(cb.min.z - 4.0) < 1e-6 && std::abs(cb.max.z - 10.0) < 1e-6, "cut bounds");
    bool capOk2 = false;
    Mesh bottom = MeshOps::cut(box, Vec3(0, 0, 4), Vec3(0, 0, 1), false, capOk2);
    check(capOk2 && std::abs(MeshOps::signedVolume(bottom) - 1600.0) < 1e-3, "cut keeps the other side");

    // Slice at z = 5.
    Slice2D sl = MeshOps::sliceAtZ(box, 5.0);
    check(sl.segments.size() > 0, "slice segments");
    Paths2 loops = Polygons::stitchSegments(sl.segments);
    check(loops.size() == 1, "slice loop stitched");
    check(std::abs(Polygons::pathsArea(loops) - 400.0) < 1e-3, "slice area");

    // Polygon offsets.
    Paths2 square{Path2{Vec2(0, 0), Vec2(10, 0), Vec2(10, 10), Vec2(0, 10)}};
    Paths2 grown = Polygons::offset(square, 1.0);
    check(std::abs(Polygons::pathsArea(grown) - (100.0 + 40.0 + Math::PI)) < 0.2, "offset grow area");
    Paths2 shrunk = Polygons::offset(square, -1.0);
    check(std::abs(Polygons::pathsArea(shrunk) - 64.0) < 0.05, "offset shrink area");
    check(Polygons::pointInPaths(square, Vec2(5, 5)), "point inside square");
    check(!Polygons::pointInPaths(square, Vec2(15, 5)), "point outside square");

    // Line clipping against a square with a hole.
    Paths2 ring{
        Path2{Vec2(0, 0), Vec2(10, 0), Vec2(10, 10), Vec2(0, 10)},
        Path2{Vec2(3, 3), Vec2(3, 7), Vec2(7, 7), Vec2(7, 3)},
    };
    Paths2 clipped = Polygons::clipLine(Vec2(-5, 5), Vec2(15, 5), ring);
    check(clipped.size() == 2 && std::abs(Polygons::pathLength(clipped[0], false) - 3.0) < 1e-6 &&
              std::abs(Polygons::pathLength(clipped[1], false) - 3.0) < 1e-6,
          "line clip across a ring gives two spans");
}

// ---------------------------------------------------------------------------------------
// Slicing tests
// ---------------------------------------------------------------------------------------

static void testSliceCube() {
    Mesh box = makeBox(20, 20, 10);
    Settings s;
    SliceResult r = Slicer::sliceMesh(box, s);
    check(r.ok, "cube slices");
    check(r.layers.size() == 50, "cube layer count (10 mm / 0.2 mm layers, first layer 0.20)");
    {
        Settings defaults;
        check(std::abs((double)defaults.firstLayerHeight - 0.2) < 1e-9, "default first layer height is 0.20 mm");
        check(std::abs((double)defaults.firstLayerFlow - 1.0) < 1e-9, "default first layer flow is 1.0");
    }
    {
        auto layer0Filament = [](const SliceResult& res) {
            double sum = 0.0;
            for (const auto& m : res.moves) if (m.layer == 0 && m.extrusion > 0.0) sum += m.extrusion;
            return sum;
        };
        Settings f1;
        f1.firstLayerFlow = 1.2;
        SliceResult rf = Slicer::sliceMesh(box, f1);
        double base = layer0Filament(r);
        double boosted = layer0Filament(rf);
        check(rf.ok && base > 0.0 && std::abs(boosted / base - 1.2) < 0.02,
              "first layer flow scales first layer extrusion only");
    }
    check(r.moves.size() > 100, "cube has moves");
    check(hasFeature(r, Feature::Skirt), "skirt present");
    check(hasFeature(r, Feature::PerimeterOuter), "outer perimeter present");
    check(hasFeature(r, Feature::PerimeterInner), "inner perimeter present");
    check(hasFeature(r, Feature::Infill), "infill present");
    check(hasFeature(r, Feature::SolidInfill), "solid infill present");
    check(!hasFeature(r, Feature::Support), "no supports when disabled");
    check(!hasFeature(r, Feature::Bridge), "no bridges on a plain cube");
    check(r.stats.filamentMm > 100.0, "filament used");
    check(r.stats.timeSeconds > 10.0, "time estimated");

    std::string g = GCodeWriter::writeGcode(r, s, "cube.stl");
    check(g.find(";LAYER:0") != std::string::npos, "gcode has layer marker");
    check(g.find(";TYPE:PerimeterOuter") != std::string::npos, "gcode has type marker");
    check(g.find("G28") != std::string::npos, "gcode homes");
    check(g.find("M83") != std::string::npos, "gcode sets relative extrusion");
    check(g.find("M84") != std::string::npos, "gcode ends");
    check(g.find(";LAYER:49") != std::string::npos, "gcode has last layer");

    // Printer defaults: Duet 3 6HC in SBC mode, 0.4 mm nozzle, 370 x 250 x 270 mm.
    Settings d;
    check(d.bedSizeX == 370.0 && d.bedSizeY == 250.0 && d.bedSizeZ == 270.0,
          "default bed matches the printer (370 x 250 x 270)");
    check(d.nozzleDiameter == 0.4, "default nozzle is 0.4 mm");
    check(d.gcodeFlavor == 0.0, "default G-code flavour is Duet RRF 3");
    check(g.find("; g-code flavour: Duet RRF 3") != std::string::npos, "gcode header names the Duet flavour");
    check(g.find("M106 P0 S1.00") != std::string::npos, "Duet fan command uses P0 and S0..1");
    check(g.find("M106 S255") == std::string::npos, "Duet output has no Marlin fan value");
    check(g.find("M140 S60 ; set bed temperature") != std::string::npos, "Duet start sets bed temperature");
    check(g.find("G10 P0 R210 S210") != std::string::npos, "Duet start sets tool 0 temperature with G10");
    check(g.find("T0 ; select tool 0") != std::string::npos, "Duet start selects tool 0");
    check(g.find("M190 S60 ; wait for bed") != std::string::npos, "Duet start waits for the bed");
    check(g.find("M116 ; wait for tool 0 temperature") != std::string::npos, "Duet start waits for tool 0 temperature with M116");
    check(g.find("T0 ; select tool 0") < g.find(";LAYER:0"), "Duet start heating block comes before layer 0");
    // The bed centre is the slicer origin; G-code must use printer coordinates (X0 Y0 at the bed corner).
    {
        GcodeXY b = gcodeXY(g);
        check(b.minX >= 0.0 && b.maxX <= 370.0 && b.minY >= 0.0 && b.maxY <= 250.0,
              "G-code X/Y are in printer coordinates (inside the bed)");
        check(b.minX > 100.0 && b.minY > 50.0 && b.maxX < 270.0 && b.maxY < 200.0,
              "centred cube prints near the bed centre, not at X0 Y0");
    }
    // Printer X0 Y0 is the bed bottom-left corner. A model placed there in slicer
    // coordinates (bed centre = 0,0) must print at low printer X and Y, inside the bed.
    {
        Settings cs;
        cs.skirtLoops = 0;
        cs.brimWidth = 0;
        Mesh corner = makeBox(20, 20, 2, -175.0, -115.0);
        SliceResult cr = Slicer::sliceMesh(corner, cs);
        GcodeXY b = gcodeXY(GCodeWriter::writeGcode(cr, cs, "corner.stl"));
        check(cr.ok, "corner cube slices");
        check(b.minX >= 0.0 && b.minX < 1.0 && b.minY >= 0.0 && b.minY < 1.0,
              "model at the bed bottom-left corner prints at printer X0 Y0");
        check(b.maxX > 19.0 && b.maxX <= 20.1 && b.maxY > 19.0 && b.maxY <= 20.1,
              "model at the bed bottom-left corner stays near X20 Y20");
    }
    // Non-Duet flavours keep the M104/M109 start commands.
    s.gcodeFlavor = 1;
    std::string gm = GCodeWriter::writeGcode(r, s, "cube.stl");
    check(gm.find("M104 S210") != std::string::npos && gm.find("M109 S210") != std::string::npos,
          "Marlin start uses M104/M109");
    s.gcodeFlavor = 0;

    // All six G-code flavours: header name and fan command form.
    check(GCodeWriter::FlavorNames.size() == 6, "six G-code flavours are listed");
    std::vector<std::tuple<int, std::string, std::string>> flavors = {
        {0, "Duet RRF 3", "M106 P0 S1.00"}, {1, "Marlin 2", "M106 S255"}, {2, "Klipper", "M106 S255"},
        {3, "Smoothieware", "M106 S1.00"}, {4, "Repetier", "M106 S255"}, {5, "OctoPrint", "M106 S255"},
    };
    for (const auto& [idx, name, fan] : flavors) {
        s.gcodeFlavor = idx;
        std::string gf = GCodeWriter::writeGcode(r, s, "cube.stl");
        check(gf.find("; g-code flavour: " + name) != std::string::npos, "flavour header: " + name);
        check(gf.find(fan + " ; part cooling fan") != std::string::npos, "flavour fan command: " + name);
        check(gf.find("M83") != std::string::npos && gf.find("G28") != std::string::npos && gf.find("M84") != std::string::npos,
              "flavour shares the common moves: " + name);
    }
}

static void testSliceSupports() {
    Mesh table = makeTable();
    // Normal supports
    double normalFil;
    {
        Settings s;
        s.supportEnabled = 1;
        s.supportType = 0;
        s.layerHeight = 0.3;
        s.firstLayerHeight = 0.3;
        SliceResult r = Slicer::sliceMesh(table, s);
        check(r.ok, "table slices with normal supports");
        check(hasFeature(r, Feature::Support), "normal supports generated");
        normalFil = r.stats.byFeature[(int)Feature::Support].filamentMm;
        check(normalFil > 10.0, "normal supports extrude filament");
    }
    // Tree supports (organic)
    {
        Settings s;
        s.supportEnabled = 1;
        s.supportType = 2;
        s.layerHeight = 0.3;
        s.firstLayerHeight = 0.3;
        SliceResult r = Slicer::sliceMesh(table, s);
        check(r.ok, "table slices with tree supports");
        check(hasFeature(r, Feature::Support), "tree supports generated");
        double treeFil = r.stats.byFeature[(int)Feature::Support].filamentMm;
        check(treeFil > 5.0, "tree supports extrude filament");
        check(treeFil < normalFil, "tree supports use less filament than grid supports on the table");
        // Tree branches must stay outside every object outline and respect the XY gap.
        {
            Settings ts;
            ts.supportEnabled = 1;
            ts.supportType = 2;
            ts.layerHeight = 0.3;
            ts.firstLayerHeight = 0.3;
            auto layers = Slicer::computeLayers(table, ts);
            std::vector<double> lz, lh;
            std::vector<Paths2> contours;
            for (const auto& li : layers) {
                lz.push_back(li.z);
                lh.push_back(li.height);
                Slice2D sl = MeshOps::sliceAtZ(table, li.z);
                contours.push_back(!sl.loops.empty() ? Polygons::unite(sl.loops) : Paths2());
            }
            auto sup = Supports::generate(table, ts, lz, lh, contours);
            bool anySupport = false;
            bool staysOutside = true;
            for (size_t i = 0; i < sup.size(); ++i) {
                if (sup[i].empty()) continue;
                anySupport = true;
                if (contours[i].empty()) continue;
                Paths2 grown = Polygons::offset(contours[i], (double)ts.supportXYGap);
                double overlap = Polygons::pathsArea(Polygons::intersect(sup[i], grown));
                if (overlap > 1e-4) staysOutside = false;
            }
            check(anySupport, "tree support boundary check has supports");
            check(staysOutside, "tree supports stay outside the object outline and gap");

            // Tree branches must not be hollow single-wall tubes. Measure the emitted
            // support filament against the solid volume of the branch cross-sections.
            double totalArea = 0.0;
            for (const auto& layer : sup) totalArea += Polygons::pathsArea(layer);
            double fd = (double)ts.filamentDiameter;
            double solidFil = totalArea * (double)ts.layerHeight / (Math::PI * fd * fd * 0.25);
            double emitted = r.stats.byFeature[(int)Feature::Support].filamentMm +
                r.stats.byFeature[(int)Feature::SupportInterface].filamentMm;
            check(emitted > solidFil * 1.1, "tree support branches print solid walls");

            // Tree supports must also reach the object and attach under its overhang.
            int top = -1;
            for (int i = (int)sup.size() - 1; i >= 0; --i)
                if (!sup[i].empty()) { top = i; break; }
            check(top >= 0, "tree support attachment check has a top layer");
            if (top >= 0) {
                const double overhangZ = 16.0; // underside of the table slab in makeTable()
                double gap = overhangZ - lz[top];
                check(gap >= (double)ts.supportZGap - 1e-6 &&
                      gap <= (double)ts.supportZGap + ts.layerHeight + 1e-6,
                      "tree support top layer reaches within Z gap of the overhang");
                Slice2D slab = MeshOps::sliceAtZ(table, overhangZ + 0.05);
                Paths2 footprint = !slab.loops.empty() ? Polygons::unite(slab.loops) : Paths2();
                double under = Polygons::pathsArea(Polygons::intersect(sup[top], footprint));
                check(under > 1.0, "tree support top layer sits under the overhang footprint");
                check(sup[top].size() >= 30, "tree supports place many tips across a large overhang");
                if (!contours[top].empty()) {
                    Paths2 nearBand = Polygons::offset(contours[top], (double)ts.supportXYGap + 0.5);
                    double near = Polygons::pathsArea(Polygons::intersect(sup[top], nearBand));
                    check(near > 1e-4, "tree support top layer comes close to the object at the attachment layer");
                }
            }
            // Every branch top must end under the object, not in mid-air. A branch that
            // jumps sideways and breaks from the layer above leaves a detached top.
            bool allTopsAttached = true;
            int topCount = 0;
            for (int i = 0; i < (int)sup.size(); ++i) {
                for (const auto& poly : sup[i]) {
                    Paths2 one{poly};
                    double aboveOverlap = i + 1 < (int)sup.size()
                        ? Polygons::pathsArea(Polygons::intersect(one, sup[i + 1])) : 0.0;
                    if (aboveOverlap > 1e-3) continue;
                    ++topCount;
                    double zAbove = lz[i] + (double)ts.supportZGap + lh[i] + 0.02;
                    Slice2D up = MeshOps::sliceAtZ(table, zAbove);
                    Paths2 upPoly = !up.loops.empty() ? Polygons::unite(up.loops) : Paths2();
                    if (Polygons::pathsArea(Polygons::intersect(one, upPoly)) < 0.01) allTopsAttached = false;
                }
            }
            check(topCount > 0 && allTopsAttached, "every tree support top ends under the object");
            // Tree supports must be printable without overhangs of their own: each layer
            // may stick out past the layer below only by the branch slope allowance.
            bool noTreeOverhang = true;
            double maxLean = std::tan((double)ts.treeBranchAngle * Math::PI / 180.0);
            for (int i = 1; i < (int)sup.size(); ++i) {
                if (sup[i].empty() || sup[i - 1].empty()) continue;
                double dz = lz[i] - lz[i - 1];
                Paths2 allowed = Polygons::offset(sup[i - 1], maxLean * dz + 0.05);
                if (Polygons::pathsArea(Polygons::difference(sup[i], allowed)) > 0.05) noTreeOverhang = false;
            }
            check(noTreeOverhang, "tree supports have no overhangs between layers");
        }
        // Sloped undersides need tips at their local height, not all at the lowest corner.
        {
            Settings ws;
            ws.supportEnabled = 1;
            ws.supportType = 2;
            ws.layerHeight = 0.21;
            ws.firstLayerHeight = 0.21;
            int wedgeTops = 0;
            check(allTreeTopsAttached(makeWedgeOverhang(), ws, wedgeTops) && wedgeTops > 0,
                  "tree supports attach to a sloped overhang");
        }
        // Narrow ledges: a tip pushed out by the branch radius would sit off the edge.
        {
            Settings ls;
            ls.supportEnabled = 1;
            ls.supportType = 3; // tree slim has the smallest tip radius
            ls.layerHeight = 0.21;
            ls.firstLayerHeight = 0.21;
            int ledgeTops = 0;
            check(allTreeTopsAttached(makeLedgeOverhang(), ls, ledgeTops) && ledgeTops > 0,
                  "tree support tips stay under a narrow overhang ledge");
        }
        // Overhangs inside a recess on the object: the tree must lean out through the
        // opening before it reaches the solid floor, then reach the bed.
        {
            Settings rs;
            rs.supportEnabled = 1;
            rs.supportType = 2;
            rs.layerHeight = 0.24;
            rs.firstLayerHeight = 0.24;
            int recessTops = 0;
            check(allTreeTopsAttached(makeRecessOverhang(), rs, recessTops) && recessTops > 0,
                  "tree supports route out of a recess and attach to its ceiling overhang");
        }
        // Curved overhang with many small triangles: dense tips must not merge into a
        // circle that misses the tips and gets deleted.
        {
            Settings ds;
            ds.supportEnabled = 1;
            ds.supportType = 2;
            ds.layerHeight = 0.24;
            ds.firstLayerHeight = 0.24;
            int sphereTops = 0;
            Mesh sm = makeSphere(10, 24, 32, 8);
            // makeSphere faces point inward; flip them so the lower half is an overhang.
            for (auto& t : sm.triangles) std::swap(t.b, t.c);
            check(allTreeTopsAttached(sm, ds, sphereTops) && sphereTops > 0,
                  "tree supports attach to a dense curved overhang");
        }
        // Fine layers (0.08 mm): the allowed lean per layer is very small. Branches
        // must still bend, merge and reach the build plate without overhangs.
        {
            Settings fs;
            fs.supportEnabled = 1;
            fs.supportType = 2;
            fs.layerHeight = 0.08;
            fs.firstLayerHeight = 0.2;
            int fineTops = 0;
            check(allTreeTopsAttached(table, fs, fineTops) && fineTops > 0,
                  "tree supports work at 0.08 mm layer height");
            auto layers = Slicer::computeLayers(table, fs);
            std::vector<double> lz, lh;
            std::vector<Paths2> contours;
            for (const auto& li : layers) {
                lz.push_back(li.z);
                lh.push_back(li.height);
                Slice2D sl = MeshOps::sliceAtZ(table, li.z);
                contours.push_back(!sl.loops.empty() ? Polygons::unite(sl.loops) : Paths2());
            }
            auto sup = Supports::generate(table, fs, lz, lh, contours);
            check(!sup.empty() && !sup[0].empty(), "0.08 mm tree supports reach the build plate");
            bool fineNoOverhang = true;
            double maxLeanFine = std::tan((double)fs.treeBranchAngle * Math::PI / 180.0);
            for (int i = 1; i < (int)sup.size(); ++i) {
                if (sup[i].empty() || sup[i - 1].empty()) continue;
                double dz = lz[i] - lz[i - 1];
                Paths2 allowed = Polygons::offset(sup[i - 1], maxLeanFine * dz + 0.05);
                if (Polygons::pathsArea(Polygons::difference(sup[i], allowed)) > 0.05) fineNoOverhang = false;
            }
            check(fineNoOverhang, "0.08 mm tree supports have no overhangs between layers");
            // Smallest branch angle gives a very small lean per layer at 0.08 mm.
            Settings fsMin = fs;
            fsMin.treeBranchAngle = 5.0;
            int minTops = 0;
            check(allTreeTopsAttached(table, fsMin, minTops) && minTops > 0,
                  "0.08 mm tree supports work with the smallest branch angle");
            // Largest angle and smallest tip diameter.
            Settings fsMax = fs;
            fsMax.treeBranchAngle = 80.0;
            fsMax.treeTipDiameter = 0.3;
            fsMax.supportXYGap = 0.0;
            int maxTops = 0;
            check(allTreeTopsAttached(table, fsMax, maxTops) && maxTops > 0,
                  "0.08 mm tree supports work with the largest branch angle and smallest tip");
        }
        // Tree branch diameter changes the branch size and filament use.
        {
            Settings ts = s;
            ts.supportInterfaceLayers = 0;
            ts.treeBranchDiameter = 0.8;
            SliceResult thin = Slicer::sliceMesh(table, ts);
            ts.treeBranchDiameter = 4.0;
            SliceResult thick = Slicer::sliceMesh(table, ts);
            check(thin.ok && thick.ok, "tree branch diameter slices");
            check(thick.stats.byFeature[(int)Feature::Support].filamentMm >
                  thin.stats.byFeature[(int)Feature::Support].filamentMm,
                  "larger tree branch diameter uses more support filament");
        }
        // Support density changes the infill inside tree branches.
        {
            Settings ts = s;
            ts.supportInterfaceLayers = 0;
            ts.supportDensity = 10.0;
            SliceResult low = Slicer::sliceMesh(table, ts);
            ts.supportDensity = 80.0;
            SliceResult high = Slicer::sliceMesh(table, ts);
            check(low.ok && high.ok, "tree support density slices");
            check(high.stats.byFeature[(int)Feature::Support].filamentMm >
                  low.stats.byFeature[(int)Feature::Support].filamentMm,
                  "higher support density uses more tree support filament");
        }

        std::string g = GCodeWriter::writeGcode(r, s, "table.stl");
        check(g.find(";TYPE:Support") != std::string::npos, "gcode marks support moves");

        // Support interface layers (roof).
        s.supportInterfaceLayers = 2;
        SliceResult ri = Slicer::sliceMesh(table, s);
        check(ri.ok && hasFeature(ri, Feature::SupportInterface), "tree supports add interface roof layers");
        check(ri.stats.byFeature[(int)Feature::SupportInterface].filamentMm > 0.5, "support interface extrudes filament");
        std::string gi = GCodeWriter::writeGcode(ri, s, "table.stl");
        check(gi.find(";TYPE:SupportInterface") != std::string::npos, "gcode marks support interface moves");

        // Tree slim uses thinner branches.
        Settings slim = s.clone();
        slim.supportType = 3;
        slim.supportInterfaceLayers = 0;
        SliceResult rs = Slicer::sliceMesh(table, slim);
        check(rs.ok && hasFeature(rs, Feature::Support), "tree slim supports generated");
        double slimFil = rs.stats.byFeature[(int)Feature::Support].filamentMm;
        check(slimFil < treeFil, "tree slim uses less filament than tree organic");
        check(Supports::supportTypeName(slim) == "Tree slim", "support type name: Tree slim");
    }
    // Grid vs snug and interface layers on grid supports.
    {
        Settings g0;
        g0.supportEnabled = 1;
        g0.supportType = 0;
        g0.layerHeight = 0.3;
        g0.firstLayerHeight = 0.3;
        g0.supportInterfaceLayers = 0;
        SliceResult rg = Slicer::sliceMesh(table, g0);
        check(rg.ok && hasFeature(rg, Feature::Support) && !hasFeature(rg, Feature::SupportInterface),
              "grid supports without interface layers");
        g0.supportType = 1;
        SliceResult rsn = Slicer::sliceMesh(table, g0);
        double gridFil = rg.stats.byFeature[(int)Feature::Support].filamentMm;
        double snugFil = rsn.stats.byFeature[(int)Feature::Support].filamentMm;
        check(rsn.ok && hasFeature(rsn, Feature::Support), "snug supports generated");
        check(snugFil > gridFil, "snug supports are solid and use more filament than grid supports");
        g0.supportType = 0;
        g0.supportInterfaceLayers = 2;
        SliceResult rif = Slicer::sliceMesh(table, g0);
        check(rif.ok && hasFeature(rif, Feature::SupportInterface), "grid supports add interface roof layers");
    }
    // Disabled supports
    {
        Settings s;
        s.layerHeight = 0.3;
        SliceResult r = Slicer::sliceMesh(table, s);
        check(r.ok && !hasFeature(r, Feature::Support), "supports disabled by default");
    }
}

static void testZContouring() {
    Mesh sphere = makeSphere(15.0, 24, 32, 0.0);
    Settings s;
    s.layerHeight = 0.2;
    s.firstLayerHeight = 0.2;
    s.supportEnabled = 0;
    SliceResult fixedR = Slicer::sliceMesh(sphere, s);
    check(fixedR.ok, "sphere slices with fixed layers");

    s.zContourEnabled = 1;
    s.zContourMode = 0;
    s.zContourMinHeight = 0.06;
    s.zContourMaxHeight = 0.3;
    s.zContourDetail = 1.0;
    s.zContourSmooth = 2;
    SliceResult adaptive = Slicer::sliceMesh(sphere, s);
    check(adaptive.ok, "sphere slices with Z-axis contouring");
    double minH = 1e9, maxH = 0;
    // The last layer is trimmed to the model top, so it is checked separately.
    for (size_t i = 0; i + 1 < adaptive.layers.size(); ++i) {
        minH = std::min(minH, adaptive.layers[i].height);
        maxH = std::max(maxH, adaptive.layers[i].height);
    }
    check(adaptive.layers.size() > fixedR.layers.size(), "adaptive layers add thin layers on the dome");
    check(maxH - minH > 0.05, "adaptive layer heights vary");
    check(maxH <= (double)s.zContourMaxHeight + 1e-6 && minH >= (double)s.zContourMinHeight - 1e-6,
          "adaptive heights stay in bounds");
    check(adaptive.moves.size() > fixedR.moves.size(), "adaptive slice has more moves");

    // Manual profile mode.
    Settings m = s.clone();
    m.zContourMode = 1;
    m.zContourProfile = {Vec2(0.0, 0.3), Vec2(10.0, 0.1), Vec2(30.0, 0.3)};
    std::vector<LayerInfo> layers = Slicer::computeLayers(sphere, m);
    check(layers.size() > 0, "manual contour profile produces layers");
    double firstRegion = layers.size() > 10 ? layers[5].height : 0.0;
    check(firstRegion > 0.2, "manual profile uses thick layers at low Z");
    SliceResult manual = Slicer::sliceMesh(sphere, m);
    check(manual.ok, "manual Z contour profile slices");
}

static void testInfillAndOverrides() {
    Mesh box = makeBox(30, 30, 6);
    double gridPatternFil = 0.0, cubicFil = 0.0, adaptiveFil = 0.0, lightningFil = 0.0;
    for (int pattern = 0; pattern < 9; ++pattern) {
        Settings s;
        s.infillPattern = pattern;
        s.infillDensity = 25;
        s.perimeters = 1;
        s.firstLayerHeight = 0.2;
        s.solidTopLayers = 1;
        s.solidBottomLayers = 1;
        SliceResult r = Slicer::sliceMesh(box, s);
        check(r.ok, "pattern slices (" + std::to_string(pattern) + ")");
        check(hasFeature(r, Feature::Infill), "sparse infill present (" + std::to_string(pattern) + ")");
        double infil = r.stats.byFeature[(int)Feature::Infill].filamentMm;
        check(infil > 1.0, "sparse infill has filament (" + std::to_string(pattern) + ")");
        if (pattern == 1) gridPatternFil = infil;
        if (pattern == 5) cubicFil = infil;
        if (pattern == 7) lightningFil = infil;
        if (pattern == 8) adaptiveFil = infil;
    }
    check(lightningFil < gridPatternFil, "lightning infill uses less filament than grid");
    check(adaptiveFil > cubicFil, "adaptive cubic uses more filament than cubic near the walls");
    check(SettingsTable::find("infillPattern") != nullptr && SettingsTable::find("infillPattern")->enumNames.size() == 9,
          "nine infill patterns are listed");

    // Z-range override: fully solid in a middle band.
    Settings s2;
    s2.infillDensity = 10;
    s2.perimeters = 1;
    s2.firstLayerHeight = 0.2;
    s2.solidTopLayers = 1;
    s2.solidBottomLayers = 1;
    SliceResult baseR = Slicer::sliceMesh(box, s2);
    ZRangeOverride zr;
    zr.startZ = 2.0;
    zr.endZ = 4.0;
    zr.values["infillDensity"] = 100.0;
    std::vector<ZRangeOverride> zrList{zr};
    SliceResult over = Slicer::sliceMesh(box, s2, &zrList);
    check(over.ok, "Z-range override slices");
    check(over.stats.filamentMm > baseR.stats.filamentMm, "Z-range override adds material");

    // Per-object delta helpers.
    Settings mod = s2.clone();
    mod.layerHeight = 0.1;
    mod.infillDensity = 55;
    SettingsDelta d = SettingsOps::diff(s2, mod);
    check(d.count() == 2 && d.contains("layerHeight") && d.contains("infillDensity"), "Diff finds changed keys");
    Settings applied = SettingsOps::applyDelta(s2, d);
    check(std::abs((double)applied.layerHeight - 0.1) < 1e-12 && std::abs((double)applied.infillDensity - 55.0) < 1e-12,
          "ApplyDelta");
    // Settings key lookup.
    mod.set("supportEnabled", 1.0);
    check(mod.getBool("supportEnabled"), "settings set/get by key");
    const SettingDef* def = SettingsTable::find("layerHeight");
    check(def != nullptr && def->type == SettingType::Double, "setting definition lookup");
    check(SettingsTable::Defs.size() >= 50, "settings table has all fields");
    check(SettingsTable::overrideKeys().size() == 65, "65 override keys");
}

static void testBrimAndFirstLayer() {
    Mesh box = makeBox(20, 20, 2);
    Settings s;
    s.brimWidth = 3.0;
    s.skirtLoops = 0;
    s.firstLayerHeight = 0.2;
    SliceResult r = Slicer::sliceMesh(box, s);
    check(r.ok, "brim slice");
    check(hasFeature(r, Feature::Brim), "brim present");
    check(!hasFeature(r, Feature::Skirt), "skirt disabled");
}

static std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void testWorkSession() {
    fs::path tmp = fs::temp_directory_path() / ("ss_session_" + std::to_string(pid()));
    fs::create_directories(tmp);
    fs::path model = tmp / "box.stl";
    {
        auto data = writeBinaryStl(makeBox(20, 20, 10));
        std::ofstream out(model, std::ios::binary);
        out.write((const char*)data.data(), (std::streamsize)data.size());
    }

    WorkSession session;
    session.activeProcessObj().settings.supportEnabled = 1;
    session.activeProcessObj().settings.supportType = 2;
    session.activeProcessObj().settings.infillDensity = 20;
    SceneObject* obj = session.loadModel(model.string());
    check(obj != nullptr, "session loads a model");
    check(obj != nullptr && std::abs(obj->position.z) < 1e-9, "loaded model sits on the bed");

    check(session.sliceAll(), "session slices");
    check(session.layerCount() > 5, "session layer count");
    std::string summary = session.slicingSummary();
    check(summary.find("layers=") != std::string::npos && summary.find("moves=") != std::string::npos,
          "slicing summary has the stats");
    fs::path g1 = tmp / "out.gcode";
    check(session.exportGcode(g1.string()), "session exports G-code");
    std::string gcode = readFile(g1);
    check(gcode.size() > 2000 && gcode.find(";LAYER:0") != std::string::npos && gcode.find("G28") != std::string::npos &&
              gcode.find("M84") != std::string::npos,
          "exported G-code has content and markers");

    // Project round trip.
    obj->rotation = Vec3(0, 0, 15);
    obj->position = Vec3(3, -4, 0);
    obj->overrides["perimeters"] = 1;
    session.activeProcessObj().name = "My Process";
    session.activeProcessObj().settings.layerHeight = 0.16;
    fs::path proj = tmp / "proj.slicerstudio";
    check(session.saveProject(proj.string()), "session saves a project");
    check(fs::exists(proj), "project file written");

    WorkSession s2;
    check(s2.openProject(proj.string()), "session opens the project");
    check(s2.objects.size() == 1 && std::abs(s2.objects[0].position.x - 3) < 1e-9, "object position restored");
    check(s2.processes.size() == 3 && s2.processes[s2.activeProcess].name == "My Process", "process restored");
    check(std::abs((double)s2.activeProcessObj().settings.layerHeight - 0.16) < 1e-9, "process setting restored");
    check(s2.objects[0].overrides.count() == 1 && s2.objects[0].overrides.contains("perimeters"),
          "per-object override restored");
    check(s2.sliceAll(), "session slices after reopening the project");
    fs::path g2 = tmp / "out2.gcode";
    check(s2.exportGcode(g2.string()) && fs::file_size(g2) > 2000, "second G-code file has content");

    // Mesh asset: object without source file is written next to the project.
    s2.objects[0].filePath = "";
    s2.objects[0].mesh = MeshOps::transform(s2.objects[0].mesh, Mat4::mirror(0));
    fs::path proj2 = tmp / "proj2.slicerstudio";
    check(s2.saveProject(proj2.string()), "project with asset saves");
    check(fs::exists(tmp / "proj2_assets"), "asset folder created");
    WorkSession s3;
    check(s3.openProject(proj2.string()) && s3.objects.size() == 1 && s3.objects[0].mesh.triangles.size() == 12,
          "project with asset reopens");

    std::error_code ec;
    fs::remove_all(tmp, ec);
}

// ---------------------------------------------------------------------------------------
// Area 1/2 feature tests
// ---------------------------------------------------------------------------------------

static Vec3 firstOuterStart(const SliceResult& r, int layer) {
    for (const auto& m : r.moves)
        if (m.layer == layer && m.feature == Feature::PerimeterOuter && m.extrusion > 0) return m.from;
    return Vec3(1e9, 1e9, 0);
}

static int countMoves(const SliceResult& r, Feature f) {
    int n = 0;
    for (const auto& m : r.moves)
        if (m.feature == f) ++n;
    return n;
}

static void testSeamAndQuality() {
    Mesh box = makeBox(20, 20, 4);
    auto baseSettings = []() {
        Settings s;
        s.layerHeight = 0.2;
        s.firstLayerHeight = 0.2;
        s.perimeters = 1;
        s.solidTopLayers = 2;
        s.solidBottomLayers = 2;
        s.infillDensity = 20;
        return s;
    };

    // Seam: rear places every outer wall start at the lowest-Y corner.
    {
        Settings s = baseSettings();
        s.seamPosition = 2;
        SliceResult r = Slicer::sliceMesh(box, s);
        Vec3 st = firstOuterStart(r, 8);
        check(r.ok && st.y < -9.0, "seam Rear starts the outer wall at the rear edge");
    }
    // Seam: aligned keeps the start point in the same XY across layers.
    {
        Settings s = baseSettings();
        s.seamPosition = 1;
        SliceResult r = Slicer::sliceMesh(box, s);
        Vec3 first = firstOuterStart(r, 5);
        bool same = true;
        for (int l = 6; l <= 12; ++l) {
            Vec3 p = firstOuterStart(r, l);
            if ((Vec2(p.x, p.y) - Vec2(first.x, first.y)).length() > 0.05) same = false;
        }
        check(r.ok && same, "seam Aligned keeps the start point across layers");
    }
    // Seam: random moves the start point between layers.
    {
        Settings s = baseSettings();
        s.seamPosition = 3;
        SliceResult r = Slicer::sliceMesh(box, s);
        double maxDist = 0.0;
        Vec3 first = firstOuterStart(r, 5);
        for (int l = 6; l <= 18; ++l) {
            Vec3 p = firstOuterStart(r, l);
            maxDist = std::max(maxDist, (Vec2(p.x, p.y) - Vec2(first.x, first.y)).length());
        }
        check(r.ok && maxDist > 1.0, "seam Random moves the start point between layers");
    }
    // Paint-on seam: the outer wall start goes to the painted point.
    {
        Settings s = baseSettings();
        s.seamPosition = 2; // painted points override the mode
        std::vector<Vec2> paints{Vec2(9.9, 0.0)};
        SliceResult r = Slicer::sliceMesh(box, s, nullptr, nullptr, nullptr, nullptr, &paints);
        Vec3 st = firstOuterStart(r, 8);
        check(r.ok && st.x > 8.5, "painted seam point moves the outer wall start");
    }
    // Ironing: top surfaces get slow low-flow passes.
    {
        Settings plain = baseSettings();
        SliceResult r0 = Slicer::sliceMesh(box, plain);
        Settings s = baseSettings();
        s.ironingEnabled = 1;
        s.ironingSpeed = 30;
        s.ironingFlow = 10;
        SliceResult r = Slicer::sliceMesh(box, s);
        check(r.ok && hasFeature(r, Feature::Ironing), "ironing adds Ironing moves");
        check(r.stats.byFeature[(int)Feature::Ironing].filamentMm > 0.0, "ironing extrudes a small flow");
        check(r.stats.timeSeconds > r0.stats.timeSeconds, "ironing adds time");
        std::string g = GCodeWriter::writeGcode(r, s, "box.stl");
        check(g.find(";TYPE:Ironing") != std::string::npos, "gcode marks ironing moves");
    }
    // Fuzzy skin: resamples the outer wall with side offsets.
    {
        Settings plain = baseSettings();
        SliceResult r0 = Slicer::sliceMesh(box, plain);
        Settings s = baseSettings();
        s.fuzzySkin = 1;
        s.fuzzySkinThickness = 0.3;
        s.fuzzySkinPointDist = 0.8;
        SliceResult r = Slicer::sliceMesh(box, s);
        check(r.ok && countMoves(r, Feature::PerimeterOuter) > countMoves(r0, Feature::PerimeterOuter),
              "fuzzy skin adds points on the outer wall");
        double plainMax = 0.0, fuzzyMax = 0.0;
        for (const auto& m : r0.moves)
            if (m.feature == Feature::PerimeterOuter) plainMax = std::max(plainMax, std::abs(m.to.x));
        for (const auto& m : r.moves)
            if (m.feature == Feature::PerimeterOuter) fuzzyMax = std::max(fuzzyMax, std::abs(m.to.x));
        check(fuzzyMax > plainMax + 0.05, "fuzzy skin moves the outer wall in and out");
    }
    // Scarf joint: tapered extrusion at the outer wall seam lowers the wall filament.
    {
        Settings plain = baseSettings();
        SliceResult r0 = Slicer::sliceMesh(box, plain);
        Settings s = baseSettings();
        s.scarfJoint = 1;
        s.scarfJointLength = 8.0;
        SliceResult r = Slicer::sliceMesh(box, s);
        double f0 = r0.stats.byFeature[(int)Feature::PerimeterOuter].filamentMm;
        double f1 = r.stats.byFeature[(int)Feature::PerimeterOuter].filamentMm;
        check(r.ok && f1 < f0 && f1 > f0 * 0.6, "scarf joint tapers the outer wall flow at the seam");
    }
    // Gap fill: small slivers left by solid infill are filled with extra lines.
    {
        Settings s = baseSettings();
        s.gapFill = 1;
        SliceResult r = Slicer::sliceMesh(box, s);
        check(r.ok && hasFeature(r, Feature::GapFill), "gap fill adds GapFill moves");
        check(r.stats.byFeature[(int)Feature::GapFill].filamentMm > 0.0, "gap fill extrudes filament");
        std::string g = GCodeWriter::writeGcode(r, s, "box.stl");
        check(g.find(";TYPE:GapFill") != std::string::npos, "gcode marks gap fill moves");
    }
    // Variable-width walls: a thin wall gets one thin loop with a measured width.
    {
        Mesh thin = makeBox(30, 1.2, 4);
        Settings s;
        s.layerHeight = 0.2;
        s.firstLayerHeight = 0.2;
        s.perimeters = 2;
        s.skirtLoops = 0;
        SliceResult r0 = Slicer::sliceMesh(thin, s);
        check(r0.ok && !hasFeature(r0, Feature::PerimeterInner), "thin wall: fixed perimeters leave no inner loop");
        s.variableWidthWalls = 1;
        SliceResult r = Slicer::sliceMesh(thin, s);
        check(r.ok && hasFeature(r, Feature::PerimeterInner), "variable-width walls add a thin-wall loop");
        check(r.stats.byFeature[(int)Feature::PerimeterInner].filamentMm > 0.0, "thin-wall loop extrudes filament");
    }
}

static void testModifiersAndPainting() {
    // Settings modifier: a volume with infillDensity = 100 makes its half of the part solid.
    {
        Mesh box = makeBox(30, 30, 6);
        Settings s;
        s.layerHeight = 0.2;
        s.firstLayerHeight = 0.2;
        s.perimeters = 1;
        s.infillDensity = 15;
        s.solidTopLayers = 1;
        s.solidBottomLayers = 1;
        SliceResult baseR = Slicer::sliceMesh(box, s);
        ModifierVolume mv;
        mv.kind = ModifierKind::Settings;
        mv.mesh = makeBox(14, 30, 6, 8, 0, 0);
        mv.overrides["infillDensity"] = 100.0;
        std::vector<ModifierVolume> mods{mv};
        SliceResult r = Slicer::sliceMesh(box, s, nullptr, nullptr, &mods);
        check(r.ok, "settings modifier slices");
        check(r.stats.filamentMm > baseR.stats.filamentMm + 50.0, "settings modifier makes its region solid");

        // Per-object override plus modifier through the session.
        WorkSession session;
        fs::path tmp = fs::temp_directory_path() / ("ss_mod_" + std::to_string(pid()));
        fs::create_directories(tmp);
        fs::path boxFile = tmp / "box.stl";
        {
            auto data = writeBinaryStl(box);
            std::ofstream out(boxFile, std::ios::binary);
            out.write((const char*)data.data(), (std::streamsize)data.size());
        }
        SceneObject* o = session.loadModel(boxFile.string());
        check(o != nullptr, "modifier test model loads");
        session.activeProcessObj().settings.infillDensity = 15;
        session.activeProcessObj().settings.perimeters = 1;
        session.activeProcessObj().settings.solidTopLayers = 1;
        session.activeProcessObj().settings.solidBottomLayers = 1;
        check(session.sliceAll(), "session slices without modifier");
        double plain = session.result->stats.filamentMm;
        o->modifiers.push_back(mv);
        check(session.sliceAll(), "session slices with a modifier volume");
        check(session.result->stats.filamentMm > plain + 50.0, "session passes modifier volumes to the slicer");

        // Project round trip keeps modifiers and paints.
        SupportPaint sp;
        sp.blocker = true;
        sp.radius = 3.0;
        sp.points.push_back(Vec2(1, 2));
        sp.points.push_back(Vec2(3, 4));
        o->supportPaints.push_back(sp);
        o->seamPaints.push_back(Vec2(5, 6));
        fs::path proj = tmp / "mod.slicerstudio";
        check(session.saveProject(proj.string()), "project with modifier saves");
        WorkSession s2;
        check(s2.openProject(proj.string()), "project with modifier opens");
        check(s2.objects.size() == 1 && s2.objects[0].modifiers.size() == 1 &&
                  s2.objects[0].modifiers[0].overrides.get("infillDensity") == 100.0,
              "modifier volume restored");
        check(s2.objects[0].supportPaints.size() == 1 && s2.objects[0].supportPaints[0].points.size() == 2,
              "support paint strokes restored");
        check(s2.objects[0].seamPaints.size() == 1, "painted seam points restored");
        std::error_code ec;
        fs::remove_all(tmp, ec);
    }
    // Paint-on support enforcer: forces a column where normal supports are suppressed by a large gap.
    {
        Mesh sphere = makeSphere(10.0, 12, 24, 0.0);
        Settings s;
        s.layerHeight = 0.3;
        s.firstLayerHeight = 0.3;
        s.supportEnabled = 1;
        s.supportType = 0;
        s.supportThresholdAngle = 60;
        s.supportXYGap = 15.0;
        s.supportInterfaceLayers = 0;
        SliceResult none = Slicer::sliceMesh(sphere, s);
        check(none.ok && !hasFeature(none, Feature::Support), "large X/Y gap removes all automatic supports");
        PaintRegion enforcer;
        enforcer.blocker = false;
        enforcer.radius = 2.0;
        enforcer.points.push_back(Vec2(5, 0));
        std::vector<PaintRegion> paints{enforcer};
        SliceResult r = Slicer::sliceMesh(sphere, s, nullptr, nullptr, nullptr, &paints);
        check(r.ok && hasFeature(r, Feature::Support), "paint-on support enforcer adds a support column");
        check(r.stats.byFeature[(int)Feature::Support].filamentMm > 0.0, "support enforcer extrudes filament");
    }
    // Manual support paint: adds a support column up to the painted surface height,
    // even when automatic supports are off.
    {
        Mesh table = makeTable();
        Settings s;
        s.layerHeight = 0.3;
        s.firstLayerHeight = 0.3;
        s.supportEnabled = 0;
        s.supportZGap = 0.2;
        s.supportInterfaceLayers = 0;
        PaintRegion manual;
        manual.blocker = false;
        manual.radius = 1.5;
        manual.points.push_back(Vec2(15, 0));
        manual.worldZ.push_back(16.0); // underside of the table slab
        std::vector<PaintRegion> paints{manual};
        SliceResult r = Slicer::sliceMesh(table, s, nullptr, nullptr, nullptr, &paints);
        check(r.ok && hasFeature(r, Feature::Support), "manual support paint adds a column with automatic supports off");
        check(r.stats.byFeature[(int)Feature::Support].filamentMm > 0.0,
              "manual support paint extrudes filament");
        // Painted on the build plate (-1 height): the column ends at the overhang above.
        PaintRegion bed;
        bed.blocker = false;
        bed.radius = 1.5;
        bed.points.push_back(Vec2(15, 0));
        bed.worldZ.push_back(-1.0);
        std::vector<PaintRegion> bedPaints{bed};
        SliceResult rb = Slicer::sliceMesh(table, s, nullptr, nullptr, nullptr, &bedPaints);
        check(rb.ok && hasFeature(rb, Feature::Support),
              "manual support paint on the build plate adds a column under the overhang");
    }
    // Paint-on support blocker: removes the automatic supports under the painted stroke.
    {
        Mesh sphere = makeSphere(10.0, 12, 24, 0.0);
        Settings s;
        s.layerHeight = 0.3;
        s.firstLayerHeight = 0.3;
        s.supportEnabled = 1;
        s.supportType = 0;
        s.supportThresholdAngle = 60;
        s.supportInterfaceLayers = 0;
        SliceResult baseR = Slicer::sliceMesh(sphere, s);
        double baseSupport = baseR.stats.byFeature[(int)Feature::Support].filamentMm;
        check(baseR.ok && baseSupport > 1.0, "sphere has automatic supports");
        PaintRegion blocker;
        blocker.blocker = true;
        blocker.radius = 60.0;
        blocker.points.push_back(Vec2(0, 0));
        std::vector<PaintRegion> paints{blocker};
        SliceResult r = Slicer::sliceMesh(sphere, s, nullptr, nullptr, nullptr, &paints);
        check(r.ok && r.stats.byFeature[(int)Feature::Support].filamentMm < baseSupport * 0.1,
              "paint-on support blocker removes supports");
    }
    // Support enforcer and blocker modifier volumes.
    {
        Mesh sphere = makeSphere(10.0, 12, 24, 0.0);
        Settings s;
        s.layerHeight = 0.3;
        s.firstLayerHeight = 0.3;
        s.supportEnabled = 1;
        s.supportType = 0;
        s.supportThresholdAngle = 60;
        s.supportXYGap = 15.0;
        s.supportInterfaceLayers = 0;
        ModifierVolume en;
        en.kind = ModifierKind::SupportEnforcer;
        en.mesh = makeBox(8, 8, 2, -6, 0, 0);
        std::vector<ModifierVolume> enMods{en};
        SliceResult re = Slicer::sliceMesh(sphere, s, nullptr, nullptr, &enMods);
        check(re.ok && hasFeature(re, Feature::Support), "support enforcer modifier volume adds supports");
        Settings s2b;
        s2b.layerHeight = 0.3;
        s2b.firstLayerHeight = 0.3;
        s2b.supportEnabled = 1;
        s2b.supportType = 0;
        s2b.supportThresholdAngle = 60;
        s2b.supportInterfaceLayers = 0;
        ModifierVolume bl;
        bl.kind = ModifierKind::SupportBlocker;
        bl.mesh = makeBox(60, 60, 30, 0, 0, 0);
        std::vector<ModifierVolume> blMods{bl};
        SliceResult rb = Slicer::sliceMesh(sphere, s2b, nullptr, nullptr, &blMods);
        SliceResult rb0 = Slicer::sliceMesh(sphere, s2b);
        check(rb.ok && rb.stats.byFeature[(int)Feature::Support].filamentMm <
                           rb0.stats.byFeature[(int)Feature::Support].filamentMm * 0.1,
              "support blocker modifier volume removes supports");
    }
}

static void testMeshRepair() {
    Mesh box = makeBox(20, 20, 10);
    // (a) All normals flipped: negative volume becomes positive, mesh stays watertight.
    {
        Mesh flipped;
        flipped.vertices = box.vertices;
        for (const auto& t : box.triangles) flipped.triangles.emplace_back(t.a, t.c, t.b);
        check(MeshOps::signedVolume(flipped) < 0, "flipped box has negative volume");
        RepairReport rep;
        Mesh fixedMesh = MeshRepair::repair(flipped, rep);
        check(MeshOps::isWatertight(fixedMesh) && MeshOps::signedVolume(fixedMesh) > 0, "repair fixes flipped normals");
        check(std::abs(MeshOps::signedVolume(fixedMesh) - 4000.0) < 1e-6, "repaired volume matches the box");
        check(rep.changed() && rep.flippedTriangles > 0, "repair reports flipped triangles");
    }
    // (b) One triangle with reversed winding inside an otherwise good box.
    {
        Mesh mixed = box.clone();
        Triangle t0 = mixed.triangles[0];
        mixed.triangles[0] = Triangle(t0.a, t0.c, t0.b);
        RepairReport rep;
        Mesh fixedMesh = MeshRepair::repair(mixed, rep);
        check(MeshOps::isWatertight(fixedMesh) && std::abs(MeshOps::signedVolume(fixedMesh) - 4000.0) < 1e-6,
              "repair fixes one inconsistent triangle");
        check(rep.flippedTriangles >= 1, "repair reports the inconsistent triangle");
    }
    // (c) A hole (two top triangles missing) is filled and the mesh becomes watertight again.
    {
        Mesh holed;
        holed.vertices = box.vertices;
        for (size_t i = 2; i < box.triangles.size(); ++i) holed.triangles.push_back(box.triangles[i]);
        check(!MeshOps::isWatertight(holed), "box with a missing face is not watertight");
        RepairReport rep;
        Mesh fixedMesh = MeshRepair::repair(holed, rep);
        check(MeshOps::isWatertight(fixedMesh), "repair fills the hole and makes the mesh watertight");
        check(rep.holesFilled == 1 && rep.addedTriangles >= 2, "repair reports the filled hole");
        check(std::abs(MeshOps::signedVolume(fixedMesh) - 4000.0) < 1e-3, "repaired hole keeps the volume");
    }
    // (d) Clean box: report says clean, mesh unchanged.
    {
        RepairReport rep;
        Mesh fixedMesh = MeshRepair::repair(box, rep);
        check(!rep.changed() && fixedMesh.triangles.size() == 12, "clean mesh needs no repair");
    }
}

static void testZRangeLayerHeight() {
    Mesh box = makeBox(20, 20, 12);
    Settings s;
    s.layerHeight = 0.2;
    s.firstLayerHeight = 0.2;
    std::vector<LayerInfo> baseLayers = Slicer::computeLayers(box, s);
    ZRangeOverride zr;
    zr.startZ = 2.0;
    zr.endZ = 4.0;
    zr.values["layerHeight"] = 0.3;
    std::vector<ZRangeOverride> ranges{zr};
    std::vector<LayerInfo> layers = Slicer::computeLayers(box, s, &ranges);
    check(layers.size() < baseLayers.size(), "layerHeight in a Z range changes the layer count");
    int thick = 0, wrong = 0;
    for (const auto& l : layers) {
        if (l.z > 2.05 && l.z < 3.95) {
            if (std::abs(l.height - 0.3) < 1e-6) ++thick;
            else ++wrong;
        }
    }
    check(thick >= 6 && wrong == 0, "layer spacing inside the Z range follows the override (0.3 mm)");
    // Outside the band the spacing stays 0.2 mm.
    bool outsideOk = true;
    for (const auto& l : layers)
        if ((l.z > 0.5 && l.z < 1.95) || (l.z > 4.4 && l.z < 11.9))
            if (std::abs(l.height - 0.2) > 1e-6) outsideOk = false;
    check(outsideOk, "layer spacing outside the Z range stays 0.2 mm");
    SliceResult r = Slicer::sliceMesh(box, s, &ranges);
    check(r.ok && r.layers.size() == layers.size(), "slice uses the Z-range layer grid");
    check(hasFeature(r, Feature::Infill), "slice with Z-range layer heights prints infill");
}

static void testArrangeAndPlates() {
    // Arrange: second object must turn 90 degrees to fit next to the first one.
    {
        SceneObject a, b;
        a.name = "a";
        a.mesh = makeBox(100, 40, 5);
        b.name = "b";
        b.mesh = makeBox(35, 30, 5);
        std::vector<SceneObject*> list{&a, &b};
        std::vector<Arranger::Placement> p = Arranger::arrange(list, 150, 50, 5.0);
        check(p.size() == 2, "arrange places both objects");
        bool inBed = true;
        for (const auto& pl : p)
            if (pl.minX < -75.01 || pl.maxX > 75.01 || pl.minY < -25.01 || pl.maxY > 25.01) inBed = false;
        check(inBed, "arranged objects stay inside the bed");
        bool rotated = std::abs(p[1].rotationZ - 90.0) < 1e-6 || std::abs(p[1].rotationZ - 270.0) < 1e-6;
        check(rotated, "arrange rotates the second object 90 degrees to fit");
        bool overlap = !(p[0].maxX <= p[1].minX + 1e-6 || p[1].maxX <= p[0].minX + 1e-6 ||
                         p[0].maxY <= p[1].minY + 1e-6 || p[1].maxY <= p[0].minY + 1e-6);
        check(!overlap, "arranged objects do not overlap");
        double gapX = std::abs(p[1].minX - p[0].maxX);
        check(gapX >= 4.99, "arranged objects keep the gap");
    }
    // Arrange: two 60 x 40 boxes fit on a 130 x 100 bed as a nested pair, without overlap.
    {
        SceneObject a, b;
        a.name = "a";
        a.mesh = makeBox(60, 40, 5);
        b.name = "b";
        b.mesh = makeBox(60, 40, 5);
        std::vector<SceneObject*> list{&a, &b};
        std::vector<Arranger::Placement> p = Arranger::arrange(list, 130, 100, 5.0);
        bool inBed = true;
        for (const auto& pl : p)
            if (pl.minX < -65.01 || pl.maxX > 65.01 || pl.minY < -50.01 || pl.maxY > 50.01) inBed = false;
        bool overlap = !(p[0].maxX <= p[1].minX + 1e-6 || p[1].maxX <= p[0].minX + 1e-6 ||
                         p[0].maxY <= p[1].minY + 1e-6 || p[1].maxY <= p[0].minY + 1e-6);
        check(inBed && !overlap, "arrange nests a second row / rotated object without overlap");
        check(Arranger::describe(p, 130, 100).rfind("2 of 2", 0) == 0, "arrange summary reports placed models");
    }
    // Multi-plate session.
    {
        fs::path tmp = fs::temp_directory_path() / ("ss_plate_" + std::to_string(pid()));
        fs::create_directories(tmp);
        fs::path model = tmp / "box.stl";
        {
            auto data = writeBinaryStl(makeBox(20, 20, 5));
            std::ofstream out(model, std::ios::binary);
            out.write((const char*)data.data(), (std::streamsize)data.size());
        }
        WorkSession session;
        SceneObject* o = session.loadModel(model.string());
        check(o != nullptr && o->plateIndex == 0 && session.plateCount == 1, "model loads on plate 1");
        int plate = session.addPlate();
        check(plate == 1 && session.plateCount == 2, "add plate creates plate 2");
        session.moveObjectToPlate(*o, 1);
        check(!session.sliceAll(), "plate 1 with no models does not slice");
        check(session.lastError.find("Plate 1") != std::string::npos, "empty plate slice reports the plate");
        session.setActivePlate(1);
        check(session.sliceAll() && session.layerCount() > 5, "plate 2 slices its own models");
        fs::path proj = tmp / "plates.slicerstudio";
        check(session.saveProject(proj.string()), "multi-plate project saves");
        WorkSession s2;
        check(s2.openProject(proj.string()), "multi-plate project opens");
        check(s2.plateCount == 2 && s2.activePlate == 1 && s2.objects.size() == 1 && s2.objects[0].plateIndex == 1,
              "plates restored from the project");
        check(s2.removeLastPlate() && s2.plateCount == 1 && s2.objects[0].plateIndex == 0 && s2.activePlate == 0,
              "removing the last plate moves its models back");
        std::error_code ec;
        fs::remove_all(tmp, ec);
    }
}

static void testProfilesAndSnapshots() {
    fs::path tmp = fs::temp_directory_path() / ("ss_prof_" + std::to_string(pid()));
    fs::create_directories(tmp);
    PrinterProfile p;
    p.name = "Test Printer 0.6";
    p.printer = "Duet 3 6HC";
    p.bedX = 300; p.bedY = 200; p.bedZ = 250; p.nozzle = 0.6; p.flavor = 1;
    p.filamentName = "PETG"; p.filamentDiameter = 1.75; p.filamentDensity = 1.27;
    p.nozzleTemp = 240; p.nozzleTempFirstLayer = 245; p.bedTemp = 80; p.bedTempFirstLayer = 85;
    fs::path file = tmp / "p.json";
    check(p.save(file.string()), "printer profile saves");
    PrinterProfile loaded;
    bool loadOk = PrinterProfile::load(file.string(), loaded);
    check(loadOk && loaded.name == p.name && loaded.bedX == 300 && loaded.bedY == 200 && loaded.bedZ == 250 &&
              loaded.nozzle == 0.6,
          "printer profile loads bed and nozzle");
    check(loadOk && loaded.flavor == 1 && loaded.filamentName == "PETG" && loaded.nozzleTemp == 240 &&
              loaded.bedTemp == 80,
          "printer profile loads flavour and filament");
    Settings s;
    loaded.applyTo(s);
    check(s.bedSizeX == 300 && s.bedSizeY == 200 && s.bedSizeZ == 250 && s.nozzleDiameter == 0.6,
          "profile applies to settings (bed and nozzle)");
    check(s.gcodeFlavor == 1 && s.filamentDensity == 1.27 && s.nozzleTemp == 240 && s.bedTempFirstLayer == 85,
          "profile applies to settings (flavour and filament)");
    fs::path storeDir = tmp / "store";
    std::string savedPath;
    check(ProfileStore::save(p, storeDir.string(), savedPath) && fs::exists(savedPath),
          "profile store saves a named profile");
    auto all = ProfileStore::loadAll(storeDir.string());
    check(all.size() == 1 && all[0].name == p.name, "profile store lists saved profiles");
    check(ProfileStore::ensureDefaultProfile((tmp / "profiles").string()), "default profile is written");
    PrinterProfile def = ProfileStore::defaultProfile();
    check(def.bedX == 370 && def.bedY == 250 && def.bedZ == 270 && def.nozzle == 0.4 && def.flavor == 0,
          "default profile matches the Duet 3 6HC printer");

    // Session snapshot (undo/redo base).
    WorkSession session;
    fs::path model = tmp / "box.stl";
    {
        auto data = writeBinaryStl(makeBox(20, 20, 5));
        std::ofstream out(model, std::ios::binary);
        out.write((const char*)data.data(), (std::streamsize)data.size());
    }
    SceneObject* o = session.loadModel(model.string());
    o->position = Vec3(5, 6, 0);
    SessionSnapshot snap = session.snapshot();
    o->position = Vec3(-3, -4, 0);
    session.activeProcessObj().settings.layerHeight = 0.1;
    session.addPlate();
    session.restore(snap);
    check(session.objects.size() == 1 && std::abs(session.objects[0].position.x - 5) < 1e-9 &&
              std::abs(session.objects[0].position.y - 6) < 1e-9,
          "snapshot restore brings object transforms back");
    check(std::abs((double)session.activeProcessObj().settings.layerHeight - 0.2) < 1e-9,
          "snapshot restore brings process settings back");
    check(session.plateCount == 1, "snapshot restore brings the plate count back");
    std::error_code ec;
    fs::remove_all(tmp, ec);
}

static void testWallsAndOverrides() {
    Settings s;
    s.layerHeight = 0.2; s.firstLayerHeight = 0.2; s.perimeters = 3; s.lineWidth = 0.4;
    s.infillDensity = 0; s.skirtLoops = 0; s.brimWidth = 0;
    Mesh thin = makeBox(1.0, 14, 4);
    SliceResult fixed = Slicer::sliceMesh(thin, s);
    s.arachneWalls = 1; s.arachneMinWidth = 0.15; s.arachneMaxWidth = 0.7;
    SliceResult arachne = Slicer::sliceMesh(thin, s);
    check(fixed.ok && arachne.ok, "thin wall slices with fixed and Arachne walls");
    double fixedPerim = fixed.stats.byFeature[(int)Feature::PerimeterOuter].filamentMm +
                        fixed.stats.byFeature[(int)Feature::PerimeterInner].filamentMm;
    double arachnePerim = arachne.stats.byFeature[(int)Feature::PerimeterOuter].filamentMm +
                          arachne.stats.byFeature[(int)Feature::PerimeterInner].filamentMm;
    check(arachnePerim > fixedPerim * 1.05, "Arachne variable-width walls fill more of a thin wall");
    // White-box check: Arachne uses wider and thinner loops than the nominal width.
    SliceResult arachne2 = Slicer::sliceMesh(makeBox(1.4, 14, 4), s);
    check(arachne2.ok, "1.4 mm wall slices with Arachne");
    double minRatio = 1e9;
    for (const auto& m : arachne2.moves) {
        if (m.feature != Feature::PerimeterOuter && m.feature != Feature::PerimeterInner) continue;
        double len = (m.to - m.from).length();
        if (len < 1e-6 || m.extrusion <= 0) continue;
        minRatio = std::min(minRatio, m.extrusion / len);
    }
    double baseRatio = 1e9;
    for (const auto& m : fixed.moves) {
        if (m.feature != Feature::PerimeterOuter && m.feature != Feature::PerimeterInner) continue;
        double len = (m.to - m.from).length();
        if (len < 1e-6 || m.extrusion <= 0) continue;
        baseRatio = std::min(baseRatio, m.extrusion / len);
    }
    double maxRatio = 0;
    for (const auto& m : arachne2.moves) {
        if (m.feature != Feature::PerimeterOuter && m.feature != Feature::PerimeterInner) continue;
        double len = (m.to - m.from).length();
        if (len < 1e-6 || m.extrusion <= 0) continue;
        maxRatio = std::max(maxRatio, m.extrusion / len);
    }
    double minBase = 1e9, maxBase = 0;
    for (const auto& m : fixed.moves) {
        if (m.feature != Feature::PerimeterOuter && m.feature != Feature::PerimeterInner) continue;
        double len = (m.to - m.from).length();
        if (len < 1e-6 || m.extrusion <= 0) continue;
        minBase = std::min(minBase, m.extrusion / len);
        maxBase = std::max(maxBase, m.extrusion / len);
    }
    (void)baseRatio;
    check(maxRatio > maxBase * 1.02 && minRatio < maxBase * 0.98,
          "Arachne walls vary the extrusion width above and below the nominal width");

    // Per-feature overrides.
    Settings base;
    base.layerHeight = 0.2; base.firstLayerHeight = 0.2; base.infillDensity = 40;
    Mesh box = makeBox(24, 24, 6);
    SliceResult plain = Slicer::sliceMesh(box, base);
    Settings flow = base;
    flow.flowInfill = 0.5;
    SliceResult half = Slicer::sliceMesh(box, flow);
    double baseInfill = plain.stats.byFeature[(int)Feature::Infill].filamentMm;
    double halfInfill = half.stats.byFeature[(int)Feature::Infill].filamentMm;
    check(baseInfill > 0 && std::abs(halfInfill - baseInfill * 0.5) < baseInfill * 0.08,
          "per-feature flow override scales sparse infill extrusion");
    Settings wide = base;
    wide.outerWallWidth = 0.8;
    SliceResult wideOuter = Slicer::sliceMesh(box, wide);
    check(wideOuter.stats.byFeature[(int)Feature::PerimeterOuter].filamentMm >
              plain.stats.byFeature[(int)Feature::PerimeterOuter].filamentMm * 1.5,
          "outer wall width override widens the outer wall");
    // Per-layer variable height profile (manual Z contour mode).
    Settings manual;
    manual.layerHeight = 0.2; manual.firstLayerHeight = 0.2;
    manual.zContourEnabled = 1; manual.zContourMode = 1;
    manual.zContourMinHeight = 0.08; manual.zContourMaxHeight = 0.5;
    manual.zContourProfile = {Vec2(0.0, 0.1), Vec2(0.4, 0.5), Vec2(1.6, 0.5), Vec2(2.0, 0.1), Vec2(4.0, 0.1)};
    auto manualLayers = Slicer::computeLayers(makeBox(10, 10, 4), manual);
    double minH = 1e9, maxH = 0;
    for (const auto& l : manualLayers) { minH = std::min(minH, l.height); maxH = std::max(maxH, l.height); }
    check(manualLayers.size() > 5 && minH < 0.16 && maxH > 0.4,
          "manual variable layer-height profile changes layer heights along Z");
}

static void testMultiExtruderAndSettings() {
    Settings s;
    s.layerHeight = 0.2; s.firstLayerHeight = 0.2;
    SliceResult r = Slicer::sliceMesh(makeBox(12, 12, 4), s);
    s.pressureAdvance = 0.04;
    s.inputShapingEnabled = 1; s.inputShapingType = 2; s.inputShapingFreqX = 45; s.inputShapingFreqY = 38;
    std::string duet = GCodeWriter::writeGcode(r, s, "part");
    check(duet.find("M572 D0 S0.040") != std::string::npos, "Duet G-code sets pressure advance (M572)");
    check(duet.find("M593 P\"zvd\" F45.0") != std::string::npos, "Duet G-code sets input shaping (M593)");
    Settings kl = s; kl.gcodeFlavor = 2;
    std::string klipper = GCodeWriter::writeGcode(r, kl, "part");
    check(klipper.find("SET_PRESSURE_ADVANCE ADVANCE=0.040") != std::string::npos,
          "Klipper G-code sets pressure advance");
    check(klipper.find("SET_INPUT_SHAPER SHAPER_TYPE=zvd SHAPER_FREQ_X=45.0 SHAPER_FREQ_Y=38.0") != std::string::npos,
          "Klipper G-code sets input shaping");
    Settings ml = s; ml.gcodeFlavor = 1;
    std::string marlin = GCodeWriter::writeGcode(r, ml, "part");
    check(marlin.find("M900 K0.040") != std::string::npos, "Marlin G-code sets linear advance (M900)");

    WorkSession session;
    session.activeProcessObj().settings.layerHeight = 0.2;
    session.activeProcessObj().settings.firstLayerHeight = 0.2;
    session.activeProcessObj().settings.primeTowerEnabled = 1;
    session.activeProcessObj().settings.extruderCount = 16;
    session.activeProcessObj().settings.extruders.resize(16);
    session.activeProcessObj().settings.extruders[15].nozzleTemp = 250;
    session.activeProcessObj().settings.extruders[15].nozzleTempFirstLayer = 250;
    SceneObject* a = session.addMeshObject(makeBox(12, 12, 4), "A");
    SceneObject* b = session.addMeshObject(makeBox(12, 12, 4, 20, 0, 0), "B");
    a->position = Vec3(-12, 0, 0);
    b->position = Vec3(12, 0, 0);
    b->extruder = 15;
    session.objects[0].materialPaints.clear();
    bool sliced = session.sliceAll();
    check(sliced && session.hasResult(), "multi-tool plate slices");
    bool has0 = false, has15 = false, tower = false;
    for (const auto& m : session.result->moves) {
        if (m.tool == 0) has0 = true;
        if (m.tool == 15) has15 = true;
        if (m.feature == Feature::PrimeTower) tower = true;
    }
    check(has0 && has15, "moves keep tool 0 and tool 15 for 16-tool support");
    check(tower, "prime tower moves are generated for multi-tool prints");
    std::string g = session.buildGcode();
    check(g.find("T15 ; select tool 15") != std::string::npos, "G-code selects tool T15");
    check(g.find("G10 P15 R250 S250") != std::string::npos, "Duet G-code heats tool 15 with G10 P15");
    check(g.find(";TYPE:PrimeTower") != std::string::npos, "G-code includes the prime tower type");

    // Multi-material painting overrides the tool inside a painted stroke.
    WorkSession paint;
    paint.activeProcessObj().settings.layerHeight = 0.2;
    paint.activeProcessObj().settings.firstLayerHeight = 0.2;
    paint.activeProcessObj().settings.infillDensity = 20;
    paint.activeProcessObj().settings.extruderCount = 2;
    SceneObject* o = paint.addMeshObject(makeBox(24, 24, 4), "Painted");
    MaterialPaint mp;
    mp.tool = 1;
    mp.radius = 10.0;
    mp.points.emplace_back(0.0, 0.0);
    o->materialPaints.push_back(mp);
    bool ps = paint.sliceAll();
    check(ps && paint.hasResult(), "painted multi-material model slices");
    bool tool1 = false, tool0 = false;
    if (paint.result) {
        for (const auto& m : paint.result->moves) {
            if (m.tool == 1) tool1 = true;
            if (m.tool == 0) tool0 = true;
        }
    }
    check(tool1 && tool0, "multi-material paint puts tool 1 moves inside the painted stroke");
    std::string pg = paint.buildGcode();
    check(pg.find("T1 ; select tool 1") != std::string::npos, "multi-material paint adds a T1 tool change");

    // Project round trip keeps extruders, per-object extruder and material paint.
    fs::path tmp = fs::temp_directory_path() / ("ss_new_" + std::to_string(pid()));
    fs::create_directories(tmp);
    paint.objects[0].extruder = 1;
    std::string proj = (tmp / "new.slicerstudio").string();
    bool saved = paint.saveProject(proj);
    WorkSession loaded;
    bool opened = saved && loaded.openProject(proj);
    check(opened && loaded.objects.size() == 1 && loaded.objects[0].extruder == 1 &&
              loaded.objects[0].materialPaints.size() == 1 && loaded.objects[0].materialPaints[0].tool == 1,
          "project keeps per-object extruder and material paint");
    check(opened && loaded.activeProcessObj().settings.extruders.size() == 16,
          "project keeps 16 extruders");
    std::error_code ec;
    fs::remove_all(tmp, ec);
}

static void testCalibrationAndEmboss() {
    Settings s;
    auto types = Calibration::types();
    check(types.size() == 6, "six calibration generators are listed");
    for (const auto& t : types) {
        std::string g = Calibration::generate(t, s);
        check(!g.empty() && g.find("; calibration: " + t) != std::string::npos,
              "calibration generator writes a header: " + t);
        check(g.find("G28") != std::string::npos && g.find("M84") != std::string::npos,
              "calibration G-code has start and end: " + t);
        check(g.find("G1 X") != std::string::npos, "calibration G-code has test moves: " + t);
    }
    check(Calibration::generate("nope", s).empty(), "unknown calibration type returns empty G-code");
    fs::path tmp = fs::temp_directory_path() / ("ss_cal_" + std::to_string(pid()));
    fs::create_directories(tmp);
    fs::path calFile = tmp / "temp.gcode";
    check(Calibration::save("temperature", s, calFile.string()) && fs::exists(calFile),
          "calibration G-code saves to a file");
    std::error_code ec;
    fs::remove_all(tmp, ec);

    Mesh text = TextEmboss::create("A1", 10, 2, 0.8);
    Aabb tb = text.bounds();
    check(!text.empty() && text.triangleCount() > 50, "embossed text creates a triangle mesh");
    check(tb.valid() && std::abs(tb.min.z) < 1e-6 && std::abs(tb.max.z - 2.0) < 1e-6,
          "embossed text has the requested depth from z=0");
    check(!TextEmboss::create("  ", 10, 2, 0.8).empty() == false, "blank text returns an empty mesh");
}

static void testMeshToolsAndExport() {
    Mesh box = makeBox(20, 10, 5);
    Mesh top = MeshOps::placeOnFace(box, 2); // top face down
    Aabb b1 = top.bounds();
    check(b1.valid() && std::abs(b1.min.z) < 1e-6 && std::abs(b1.size().x - 20) < 1e-6 &&
              std::abs(b1.size().y - 10) < 1e-6 && std::abs(b1.size().z - 5) < 1e-6,
          "place on face keeps a box flat on the bed");
    Mesh side = MeshOps::placeOnFace(box, 4); // front face (-Y) down
    Aabb b2 = side.bounds();
    check(b2.valid() && std::abs(b2.min.z) < 1e-6 && std::abs(b2.size().z - 10) < 1e-6,
          "place on face turns a side face down and rests it on the bed");

    Mesh sphere = makeSphere(15, 12, 24, 0);
    int before = sphere.triangleCount();
    Mesh reduced = MeshOps::reduce(sphere, 0.5);
    check(!reduced.empty() && reduced.triangleCount() < (int)(before * 0.7) && reduced.triangleCount() > 10,
          "mesh reduction cuts the triangle count");
    Settings rs;
    rs.layerHeight = 0.3; rs.firstLayerHeight = 0.3;
    SliceResult rr = Slicer::sliceMesh(MeshOps::transform(reduced, Mat4::translation(Vec3(0, 0, 15))), rs);
    check(rr.ok && rr.layers.size() > 10, "reduced mesh still slices");

    Mesh pins = MeshOps::dowelPins(box.bounds(), Vec3(0, 0, 2.5), Vec3(0, 0, 1), 4, 6, 12);
    Aabb pb = pins.bounds();
    check(!pins.empty() && pins.triangleCount() > 100 && std::abs(pb.size().z - 12) < 1e-6,
          "dowel connector pins are generated across the cut plane");

    WorkSession session;
    session.activeProcessObj().settings.layerHeight = 0.2;
    session.activeProcessObj().settings.firstLayerHeight = 0.2;
    SceneObject* o = session.addMeshObject(makeBox(20, 20, 10), "CutMe");
    check(o != nullptr && session.placeOnFace(*o, 4) && std::abs(session.objects[0].worldBounds().size().z - 20) < 1e-6,
          "session place on face rotates the model");
    session.reduceObject(session.objects[0], 0.9);
    openProjectDummy:;
    SceneObject* c = session.addMeshObject(makeBox(20, 20, 10), "CutPart");
    size_t beforeObjs = session.objects.size();
    bool cutOk = session.cutObject(*c, Vec3(0, 0, 5), Vec3(1, 0, 1), true, true, true, 5, 10);
    check(cutOk && session.objects.size() == beforeObjs + 2, "free-form cut makes both parts and dowels");
    bool anyDowels = false;
    for (const auto& so : session.objects) {
        if (so.name.find("dowels") != std::string::npos && !so.mesh.empty()) anyDowels = true;
    }
    check(anyDowels, "dowel object exists after the cut");

    // Machine simulation helper.
    Settings sim;
    sim.layerHeight = 0.2; sim.firstLayerHeight = 0.2;
    SliceResult sr = Slicer::sliceMesh(makeBox(12, 12, 4), sim);
    double total = Simulation::totalTime(sr);
    Vec3 start = Simulation::toolheadPosition(sr, 0.0);
    Vec3 mid = Simulation::toolheadPosition(sr, total * 0.5);
    check(sr.ok && total > 0 && mid.z >= 0 && mid.z <= 4.5, "simulation reports the toolhead position along the path");
    (void)start;

    // .gcode.3mf export and archive check.
    fs::path tmp = fs::temp_directory_path() / ("ss_3mf_" + std::to_string(pid()));
    fs::create_directories(tmp);
    WorkSession exportS;
    exportS.activeProcessObj().settings.layerHeight = 0.2;
    exportS.activeProcessObj().settings.firstLayerHeight = 0.2;
    exportS.addMeshObject(makeBox(12, 12, 4), "Cube");
    fs::path gp = tmp / "cube.gcode.3mf";
    bool exp = exportS.sliceAll() && exportS.exportGcode3mf(gp.string());
    check(exp && fs::exists(gp) && fs::file_size(gp) > 100, ".gcode.3mf export writes a file");
    if (exp) {
        mz_zip_archive zip{};
        bool opened = mz_zip_reader_init_file(&zip, gp.string().c_str(), 0) != 0;
        check(opened, ".gcode.3mf opens as a zip archive");
        if (opened) {
            int gi = mz_zip_reader_locate_file(&zip, "Metadata/plate_1.gcode", nullptr, 0);
            check(gi >= 0, ".gcode.3mf contains Metadata/plate_1.gcode");
            if (gi >= 0) {
                size_t sz = 0;
                void* d = mz_zip_reader_extract_to_heap(&zip, (mz_uint)gi, &sz, 0);
                std::string content = d ? std::string((const char*)d, sz) : std::string();
                if (d) mz_free(d);
                check(content.find("; generated by SlicerStudio") != std::string::npos &&
                          content.find("G1 X") != std::string::npos,
                      ".gcode.3mf gcode entry contains the sliced G-code");
            }
            check(mz_zip_reader_locate_file(&zip, "3D/3dmodel.model", nullptr, 0) >= 0,
                  ".gcode.3mf contains a 3D model part");
            mz_zip_reader_end(&zip);
        }
    }
    std::error_code ec;
    fs::remove_all(tmp, ec);
}

static void testSupportTypesAndProfileImport() {
    Settings s;
    s.layerHeight = 0.4; s.firstLayerHeight = 0.4;
    s.supportEnabled = 1; s.supportThresholdAngle = 45;
    Mesh table = makeTable();
    s.supportType = 4;
    SliceResult fan = Slicer::sliceMesh(table, s);
    check(fan.ok && Supports::supportTypeName(s) == "Fan" && hasFeature(fan, Feature::Support),
          "fan support type generates support moves");
    s.supportType = 5;
    SliceResult gusset = Slicer::sliceMesh(table, s);
    check(gusset.ok && Supports::supportTypeName(s) == "Gusset" && hasFeature(gusset, Feature::Support),
          "gusset support type generates support moves");

    fs::path tmp = fs::temp_directory_path() / ("ss_imp_" + std::to_string(pid()));
    fs::create_directories(tmp);
    fs::path ini = tmp / "prusa.ini";
    {
        std::ofstream f(ini);
        f << "[printer_model]\nprinter_model = Prusa MK4\nbed_shape = 0x0,250x0,250x210,0x210\n"
             "max_print_height = 220\nnozzle_diameter = 0.6\nfilament_type = PETG\n"
             "filament_diameter = 1.75\nfilament_density = 1.27\ntemperature = 240\n"
             "first_layer_temperature = 245\nbed_temperature = 85\nfirst_layer_bed_temperature = 90\n"
             "gcode_flavor = marlin2\n";
    }
    PrinterProfile pi;
    std::string fmt;
    bool okIni = PrinterProfile::importExternal(ini.string(), pi, &fmt);
    check(okIni && pi.printer == "Prusa MK4" && pi.bedX == 250 && pi.bedY == 210 && pi.bedZ == 220,
          "PrusaSlicer INI import reads printer name and bed size");
    check(okIni && pi.nozzle == 0.6 && pi.filamentName == "PETG" && pi.nozzleTemp == 240 &&
              pi.nozzleTempFirstLayer == 245 && pi.bedTemp == 85 && pi.bedTempFirstLayer == 90 && pi.flavor == 1,
          "PrusaSlicer INI import reads nozzle, filament, temperatures and flavour");

    fs::path oj = tmp / "bambu.json";
    {
        std::ofstream f(oj);
        f << "{\"printer_settings_id\":\"Bambu X1C\",\"printer_model\":\"Bambu Lab X1 Carbon\","
             "\"printable_area\":[\"0x0\",\"256x256\"],\"printable_height\":\"256\","
             "\"nozzle_diameter\":[\"0.4\"],\"filament_type\":[\"PLA\"],\"filament_diameter\":[\"1.75\"],"
             "\"filament_density\":[\"1.24\"],\"nozzle_temperature\":[\"220\"],"
             "\"nozzle_temperature_initial_layer\":[\"225\"],\"hot_plate_temp\":[\"65\"],"
             "\"hot_plate_temp_initial_layer\":[\"65\"],\"gcode_flavor\":\"marlin\"}\n";
    }
    PrinterProfile pj;
    bool okJson = PrinterProfile::importExternal(oj.string(), pj, &fmt);
    check(okJson && pj.name == "Bambu X1C" && pj.bedX == 256 && pj.bedY == 256 && pj.bedZ == 256,
          "Orca/Bambu JSON import reads printer name and bed size");
    check(okJson && pj.nozzle == 0.4 && pj.filamentName == "PLA" && pj.nozzleTemp == 220 &&
              pj.nozzleTempFirstLayer == 225 && pj.bedTemp == 65 && pj.flavor == 1,
          "Orca/Bambu JSON import reads nozzle, filament, temperatures and flavour");
    std::error_code ec;
    fs::remove_all(tmp, ec);
}

static void testBridgeSlicing() {
    // Two towers joined by a bar: the underside of the bar is a real bridge over air.
    Mesh model = makeBox(10, 10, 10, -15, 0, 0);
    model.append(makeBox(10, 10, 10, 15, 0, 0));
    model.append(makeBox(40, 10, 2, 0, 0, 10));
    Settings s;
    SliceResult r = Slicer::sliceMesh(model, s);
    check(r.ok, "bridge model slices");
    check(hasFeature(r, Feature::Bridge), "bridge moves are generated over air");
    check(hasFeature(r, Feature::PerimeterOuter), "normal outer walls still present on the bridge model");
    int bridgeMoves = 0, bridgeLayer = -1;
    double maxBridgeSpeed = 0.0, bridgeFil = 0.0;
    for (const auto& m : r.moves) {
        if (m.feature != Feature::Bridge) continue;
        ++bridgeMoves;
        maxBridgeSpeed = std::max(maxBridgeSpeed, m.speed);
        bridgeFil += std::max(0.0, m.extrusion);
        if (m.layer > bridgeLayer) bridgeLayer = m.layer;
    }
    check(bridgeMoves >= 10, "bridge layer has bridge fill moves");
    check(bridgeLayer >= 0 && r.layers[(size_t)bridgeLayer].z >= 10.0 && r.layers[(size_t)bridgeLayer].z <= 10.3,
          "bridge moves are on the first layer of the bar (z just above 10 mm)");
    check(maxBridgeSpeed <= (double)s.bridgeSpeed + 1e-6, "bridge moves respect the bridge speed");
    check(bridgeFil > 5.0, "bridges extrude filament");

    // The bridge speed setting controls the bridge moves, not the normal outer walls.
    {
        Settings b = s;
        b.bridgeSpeed = 8.0;
        SliceResult rb = Slicer::sliceMesh(model, b);
        bool sawBridgeAt8 = false, sawOuterNot8 = false;
        for (const auto& m : rb.moves) {
            if (m.feature == Feature::Bridge && std::abs(m.speed - 8.0) < 1e-6) sawBridgeAt8 = true;
            if (m.feature == Feature::PerimeterOuter && std::abs(m.speed - 8.0) > 1e-6) sawOuterNot8 = true;
        }
        check(sawBridgeAt8, "bridge speed setting is used by bridge moves");
        check(sawOuterNot8, "bridge speed does not change the normal outer wall speed");
    }

    // Bridge flow scales the filament of the bridge moves only.
    {
        Settings f = s;
        f.flowBridge = 0.5;
        SliceResult rf = Slicer::sliceMesh(model, f);
        double halfFil = 0.0;
        for (const auto& m : rf.moves)
            if (m.feature == Feature::Bridge) halfFil += std::max(0.0, m.extrusion);
        check(bridgeFil > 1e-6 && std::abs(halfFil / bridgeFil - 0.5) < 0.05, "bridge flow scales bridge filament");
    }

    // G-code carries the Bridge type marker.
    std::string g = GCodeWriter::writeGcode(r, s, "bridge.stl");
    check(g.find(";TYPE:Bridge") != std::string::npos, "gcode has a Bridge type marker");
}

static void setEnvVar(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

static void testPrusaEngine() {
    check(SettingsTable::find("slicingEngine") != nullptr, "slicingEngine setting exists");
    check(std::abs(Settings().get("slicingEngine")) < 1e-9, "slicingEngine defaults to Built-in (0)");
    check(SettingsTable::overrideKeys().size() == 65, "slicingEngine is not a Z-range override key");

    Settings s;
    s.layerHeight = 0.3; s.firstLayerHeight = 0.35; s.infillDensity = 15; s.infillPattern = 4;
    s.supportEnabled = 1; s.nozzleTempFirstLayer = 215; s.bedTempFirstLayer = 65;
    s.bridgeSpeed = 22; s.gcodeFlavor = 1; s.perimeters = 3;
    const std::string ini = PrusaEngine::buildConfigIni(s);
    auto has = [&ini](const std::string& kv) { return ini.find(kv) != std::string::npos; };
    check(has("layer_height = 0.3\n"), "PrusaSlicer INI maps layer height");
    check(has("first_layer_height = 0.35\n"), "PrusaSlicer INI maps first layer height");
    check(has("fill_density = 15%\n"), "PrusaSlicer INI maps infill density");
    check(has("fill_pattern = gyroid\n"), "PrusaSlicer INI maps infill pattern");
    check(has("support_material = 1\n"), "PrusaSlicer INI maps supports");
    check(has("bridge_speed = 22\n"), "PrusaSlicer INI maps bridge speed");
    check(has("first_layer_temperature = 215\n") && has("first_layer_bed_temperature = 65\n"),
          "PrusaSlicer INI maps first layer temperatures");
    check(has("gcode_flavor = marlin2\n"), "PrusaSlicer INI maps the G-code flavour");
    check(has("perimeters = 3\n"), "PrusaSlicer INI maps perimeters");
    check(has("bed_shape = 0x0,370x0,370x250,0x250\n") && has("max_print_height = 270\n"),
          "PrusaSlicer INI maps the bed size");
    {
        Settings ff;
        ff.lineWidth = 0.4;
        ff.firstLayerFlow = 1.25;
        const std::string inif = PrusaEngine::buildConfigIni(ff);
        check(inif.find("first_layer_extrusion_width = 0.5\n") != std::string::npos,
              "PrusaSlicer INI maps first layer flow to first layer extrusion width");
        check(inif.find("extrusion_width = 0.4\n") != std::string::npos,
              "first layer flow does not change normal extrusion width");
    }

    const std::string g =
        "; generated by PrusaSlicer 2.9.8\n"
        "G21\nG90\nM83\n"
        "G1 Z0.2 F600\n"
        "G1 X10 Y20 F9000\n"
        ";LAYER_CHANGE\n;Z:0.35\n;HEIGHT:0.35\nG1 Z0.35 F600\n;TYPE:Skirt/Brim\n"
        "G1 X10 Y20 E0.5 F1200\n"
        "G1 X20 Y20 E0.5 F1200\n"
        ";TYPE:External perimeter\n"
        "G1 X20 Y30 E0.5 F1500\n"
        "G1 E-0.8 F2100\n"
        ";LAYER_CHANGE\n;Z:0.7\n;HEIGHT:0.35\nG1 Z0.7 F600\n;TYPE:Bridge infill\n"
        "G1 X30 Y40 E1.0 F600\n"
        ";TYPE:Support material\nG1 X40 Y50 E1.0 F900\n"
        ";TYPE:Support material interface\nG1 X50 Y60 E0.5 F900\n"
        ";TYPE:Internal infill\nG1 X60 Y70 E0.5 F1800\n"
        ";TYPE:Solid infill\nG1 X70 Y80 E0.5 F1500\n"
        ";TYPE:Gap fill\nG1 X80 Y90 E0.2 F900\n"
        ";TYPE:Ironing\nG1 X90 Y100 E0.05 F600\n";
    SliceResult parsed;
    check(PrusaEngine::parseGcode(g, s, parsed), "PrusaSlicer G-code parses");
    check(parsed.layers.size() == 2, "parser finds two layers");
    check(parsed.layers.size() == 2 && std::abs(parsed.layers[0].z - 0.35) < 1e-9 &&
              std::abs(parsed.layers[1].z - 0.7) < 1e-9 && std::abs(parsed.layers[1].height - 0.35) < 1e-9,
          "parser reads layer Z and height");
    check(hasFeature(parsed, Feature::Skirt) && hasFeature(parsed, Feature::PerimeterOuter) &&
              hasFeature(parsed, Feature::Bridge) && hasFeature(parsed, Feature::Support) &&
              hasFeature(parsed, Feature::SupportInterface) && hasFeature(parsed, Feature::Infill) &&
              hasFeature(parsed, Feature::SolidInfill) && hasFeature(parsed, Feature::GapFill) &&
              hasFeature(parsed, Feature::Ironing),
          "parser maps PrusaSlicer ;TYPE comments to features");
    bool sawSkirt = false, sawRetract = false;
    for (const auto& m : parsed.moves) {
        if (m.feature == Feature::Skirt && m.extrusion > 0.4) {
            sawSkirt = true;
            check(std::abs(m.to.x - (20.0 - 185.0)) < 1e-6 && std::abs(m.to.y - (20.0 - 125.0)) < 1e-6,
                  "parser moves G-code XY from the bed corner to the bed centre");
            check(std::abs(m.speed - 20.0) < 1e-6, "parser converts F mm/min to mm/s");
            check(m.layer == 0, "parser assigns the move to layer 0");
        }
        if (m.extrusion < -0.5 && m.feature == Feature::Travel) sawRetract = true;
    }
    check(sawSkirt, "parser reads extruding moves");
    check(sawRetract, "parser reads retraction moves as travel");
    check(parsed.stats.timeSeconds > 0.0 && parsed.stats.filamentMm > 1.0, "parser computes time and filament");

    // Fake console tool: copies a fixture G-code to the -o output path.
    fs::path tmp = fs::temp_directory_path() / ("ss_prusa_" + std::to_string(pid()));
    fs::create_directories(tmp);
    {
        std::ofstream f(tmp / "fixture.gcode", std::ios::binary);
        f << g;
    }
#ifdef _WIN32
    fs::path fake = tmp / "fake-slicer.cmd";
    {
        std::ofstream f(fake, std::ios::binary);
        f << "@echo off\r\nsetlocal\r\nset \"here=%~dp0\"\r\nset \"out=\"\r\n:loop\r\nif \"%~1\"==\"\" goto done\r\n"
             "if /I \"%~1\"==\"-o\" set \"out=%~2\"\r\nshift\r\ngoto loop\r\n:done\r\n"
             "copy /Y \"%here%fixture.gcode\" \"%out%\" >nul\r\nexit /b 0\r\n";
    }
#else
    fs::path fake = tmp / "fake-slicer.sh";
    {
        std::ofstream f(fake);
        f << "#!/bin/sh\nout=\"\"\nwhile [ $# -gt 0 ]; do\n"
             "  if [ \"$1\" = \"-o\" ]; then out=\"$2\"; shift; fi\n  shift\ndone\n"
             "cp \"$(dirname \"$0\")/fixture.gcode\" \"$out\"\n";
    }
    fs::permissions(fake, fs::perms::owner_all | fs::perms::group_read | fs::perms::others_read, fs::perm_options::add);
#endif
    setEnvVar(PrusaEngine::ENV_VAR, fake.string());
    check(PrusaEngine::available(), "PrusaSlicer engine reports available with the fake console");

    Mesh box = makeBox(10, 10, 5);
    Settings s2;
    s2.slicingEngine = 1;
    SliceResult ran;
    std::string err;
    check(PrusaEngine::sliceMesh(box, s2, ran, &err) && ran.ok, "PrusaSlicer adapter runs the fake console and parses G-code");
    check(ran.gcode.find("; generated by PrusaSlicer") != std::string::npos, "adapter keeps the PrusaSlicer G-code");
    check(hasFeature(ran, Feature::Bridge) && !ran.moves.empty(), "adapter parses the console G-code into moves");

    WorkSession session;
    session.addMeshObject(box, "box");
    session.activeProcessObj().settings.slicingEngine = 1;
    check(session.sliceAll() && session.hasResult(), "WorkSession slices with the PrusaSlicer engine when selected");
    check(session.buildGcode().find("; generated by PrusaSlicer") != std::string::npos,
          "buildGcode returns the PrusaSlicer G-code unchanged");
    session.activeProcessObj().settings.slicingEngine = 0;
    check(session.sliceAll() && session.result && session.result->gcode.empty() &&
              hasFeature(*session.result, Feature::PerimeterOuter),
          "Built-in engine is still used when PrusaSlicer is not selected");

    // Missing tool: clear error and a failed slice.
    setEnvVar(PrusaEngine::ENV_VAR, (tmp / "missing-console.exe").string());
    check(!PrusaEngine::available(), "missing console tool is reported as not available");
    session.activeProcessObj().settings.slicingEngine = 1;
    check(!session.sliceAll() && session.lastError.find("PrusaSlicer engine is not available") != std::string::npos,
          "missing PrusaSlicer tool gives a clear error");
    setEnvVar(PrusaEngine::ENV_VAR, "");
    std::error_code ec;
    fs::remove_all(tmp, ec);
}

static void testConfiguration() {
    namespace fs = std::filesystem;
    fs::path tmp = fs::temp_directory_path() / "slicerstudio_core_config";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    {
        WorkSession s;
        s.activeProcess = 1;
        s.activeProcessObj().name = "Saved Process";
        s.activeProcessObj().settings.infillDensity = 33.0;
        s.activeProcessObj().settings.slicingEngine = 1.0;
        s.activeProcessObj().scripts.start = "M117 config start";
        fs::path cfg = tmp / "config.json";
        check(s.saveConfig(cfg.string()), "session saves a configuration file");
        check(fs::exists(cfg), "configuration file written");

        WorkSession s2;
        check(s2.loadConfig(cfg.string()), "session loads a configuration file");
        check(s2.processes.size() == 3 && s2.activeProcess == 1 && s2.processes[1].name == "Saved Process",
              "configuration restores processes and the active process");
        check(std::abs((double)s2.processes[1].settings.infillDensity - 33.0) < 1e-9 &&
                  std::abs((double)s2.processes[1].settings.slicingEngine - 1.0) < 1e-9,
              "configuration restores process settings");
        check(s2.processes[1].scripts.start == "M117 config start", "configuration restores start G-code");
        check(s2.objects.empty(), "configuration does not add models");

        WorkSession s3;
        fs::path bad = tmp / "bad.json";
        {
            std::ofstream f(bad);
            f << "{ not json";
        }
        check(!s3.loadConfig(bad.string()) && s3.processes.size() == 3,
              "bad configuration file is ignored");
        check(!s3.loadConfig((tmp / "missing.json").string()) && s3.processes.size() == 3,
              "missing configuration file is ignored");

        setEnvVar("SLICERSTUDIO_CONFIG", cfg.string());
        check(ProfileStore::configurationPath() == cfg.string(),
              "configuration path honors SLICERSTUDIO_CONFIG");
        setEnvVar("SLICERSTUDIO_CONFIG", "");
        const std::string def = ProfileStore::configurationPath();
        check(def.find("SlicerStudio") != std::string::npos && def.find("config.json") != std::string::npos,
              "default configuration path is under the SlicerStudio app-data folder");
    }
    fs::remove_all(tmp, ec);
}

int main() {
    std::cout << "SlicerStudio core tests (" << Slicer::VERSION << ")" << std::endl;
    testLoaders();
    testMeshOps();
    testSliceCube();
    testSliceSupports();
    testZContouring();
    testInfillAndOverrides();
    testBrimAndFirstLayer();
    testWorkSession();
    testSeamAndQuality();
    testModifiersAndPainting();
    testMeshRepair();
    testZRangeLayerHeight();
    testArrangeAndPlates();
    testProfilesAndSnapshots();
    testWallsAndOverrides();
    testMultiExtruderAndSettings();
    testCalibrationAndEmboss();
    testMeshToolsAndExport();
    testSupportTypesAndProfileImport();
    testBridgeSlicing();
    testConfiguration();
    testPrusaEngine();
    std::cout << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures == 0 ? 0 : 1;
}
