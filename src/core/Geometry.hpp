// SlicerStudio - geometry primitives
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace ss {

struct Math {
    static constexpr double PI = 3.14159265358979323846;
    static double clamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
};

struct Vec2 {
    double x = 0, y = 0;
    Vec2() = default;
    Vec2(double x_, double y_) : x(x_), y(y_) {}

    double dot(Vec2 o) const { return x * o.x + y * o.y; }
    double cross(Vec2 o) const { return x * o.y - y * o.x; }
    double length() const { return std::sqrt(x * x + y * y); }
    double lengthSq() const { return x * x + y * y; }
    Vec2 normalized() const {
        double l = length();
        return l > 1e-12 ? Vec2(x / l, y / l) : Vec2(0, 0);
    }
    Vec2 perp() const { return Vec2(-y, x); }

    friend Vec2 operator+(Vec2 a, Vec2 b) { return Vec2(a.x + b.x, a.y + b.y); }
    friend Vec2 operator-(Vec2 a, Vec2 b) { return Vec2(a.x - b.x, a.y - b.y); }
    friend Vec2 operator*(Vec2 a, double s) { return Vec2(a.x * s, a.y * s); }
    friend Vec2 operator*(double s, Vec2 a) { return Vec2(a.x * s, a.y * s); }
    friend Vec2 operator/(Vec2 a, double s) { return Vec2(a.x / s, a.y / s); }
};

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}

    double dot(Vec3 o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(Vec3 o) const { return Vec3(y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x); }
    double length() const { return std::sqrt(x * x + y * y + z * z); }
    double lengthSq() const { return x * x + y * y + z * z; }
    Vec3 normalized() const {
        double l = length();
        return l > 1e-12 ? Vec3(x / l, y / l, z / l) : Vec3(0, 0, 0);
    }
    double operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
    double& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }

    friend Vec3 operator+(Vec3 a, Vec3 b) { return Vec3(a.x + b.x, a.y + b.y, a.z + b.z); }
    friend Vec3 operator-(Vec3 a, Vec3 b) { return Vec3(a.x - b.x, a.y - b.y, a.z - b.z); }
    friend Vec3 operator-(Vec3 a) { return Vec3(-a.x, -a.y, -a.z); }
    friend Vec3 operator*(Vec3 a, double s) { return Vec3(a.x * s, a.y * s, a.z * s); }
    friend Vec3 operator*(double s, Vec3 a) { return Vec3(a.x * s, a.y * s, a.z * s); }
    friend Vec3 operator/(Vec3 a, double s) { return Vec3(a.x / s, a.y / s, a.z / s); }
};

struct Aabb {
    Vec3 min, max;

    static Aabb empty() {
        Aabb b;
        b.min = Vec3(1e300, 1e300, 1e300);
        b.max = Vec3(-1e300, -1e300, -1e300);
        return b;
    }
    bool valid() const { return min.x <= max.x; }
    void expand(Vec3 p) {
        min.x = std::min(min.x, p.x); min.y = std::min(min.y, p.y); min.z = std::min(min.z, p.z);
        max.x = std::max(max.x, p.x); max.y = std::max(max.y, p.y); max.z = std::max(max.z, p.z);
    }
    void expand(const Aabb& b) {
        if (b.valid()) { expand(b.min); expand(b.max); }
    }
    Vec3 size() const { return valid() ? max - min : Vec3(0, 0, 0); }
    Vec3 center() const { return valid() ? (min + max) * 0.5 : Vec3(0, 0, 0); }
};

// 4x4 affine matrix, column-vector convention: p' = M * p.
struct Mat4 {
    double m[4][4];

    Mat4() {
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) m[r][c] = r == c ? 1.0 : 0.0;
    }

    static Mat4 translation(Vec3 t) {
        Mat4 r;
        r.m[0][3] = t.x; r.m[1][3] = t.y; r.m[2][3] = t.z;
        return r;
    }
    static Mat4 scaling(Vec3 s) {
        Mat4 r;
        r.m[0][0] = s.x; r.m[1][1] = s.y; r.m[2][2] = s.z;
        return r;
    }
    static Mat4 rotationAxis(Vec3 axis, double degrees) {
        Vec3 a = axis.normalized();
        double rad = degrees * Math::PI / 180.0;
        double c = std::cos(rad), s = std::sin(rad), t = 1.0 - c;
        Mat4 r;
        r.m[0][0] = t * a.x * a.x + c;       r.m[0][1] = t * a.x * a.y - s * a.z; r.m[0][2] = t * a.x * a.z + s * a.y;
        r.m[1][0] = t * a.x * a.y + s * a.z; r.m[1][1] = t * a.y * a.y + c;       r.m[1][2] = t * a.y * a.z - s * a.x;
        r.m[2][0] = t * a.x * a.z - s * a.y; r.m[2][1] = t * a.y * a.z + s * a.x; r.m[2][2] = t * a.z * a.z + c;
        return r;
    }
    static Mat4 mirror(int axis) {
        Mat4 r;
        if (axis >= 0 && axis <= 2) r.m[axis][axis] = -1.0;
        return r;
    }
    // Euler angles in degrees, applied as rotate X, then Y, then Z.
    static Mat4 rotationEuler(Vec3 deg) {
        return rotationAxis(Vec3(0, 0, 1), deg.z) * rotationAxis(Vec3(0, 1, 0), deg.y) * rotationAxis(Vec3(1, 0, 0), deg.x);
    }

    friend Mat4 operator*(const Mat4& a, const Mat4& b) {
        Mat4 r;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                double s = 0;
                for (int k = 0; k < 4; ++k) s += a.m[i][k] * b.m[k][j];
                r.m[i][j] = s;
            }
        return r;
    }

    Vec3 apply(Vec3 p) const {
        return Vec3(
            m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3],
            m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3],
            m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3]);
    }
    Vec3 applyVector(Vec3 v) const {
        return Vec3(
            m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
            m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
            m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z);
    }
    double determinant3() const {
        return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
               m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
               m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    }
    Mat4 invertAffine() const {
        double det = determinant3();
        if (std::abs(det) < 1e-18) return Mat4();
        double a = m[0][0], b = m[0][1], c = m[0][2];
        double d = m[1][0], e = m[1][1], f = m[1][2];
        double g = m[2][0], h = m[2][1], i = m[2][2];
        Mat4 r;
        r.m[0][0] = (e * i - f * h) / det;  r.m[0][1] = (c * h - b * i) / det;  r.m[0][2] = (b * f - c * e) / det;
        r.m[1][0] = (f * g - d * i) / det;  r.m[1][1] = (a * i - c * g) / det;  r.m[1][2] = (c * d - a * f) / det;
        r.m[2][0] = (d * h - e * g) / det;  r.m[2][1] = (b * g - a * h) / det;  r.m[2][2] = (a * e - b * d) / det;
        double tx = m[0][3], ty = m[1][3], tz = m[2][3];
        r.m[0][3] = -(r.m[0][0] * tx + r.m[0][1] * ty + r.m[0][2] * tz);
        r.m[1][3] = -(r.m[1][0] * tx + r.m[1][1] * ty + r.m[1][2] * tz);
        r.m[2][3] = -(r.m[2][0] * tx + r.m[2][1] * ty + r.m[2][2] * tz);
        return r;
    }
};

} // namespace ss
