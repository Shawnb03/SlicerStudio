// SlicerStudio - geometry primitives
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;

namespace SlicerStudio.Core;

public static class SsMath
{
    public const double Pi = Math.PI;

    public static double Clamp(double v, double lo, double hi) => v < lo ? lo : (v > hi ? hi : v);
}

public struct Vec2
{
    public double X;
    public double Y;

    public Vec2(double x, double y) { X = x; Y = y; }

    public static Vec2 operator +(Vec2 a, Vec2 b) => new(a.X + b.X, a.Y + b.Y);
    public static Vec2 operator -(Vec2 a, Vec2 b) => new(a.X - b.X, a.Y - b.Y);
    public static Vec2 operator *(Vec2 a, double s) => new(a.X * s, a.Y * s);
    public static Vec2 operator *(double s, Vec2 a) => new(a.X * s, a.Y * s);
    public static Vec2 operator /(Vec2 a, double s) => new(a.X / s, a.Y / s);

    public double Dot(Vec2 o) => X * o.X + Y * o.Y;
    public double Cross(Vec2 o) => X * o.Y - Y * o.X;
    public double Length => Math.Sqrt(X * X + Y * Y);
    public double LengthSq => X * X + Y * Y;

    public Vec2 Normalized()
    {
        double l = Length;
        return l > 1e-12 ? new Vec2(X / l, Y / l) : new Vec2(0, 0);
    }

    public Vec2 Perp() => new(-Y, X);
}

public struct Vec3
{
    public double X;
    public double Y;
    public double Z;

    public Vec3(double x, double y, double z) { X = x; Y = y; Z = z; }

    public static Vec3 operator +(Vec3 a, Vec3 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
    public static Vec3 operator -(Vec3 a, Vec3 b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
    public static Vec3 operator -(Vec3 a) => new(-a.X, -a.Y, -a.Z);
    public static Vec3 operator *(Vec3 a, double s) => new(a.X * s, a.Y * s, a.Z * s);
    public static Vec3 operator *(double s, Vec3 a) => new(a.X * s, a.Y * s, a.Z * s);
    public static Vec3 operator /(Vec3 a, double s) => new(a.X / s, a.Y / s, a.Z / s);

    public double Dot(Vec3 o) => X * o.X + Y * o.Y + Z * o.Z;
    public Vec3 Cross(Vec3 o) => new(Y * o.Z - Z * o.Y, Z * o.X - X * o.Z, X * o.Y - Y * o.X);
    public double Length => Math.Sqrt(X * X + Y * Y + Z * Z);
    public double LengthSq => X * X + Y * Y + Z * Z;

    public Vec3 Normalized()
    {
        double l = Length;
        return l > 1e-12 ? new Vec3(X / l, Y / l, Z / l) : new Vec3(0, 0, 0);
    }

    public double this[int i]
    {
        get => i == 0 ? X : (i == 1 ? Y : Z);
        set { if (i == 0) X = value; else if (i == 1) Y = value; else Z = value; }
    }
}

public struct Aabb
{
    public Vec3 Min;
    public Vec3 Max;

    public static Aabb Empty => new() { Min = new Vec3(1e300, 1e300, 1e300), Max = new Vec3(-1e300, -1e300, -1e300) };

    public bool Valid => Min.X <= Max.X;

    public void Expand(Vec3 p)
    {
        Min.X = Math.Min(Min.X, p.X); Min.Y = Math.Min(Min.Y, p.Y); Min.Z = Math.Min(Min.Z, p.Z);
        Max.X = Math.Max(Max.X, p.X); Max.Y = Math.Max(Max.Y, p.Y); Max.Z = Math.Max(Max.Z, p.Z);
    }

    public void Expand(Aabb b)
    {
        if (b.Valid) { Expand(b.Min); Expand(b.Max); }
    }

    public Vec3 Size => Valid ? Max - Min : new Vec3(0, 0, 0);
    public Vec3 Center => Valid ? (Min + Max) * 0.5 : new Vec3(0, 0, 0);
}

/// <summary>4x4 affine matrix, column-vector convention: p' = M * p.</summary>
public sealed class Mat4
{
    public readonly double[,] M = new double[4, 4];

    public Mat4()
    {
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) M[r, c] = r == c ? 1.0 : 0.0;
    }

    public static Mat4 Identity() => new();

    public static Mat4 Translation(Vec3 t)
    {
        var r = new Mat4();
        r.M[0, 3] = t.X; r.M[1, 3] = t.Y; r.M[2, 3] = t.Z;
        return r;
    }

    public static Mat4 Scaling(Vec3 s)
    {
        var r = new Mat4();
        r.M[0, 0] = s.X; r.M[1, 1] = s.Y; r.M[2, 2] = s.Z;
        return r;
    }

    public static Mat4 RotationAxis(Vec3 axis, double degrees)
    {
        Vec3 a = axis.Normalized();
        double rad = degrees * SsMath.Pi / 180.0;
        double c = Math.Cos(rad), s = Math.Sin(rad), t = 1.0 - c;
        var r = new Mat4();
        r.M[0, 0] = t * a.X * a.X + c;       r.M[0, 1] = t * a.X * a.Y - s * a.Z; r.M[0, 2] = t * a.X * a.Z + s * a.Y;
        r.M[1, 0] = t * a.X * a.Y + s * a.Z; r.M[1, 1] = t * a.Y * a.Y + c;       r.M[1, 2] = t * a.Y * a.Z - s * a.X;
        r.M[2, 0] = t * a.X * a.Z - s * a.Y; r.M[2, 1] = t * a.Y * a.Z + s * a.X; r.M[2, 2] = t * a.Z * a.Z + c;
        return r;
    }

    public static Mat4 Mirror(int axis)
    {
        var r = new Mat4();
        if (axis >= 0 && axis <= 2) r.M[axis, axis] = -1.0;
        return r;
    }

    /// <summary>Euler angles in degrees, applied as rotate X, then Y, then Z.</summary>
    public static Mat4 RotationEuler(Vec3 deg)
    {
        return RotationAxis(new Vec3(0, 0, 1), deg.Z) * RotationAxis(new Vec3(0, 1, 0), deg.Y) * RotationAxis(new Vec3(1, 0, 0), deg.X);
    }

    public static Mat4 operator *(Mat4 a, Mat4 b)
    {
        var r = new Mat4();
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
            {
                double s = 0;
                for (int k = 0; k < 4; ++k) s += a.M[i, k] * b.M[k, j];
                r.M[i, j] = s;
            }
        return r;
    }

    public Vec3 Apply(Vec3 p) => new(
        M[0, 0] * p.X + M[0, 1] * p.Y + M[0, 2] * p.Z + M[0, 3],
        M[1, 0] * p.X + M[1, 1] * p.Y + M[1, 2] * p.Z + M[1, 3],
        M[2, 0] * p.X + M[2, 1] * p.Y + M[2, 2] * p.Z + M[2, 3]);

    public Vec3 ApplyVector(Vec3 v) => new(
        M[0, 0] * v.X + M[0, 1] * v.Y + M[0, 2] * v.Z,
        M[1, 0] * v.X + M[1, 1] * v.Y + M[1, 2] * v.Z,
        M[2, 0] * v.X + M[2, 1] * v.Y + M[2, 2] * v.Z);

    public double Determinant3() =>
        M[0, 0] * (M[1, 1] * M[2, 2] - M[1, 2] * M[2, 1]) -
        M[0, 1] * (M[1, 0] * M[2, 2] - M[1, 2] * M[2, 0]) +
        M[0, 2] * (M[1, 0] * M[2, 1] - M[1, 1] * M[2, 0]);

    /// <summary>Inverse of an affine matrix (rotation/scale/translation/shear). Returns identity for a singular matrix.</summary>
    public Mat4 InvertAffine()
    {
        double det = Determinant3();
        if (Math.Abs(det) < 1e-18) return new Mat4();
        double a = M[0, 0], b = M[0, 1], c = M[0, 2];
        double d = M[1, 0], e = M[1, 1], f = M[1, 2];
        double g = M[2, 0], h = M[2, 1], i = M[2, 2];
        var r = new Mat4();
        r.M[0, 0] = (e * i - f * h) / det;  r.M[0, 1] = (c * h - b * i) / det;  r.M[0, 2] = (b * f - c * e) / det;
        r.M[1, 0] = (f * g - d * i) / det;  r.M[1, 1] = (a * i - c * g) / det;  r.M[1, 2] = (c * d - a * f) / det;
        r.M[2, 0] = (d * h - e * g) / det;  r.M[2, 1] = (b * g - a * h) / det;  r.M[2, 2] = (a * e - b * d) / det;
        double tx = M[0, 3], ty = M[1, 3], tz = M[2, 3];
        r.M[0, 3] = -(r.M[0, 0] * tx + r.M[0, 1] * ty + r.M[0, 2] * tz);
        r.M[1, 3] = -(r.M[1, 0] * tx + r.M[1, 1] * ty + r.M[1, 2] * tz);
        r.M[2, 3] = -(r.M[2, 0] * tx + r.M[2, 1] * ty + r.M[2, 2] * tz);
        return r;
    }
}
