// SlicerStudio - triangle mesh and mesh operations (bounds, ray cast, slicing, cut with cap)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Geometry.hpp"
#include "Polygons.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ss {

struct Triangle {
    int a = 0, b = 0, c = 0;
    Triangle() = default;
    Triangle(int a_, int b_, int c_) : a(a_), b(b_), c(c_) {}
    int operator[](int i) const { return i == 0 ? a : (i == 1 ? b : c); }
};

struct Mesh {
    std::vector<Vec3> vertices;
    std::vector<Triangle> triangles;

    bool empty() const { return triangles.empty(); }
    int triangleCount() const { return (int)triangles.size(); }
    Aabb bounds() const;
    void append(const Mesh& other);
    void appendTransformed(const Mesh& other, const Mat4& m);
    Mesh clone() const { return *this; }
};

struct Slice2D {
    std::vector<std::pair<Vec2, Vec2>> segments;
    Paths2 loops;
};

namespace MeshOps {
Mesh transform(const Mesh& mesh, const Mat4& m);
bool rayMesh(const Mesh& mesh, Vec3 origin, Vec3 dir, double& t, Vec3& hitPoint, int& hitTriangle);
double signedVolume(const Mesh& mesh);
bool isWatertight(const Mesh& mesh);
Slice2D sliceAtZ(const Mesh& mesh, double z, bool onlyDownwardFaces = false, double minNormalZ = 0.0);
// Cuts the mesh with a plane and keeps the side the normal points to (keepPositive) or the other side.
Mesh cut(const Mesh& mesh, Vec3 planePoint, Vec3 planeNormal, bool keepPositive, bool& capOk);
// Rotates the mesh so the chosen face (triangle index) lies flat on the bed, bounds centred in XY.
Mesh placeOnFace(const Mesh& mesh, int faceIndex);
// Reduces the triangle count by vertex clustering. ratio is 0.05..1.0.
Mesh reduce(const Mesh& mesh, double ratio);
// Generates `count` closed alignment dowel pins along planeNormal across the plane at planePoint.
Mesh dowelPins(const Aabb& bounds, Vec3 planePoint, Vec3 planeNormal, int count, double diameter, double length);
} // namespace MeshOps

// Mesh file loaders (STL, OBJ, 3MF) and binary STL writer.
struct MeshLoadResult {
    bool ok = false;
    std::string error;
    std::string format;
    Mesh mesh;
};

namespace MeshIo {
MeshLoadResult loadMeshFile(const std::string& path);
MeshLoadResult loadStlFromMemory(const std::vector<uint8_t>& data);
MeshLoadResult loadObjFromMemory(const std::string& text);
MeshLoadResult load3mfFromFile(const std::string& path);
MeshLoadResult parse3mfXml(const std::string& xml);
bool writeBinaryStl(const Mesh& mesh, const std::string& path);
std::string toAsciiStl(const Mesh& mesh, const std::string& name);
} // namespace MeshIo

// Mesh repair: weld vertices, fix flipped / inconsistent triangles, fill holes.
struct RepairReport {
    int weldedVertices = 0;
    int removedTriangles = 0;
    int flippedTriangles = 0;
    int holesFilled = 0;
    int addedTriangles = 0;
    bool changed() const { return weldedVertices > 0 || removedTriangles > 0 || flippedTriangles > 0 || holesFilled > 0; }
    std::string summary() const;
};

namespace MeshRepair {
Mesh repair(const Mesh& input, RepairReport& report);
} // namespace MeshRepair

} // namespace ss
