// SlicerStudio - scene objects shared between the GUI panels and the viewport
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;

namespace SlicerStudio.Core;

public struct Rgb
{
    public byte R, G, B;
    public Rgb(byte r, byte g, byte b) { R = r; G = g; B = b; }
}

public enum ModifierKind
{
    /// <summary>Applies its setting overrides to the toolpaths inside its volume.</summary>
    Settings = 0,
    /// <summary>Removes supports inside its volume.</summary>
    SupportBlocker = 1,
    /// <summary>Forces supports inside its volume, from the bed up to the volume top.</summary>
    SupportEnforcer = 2,
}

/// <summary>A modifier mesh that belongs to one model (settings modifier, support blocker or support enforcer).</summary>
public sealed class ModifierVolume
{
    public string Name = "Modifier";
    public ModifierKind Kind = ModifierKind.Settings;
    public Mesh Mesh = new();
    /// <summary>Position relative to the parent object's position, in world millimetres.</summary>
    public Vec3 Position;
    /// <summary>Euler angles in degrees relative to the parent object.</summary>
    public Vec3 Rotation;
    public Vec3 Scale = new(1, 1, 1);
    public SettingsDelta Overrides = new();

    public Mat4 Matrix() => Mat4.Translation(Position) * Mat4.RotationEuler(Rotation) * Mat4.Scaling(Scale);

    public Aabb WorldBounds(Mat4 parentWorld) => MeshOps.Transform(Mesh, parentWorld * Matrix()).Bounds();

    public ModifierVolume Clone() => new()
    {
        Name = Name,
        Kind = Kind,
        Mesh = Mesh.Clone(),
        Position = Position,
        Rotation = Rotation,
        Scale = Scale,
        Overrides = Overrides.Clone(),
    };
}

/// <summary>A painted support stroke: a set of local XY points with a brush radius. Enforcer or blocker.</summary>
public sealed class SupportPaint
{
    public bool Blocker;
    public double Radius = 2.5;
    public List<Vec2> Points = new();
    public SupportPaint Clone() => new() { Blocker = Blocker, Radius = Radius, Points = new List<Vec2>(Points) };
}

/// <summary>A support paint stroke converted to world coordinates for the support generator.</summary>
public sealed class PaintRegion
{
    public bool Blocker;
    public double Radius = 2.5;
    public List<Vec2> Points = new();
}

public sealed class SceneObject
{
    public string Name = "";
    public string FilePath = "";
    /// <summary>Mesh as loaded (local coordinates).</summary>
    public Mesh Mesh = new();
    /// <summary>Position in mm on the bed (bed centre is 0,0).</summary>
    public Vec3 Position;
    /// <summary>Euler angles in degrees, applied X then Y then Z.</summary>
    public Vec3 Rotation;
    /// <summary>1.0 = 100 %.</summary>
    public Vec3 Scale = new(1, 1, 1);
    public bool Visible = true;
    /// <summary>-1 = use the active process.</summary>
    public int ProcessIndex = -1;
    public SettingsDelta Overrides = new();
    public Rgb Color = new(120, 170, 230);
    /// <summary>Plate (build plate) index of a multi-plate project; 0 = first plate.</summary>
    public int PlateIndex;
    /// <summary>Modifier meshes attached to this model.</summary>
    public List<ModifierVolume> Modifiers = new();
    /// <summary>Painted support enforcer / blocker strokes in local XY coordinates.</summary>
    public List<SupportPaint> SupportPaints = new();
    /// <summary>Painted seam points in local XY coordinates. The outer wall seam goes to the nearest point.</summary>
    public List<Vec2> SeamPaints = new();

    public Mat4 Matrix() => Mat4.Translation(Position) * Mat4.RotationEuler(Rotation) * Mat4.Scaling(Scale);

    public Aabb LocalBounds() => Mesh.Bounds();

    public Aabb WorldBounds() => MeshOps.Transform(Mesh, Matrix()).Bounds();

    /// <summary>World-space settings modifier volumes (parent matrix applied).</summary>
    public List<ModifierVolume> WorldModifiers()
    {
        var list = new List<ModifierVolume>();
        Mat4 m = Matrix();
        foreach (var v in Modifiers)
        {
            var c = v.Clone();
            c.Mesh = MeshOps.Transform(v.Mesh, m * v.Matrix());
            c.Position = default;
            c.Rotation = default;
            c.Scale = new Vec3(1, 1, 1);
            list.Add(c);
        }
        return list;
    }

    /// <summary>Painted support strokes converted to world XY.</summary>
    public List<PaintRegion> WorldSupportPaints()
    {
        var list = new List<PaintRegion>();
        if (SupportPaints.Count == 0) return list;
        Mat4 m = Matrix();
        foreach (var sp in SupportPaints)
        {
            if (sp.Points.Count == 0) continue;
            var pr = new PaintRegion { Blocker = sp.Blocker, Radius = sp.Radius };
            foreach (var p in sp.Points)
            {
                Vec3 w = m.Apply(new Vec3(p.X, p.Y, 0));
                pr.Points.Add(new Vec2(w.X, w.Y));
            }
            list.Add(pr);
        }
        return list;
    }

    /// <summary>Painted seam points converted to world XY.</summary>
    public List<Vec2> WorldSeamPaints()
    {
        var list = new List<Vec2>();
        if (SeamPaints.Count == 0) return list;
        Mat4 m = Matrix();
        foreach (var p in SeamPaints)
        {
            Vec3 w = m.Apply(new Vec3(p.X, p.Y, 0));
            list.Add(new Vec2(w.X, w.Y));
        }
        return list;
    }

    /// <summary>Moves the object so its lowest point touches z = 0.</summary>
    public void PlaceOnBed()
    {
        if (Mesh.Empty) return;
        Aabb b = WorldBounds();
        if (!b.Valid) return;
        Position.Z -= b.Min.Z;
    }

    /// <summary>Centres the object's footprint on the bed.</summary>
    public void CenterOnBed()
    {
        if (Mesh.Empty) return;
        Aabb b = WorldBounds();
        if (!b.Valid) return;
        Vec3 c = b.Center;
        Position.X -= c.X;
        Position.Y -= c.Y;
    }

    public SceneObject Clone()
    {
        var o = new SceneObject
        {
            Name = Name,
            FilePath = FilePath,
            Mesh = Mesh.Clone(),
            Position = Position,
            Rotation = Rotation,
            Scale = Scale,
            Visible = Visible,
            ProcessIndex = ProcessIndex,
            Overrides = Overrides.Clone(),
            Color = Color,
            PlateIndex = PlateIndex,
        };
        foreach (var m in Modifiers) o.Modifiers.Add(m.Clone());
        foreach (var sp in SupportPaints) o.SupportPaints.Add(sp.Clone());
        o.SeamPaints = new List<Vec2>(SeamPaints);
        return o;
    }
}
