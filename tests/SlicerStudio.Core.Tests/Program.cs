// SlicerStudio core tests: loaders, mesh operations, slicing, supports, Z contouring, G-code, session.
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using SlicerStudio.Core;

namespace SlicerStudio.Core.Tests;

internal static partial class Program
{
    private static int _checks;
    private static int _failures;

    private static void Check(bool cond, string msg)
    {
        ++_checks;
        if (!cond)
        {
            ++_failures;
            Console.WriteLine("FAIL: " + msg);
        }
    }

    // ---------------------------------------------------------------------------------------
    // Test meshes
    // ---------------------------------------------------------------------------------------

    private static Mesh MakeBox(double sx, double sy, double sz, double cx = 0.0, double cy = 0.0, double z0 = 0.0)
    {
        var m = new Mesh();
        double x0 = cx - sx / 2, x1 = cx + sx / 2, y0 = cy - sy / 2, y1 = cy + sy / 2, z1 = z0 + sz;
        m.Vertices.AddRange(new[]
        {
            new Vec3(x0, y0, z0), new Vec3(x1, y0, z0), new Vec3(x1, y1, z0), new Vec3(x0, y1, z0),
            new Vec3(x0, y0, z1), new Vec3(x1, y0, z1), new Vec3(x1, y1, z1), new Vec3(x0, y1, z1),
        });
        int[] t =
        {
            0, 2, 1, 0, 3, 2,  // bottom (z0)
            4, 5, 6, 4, 6, 7,  // top
            0, 1, 5, 0, 5, 4,  // front (y0)
            1, 2, 6, 1, 6, 5,  // right (x1)
            2, 3, 7, 2, 7, 6,  // back (y1)
            3, 0, 4, 3, 4, 7,  // left (x0)
        };
        for (int i = 0; i < t.Length; i += 3) m.Triangles.Add(new Triangle(t[i], t[i + 1], t[i + 2]));
        return m;
    }

    /// <summary>A table: a narrow column with a wide slab on top. The slab's underside is a big overhang.</summary>
    private static Mesh MakeTable()
    {
        Mesh m = MakeBox(12, 12, 16, 0, 0, 0);
        m.Append(MakeBox(40, 40, 4, 0, 0, 16));
        return m;
    }

    /// <summary>A UV sphere with radius r sitting at z = z0.</summary>
    private static Mesh MakeSphere(double r, int rings, int sectors, double z0)
    {
        var m = new Mesh();
        for (int i = 0; i <= rings; ++i)
        {
            double phi = SsMath.Pi * i / rings;
            for (int j = 0; j < sectors; ++j)
            {
                double theta = 2 * SsMath.Pi * j / sectors;
                m.Vertices.Add(new Vec3(r * Math.Sin(phi) * Math.Cos(theta), r * Math.Sin(phi) * Math.Sin(theta), z0 + r - r * Math.Cos(phi)));
            }
        }
        for (int i = 0; i < rings; ++i)
        {
            for (int j = 0; j < sectors; ++j)
            {
                int a = i * sectors + j;
                int b = i * sectors + (j + 1) % sectors;
                int c = (i + 1) * sectors + j;
                int d = (i + 1) * sectors + (j + 1) % sectors;
                if (i > 0) m.Triangles.Add(new Triangle(a, c, b));
                if (i < rings - 1) m.Triangles.Add(new Triangle(b, c, d));
            }
        }
        return m;
    }

    // ---------------------------------------------------------------------------------------
    // Loader tests
    // ---------------------------------------------------------------------------------------

    private static byte[] WriteBinaryStl(Mesh m)
    {
        using var ms = new MemoryStream();
        using var bw = new BinaryWriter(ms);
        bw.Write(new byte[80]);
        bw.Write((uint)m.Triangles.Count);
        foreach (var t in m.Triangles)
        {
            bw.Write(0f); bw.Write(0f); bw.Write(0f);
            for (int k = 0; k < 3; ++k)
            {
                var v = m.Vertices[t[k]];
                bw.Write((float)v.X); bw.Write((float)v.Y); bw.Write((float)v.Z);
            }
            bw.Write((ushort)0);
        }
        bw.Flush();
        return ms.ToArray();
    }

    private static void TestLoaders()
    {
        Mesh box = MakeBox(20, 20, 10);
        // Binary STL
        {
            MeshLoadResult r = MeshIo.LoadStlFromMemory(WriteBinaryStl(box));
            Check(r.Ok, "binary STL loads");
            Check(r.Mesh.Triangles.Count == box.Triangles.Count, "binary STL triangle count");
            Check(r.Format == "stl-binary", "binary STL detected");
            Check(Math.Abs(r.Mesh.Bounds().Max.Z - 10.0) < 1e-4, "binary STL bounds");
        }
        // ASCII STL
        {
            string s = MeshIo.ToAsciiStl(box, "cube");
            MeshLoadResult r = MeshIo.LoadStlFromMemory(Encoding.ASCII.GetBytes(s));
            Check(r.Ok, "ASCII STL loads");
            Check(r.Mesh.Triangles.Count == 12, "ASCII STL triangle count");
            Check(r.Format == "stl-ascii", "ASCII STL detected");
        }
        // OBJ with quads
        {
            string obj =
                "# test cube\n" +
                "v -5 -5 0\nv 5 -5 0\nv 5 5 0\nv -5 5 0\n" +
                "v -5 -5 8\nv 5 -5 8\nv 5 5 8\nv -5 5 8\n" +
                "f 1 4 3 2\nf 5 6 7 8\nf 1 2 6 5\nf 2 3 7 6\nf 3 4 8 7\nf 4 1 5 8\n";
            MeshLoadResult r = MeshIo.LoadObjFromMemory(obj);
            Check(r.Ok, "OBJ loads");
            Check(r.Mesh.Triangles.Count == 12, "OBJ quad triangulation");
            Check(Math.Abs(r.Mesh.Bounds().Max.Z - 8.0) < 1e-4, "OBJ bounds");
        }
        // 3MF (zip with model part)
        {
            string xml =
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" +
                "<model unit=\"millimeter\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">\n" +
                "<resources><object id=\"1\" type=\"model\"><mesh><vertices>\n" +
                "<vertex x=\"-5\" y=\"-5\" z=\"0\"/><vertex x=\"5\" y=\"-5\" z=\"0\"/><vertex x=\"5\" y=\"5\" z=\"0\"/><vertex x=\"-5\" y=\"5\" z=\"0\"/>\n" +
                "<vertex x=\"-5\" y=\"-5\" z=\"6\"/><vertex x=\"5\" y=\"-5\" z=\"6\"/><vertex x=\"5\" y=\"5\" z=\"6\"/><vertex x=\"-5\" y=\"5\" z=\"6\"/>\n" +
                "</vertices><triangles>\n" +
                "<triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/>" +
                "<triangle v1=\"4\" v2=\"5\" v3=\"6\"/><triangle v1=\"4\" v2=\"6\" v3=\"7\"/>" +
                "<triangle v1=\"0\" v2=\"1\" v3=\"5\"/><triangle v1=\"0\" v2=\"5\" v3=\"4\"/>" +
                "<triangle v1=\"1\" v2=\"2\" v3=\"6\"/><triangle v1=\"1\" v2=\"6\" v3=\"5\"/>" +
                "<triangle v1=\"2\" v2=\"3\" v3=\"7\"/><triangle v1=\"2\" v2=\"7\" v3=\"6\"/>" +
                "<triangle v1=\"3\" v2=\"0\" v3=\"4\"/><triangle v1=\"3\" v2=\"4\" v3=\"7\"/>" +
                "</triangles></mesh></object></resources>\n" +
                "<build><item objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 10 0 0\"/></build>\n" +
                "</model>\n";
            string path = Path.Combine(Path.GetTempPath(), "ss_test_cube_" + Environment.ProcessId + ".3mf");
            using (var fs = new FileStream(path, FileMode.Create, FileAccess.Write))
            using (var zip = new ZipArchive(fs, ZipArchiveMode.Create))
            {
                var entry = zip.CreateEntry("3D/3dmodel.model");
                using var w = new StreamWriter(entry.Open(), Encoding.UTF8);
                w.Write(xml);
            }
            MeshLoadResult r = MeshIo.Load3mfFromFile(path);
            Check(r.Ok, "3MF loads");
            Check(r.Mesh.Triangles.Count == 12, "3MF triangle count");
            Aabb b = r.Mesh.Bounds();
            Check(Math.Abs(b.Min.X - 5.0) < 1e-3 && Math.Abs(b.Max.X - 15.0) < 1e-3, "3MF build item transform");
            Check(Math.Abs(b.Max.Z - 6.0) < 1e-3, "3MF bounds z");
            File.Delete(path);
        }
        // Error paths
        {
            MeshLoadResult r = MeshIo.LoadStlFromMemory(new byte[3]);
            Check(!r.Ok && r.Error.Length > 0, "tiny STL is rejected");
            MeshLoadResult r2 = MeshIo.LoadMeshFile("does_not_exist.xyz");
            Check(!r2.Ok && r2.Error.Contains("Unsupported"), "unknown extension is rejected");
        }
    }

    // ---------------------------------------------------------------------------------------
    // Mesh operation tests
    // ---------------------------------------------------------------------------------------

    private static void TestMeshOps()
    {
        Mesh box = MakeBox(20, 20, 10);
        Check(MeshOps.IsWatertight(box), "box is watertight");
        Check(Math.Abs(MeshOps.SignedVolume(box) - 4000.0) < 1e-6, "box volume");

        // Mirror X keeps volume and orientation consistent.
        Mesh mirrored = MeshOps.Transform(box, Mat4.Mirror(0));
        Check(Math.Abs(MeshOps.SignedVolume(mirrored) - 4000.0) < 1e-6, "mirrored box volume");
        Aabb mb = mirrored.Bounds();
        Check(Math.Abs(mb.Min.X + 10.0) < 1e-9 && Math.Abs(mb.Max.X - 10.0) < 1e-9, "mirrored bounds");

        // Rotate 90 degrees about X then translate.
        Mat4 xf = Mat4.Translation(new Vec3(0, 0, 5)) * Mat4.RotationAxis(new Vec3(1, 0, 0), 90);
        Mesh rot = MeshOps.Transform(box, xf);
        Check(Math.Abs(rot.Bounds().Max.Z - 15.0) < 1e-6, "rotated bounds");

        // Ray cast.
        bool h = MeshOps.RayMesh(box, new Vec3(0, 0, 30), new Vec3(0, 0, -1), out _, out Vec3 hit, out _);
        Check(h && Math.Abs(hit.Z - 10.0) < 1e-9, "ray hits box top");

        // Cut at z = 4, keep the top part.
        Mesh top = MeshOps.Cut(box, new Vec3(0, 0, 4), new Vec3(0, 0, 1), true, out bool capOk);
        Check(capOk, "cut cap created");
        Check(MeshOps.IsWatertight(top), "cut result is watertight");
        Check(Math.Abs(MeshOps.SignedVolume(top) - 2400.0) < 1e-3, "cut volume");
        Aabb cb = top.Bounds();
        Check(Math.Abs(cb.Min.Z - 4.0) < 1e-6 && Math.Abs(cb.Max.Z - 10.0) < 1e-6, "cut bounds");
        Mesh bottom = MeshOps.Cut(box, new Vec3(0, 0, 4), new Vec3(0, 0, 1), false, out bool capOk2);
        Check(capOk2 && Math.Abs(MeshOps.SignedVolume(bottom) - 1600.0) < 1e-3, "cut keeps the other side");

        // Slice at z = 5.
        var sl = MeshOps.SliceAtZ(box, 5.0);
        Check(sl.Segments.Count > 0, "slice segments");
        Paths2 loops = Polygons.StitchSegments(sl.Segments);
        Check(loops.Count == 1, "slice loop stitched");
        Check(Math.Abs(Polygons.PathsArea(loops) - 400.0) < 1e-3, "slice area");

        // Polygon offsets.
        var square = new Paths2 { new Path2(new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10), new Vec2(0, 10)) };
        Paths2 grown = Polygons.Offset(square, 1.0);
        Check(Math.Abs(Polygons.PathsArea(grown) - (100.0 + 40.0 + SsMath.Pi)) < 0.2, "offset grow area");
        Paths2 shrunk = Polygons.Offset(square, -1.0);
        Check(Math.Abs(Polygons.PathsArea(shrunk) - 64.0) < 0.05, "offset shrink area");
        Check(Polygons.PointInPaths(square, new Vec2(5, 5)), "point inside square");
        Check(!Polygons.PointInPaths(square, new Vec2(15, 5)), "point outside square");

        // Line clipping against a square with a hole.
        var ring = new Paths2
        {
            new Path2(new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10), new Vec2(0, 10)),
            new Path2(new Vec2(3, 3), new Vec2(3, 7), new Vec2(7, 7), new Vec2(7, 3)),
        };
        Paths2 clipped = Polygons.ClipLine(new Vec2(-5, 5), new Vec2(15, 5), ring);
        Check(clipped.Count == 2 && Math.Abs(Polygons.PathLength(clipped[0], false) - 3.0) < 1e-6 &&
              Math.Abs(Polygons.PathLength(clipped[1], false) - 3.0) < 1e-6, "line clip across a ring gives two spans");
    }

    // ---------------------------------------------------------------------------------------
    // Slicing tests
    // ---------------------------------------------------------------------------------------

    private static bool HasFeature(SliceResult r, Feature f) => r.FeatureOrder.Contains(f);

    private static void TestSliceCube()
    {
        Mesh box = MakeBox(20, 20, 10);
        var s = new Settings();
        SliceResult r = Slicer.SliceMesh(box, s);
        Check(r.Ok, "cube slices");
        Check(r.Layers.Count == 50, "cube layer count (10 mm / 0.2 mm, first layer 0.25)");
        Check(r.Moves.Count > 100, "cube has moves");
        Check(HasFeature(r, Feature.Skirt), "skirt present");
        Check(HasFeature(r, Feature.PerimeterOuter), "outer perimeter present");
        Check(HasFeature(r, Feature.PerimeterInner), "inner perimeter present");
        Check(HasFeature(r, Feature.Infill), "infill present");
        Check(HasFeature(r, Feature.SolidInfill), "solid infill present");
        Check(!HasFeature(r, Feature.Support), "no supports when disabled");
        Check(r.Stats.FilamentMm > 100.0, "filament used");
        Check(r.Stats.TimeSeconds > 10.0, "time estimated");

        string g = GCodeWriter.WriteGcode(r, s, "cube.stl");
        Check(g.Contains(";LAYER:0"), "gcode has layer marker");
        Check(g.Contains(";TYPE:PerimeterOuter"), "gcode has type marker");
        Check(g.Contains("G28"), "gcode homes");
        Check(g.Contains("M83"), "gcode sets relative extrusion");
        Check(g.Contains("M84"), "gcode ends");
        Check(g.Contains(";LAYER:49"), "gcode has last layer");

        // Printer defaults: Duet 3 6HC in SBC mode, 0.4 mm nozzle, 370 x 250 x 270 mm.
        var d = new Settings();
        Check(d.bedSizeX == 370.0 && d.bedSizeY == 250.0 && d.bedSizeZ == 270.0, "default bed matches the printer (370 x 250 x 270)");
        Check(d.nozzleDiameter == 0.4, "default nozzle is 0.4 mm");
        Check(d.gcodeFlavor == 0.0, "default G-code flavour is Duet RRF 3");
        Check(g.Contains("; g-code flavour: Duet RRF 3"), "gcode header names the Duet flavour");
        Check(g.Contains("M106 P0 S1.00"), "Duet fan command uses P0 and S0..1");
        Check(!g.Contains("M106 S255"), "Duet output has no Marlin fan value");

        // All six G-code flavours: header name and fan command form.
        Check(GCodeWriter.FlavorNames.Length == 6, "six G-code flavours are listed");
        foreach (var (idx, name, fan) in new[]
                 {
                     (0, "Duet RRF 3", "M106 P0 S1.00"), (1, "Marlin 2", "M106 S255"), (2, "Klipper", "M106 S255"),
                     (3, "Smoothieware", "M106 S1.00"), (4, "Repetier", "M106 S255"), (5, "OctoPrint", "M106 S255"),
                 })
        {
            s.gcodeFlavor = idx;
            string gf = GCodeWriter.WriteGcode(r, s, "cube.stl");
            Check(gf.Contains("; g-code flavour: " + name), "flavour header: " + name);
            Check(gf.Contains(fan + " ; part cooling fan"), "flavour fan command: " + name);
            Check(gf.Contains("M83") && gf.Contains("G28") && gf.Contains("M84"), "flavour shares the common moves: " + name);
        }
    }

    private static void TestSliceSupports()
    {
        Mesh table = MakeTable();
        // Normal supports
        double normalFil;
        {
            var s = new Settings();
            s.supportEnabled = 1;
            s.supportType = 0;
            s.layerHeight = 0.3;
            s.firstLayerHeight = 0.3;
            SliceResult r = Slicer.SliceMesh(table, s);
            Check(r.Ok, "table slices with normal supports");
            Check(HasFeature(r, Feature.Support), "normal supports generated");
            normalFil = r.Stats.ByFeature[(int)Feature.Support].FilamentMm;
            Check(normalFil > 10.0, "normal supports extrude filament");
        }
        // Tree supports (organic)
        {
            var s = new Settings();
            s.supportEnabled = 1;
            s.supportType = 2;
            s.layerHeight = 0.3;
            s.firstLayerHeight = 0.3;
            SliceResult r = Slicer.SliceMesh(table, s);
            Check(r.Ok, "table slices with tree supports");
            Check(HasFeature(r, Feature.Support), "tree supports generated");
            double treeFil = r.Stats.ByFeature[(int)Feature.Support].FilamentMm;
            Check(treeFil > 5.0, "tree supports extrude filament");
            Check(treeFil < normalFil, "tree supports use less filament than grid supports on the table");
            string g = GCodeWriter.WriteGcode(r, s, "table.stl");
            Check(g.Contains(";TYPE:Support"), "gcode marks support moves");

            // Support interface layers (roof).
            s.supportInterfaceLayers = 2;
            SliceResult ri = Slicer.SliceMesh(table, s);
            Check(ri.Ok && HasFeature(ri, Feature.SupportInterface), "tree supports add interface roof layers");
            Check(ri.Stats.ByFeature[(int)Feature.SupportInterface].FilamentMm > 0.5, "support interface extrudes filament");
            string gi = GCodeWriter.WriteGcode(ri, s, "table.stl");
            Check(gi.Contains(";TYPE:SupportInterface"), "gcode marks support interface moves");

            // Tree slim uses thinner branches.
            Settings slim = s.Clone();
            slim.supportType = 3;
            slim.supportInterfaceLayers = 0;
            SliceResult rs = Slicer.SliceMesh(table, slim);
            Check(rs.Ok && HasFeature(rs, Feature.Support), "tree slim supports generated");
            double slimFil = rs.Stats.ByFeature[(int)Feature.Support].FilamentMm;
            Check(slimFil < treeFil, "tree slim uses less filament than tree organic");
            Check(Supports.SupportTypeName(slim) == "Tree slim", "support type name: Tree slim");
        }
        // Grid vs snug and interface layers on grid supports.
        {
            var g0 = new Settings { supportEnabled = 1, supportType = 0, layerHeight = 0.3, firstLayerHeight = 0.3, supportInterfaceLayers = 0 };
            SliceResult rg = Slicer.SliceMesh(table, g0);
            Check(rg.Ok && HasFeature(rg, Feature.Support) && !HasFeature(rg, Feature.SupportInterface), "grid supports without interface layers");
            g0.supportType = 1;
            SliceResult rsn = Slicer.SliceMesh(table, g0);
            double gridFil = rg.Stats.ByFeature[(int)Feature.Support].FilamentMm;
            double snugFil = rsn.Stats.ByFeature[(int)Feature.Support].FilamentMm;
            Check(rsn.Ok && HasFeature(rsn, Feature.Support), "snug supports generated");
            Check(snugFil > gridFil, "snug supports are solid and use more filament than grid supports");
            g0.supportType = 0;
            g0.supportInterfaceLayers = 2;
            SliceResult rif = Slicer.SliceMesh(table, g0);
            Check(rif.Ok && HasFeature(rif, Feature.SupportInterface), "grid supports add interface roof layers");
        }
        // Disabled supports
        {
            var s = new Settings { layerHeight = 0.3 };
            SliceResult r = Slicer.SliceMesh(table, s);
            Check(r.Ok && !HasFeature(r, Feature.Support), "supports disabled by default");
        }
    }

    private static void TestZContouring()
    {
        Mesh sphere = MakeSphere(15.0, 24, 32, 0.0);
        var s = new Settings();
        s.layerHeight = 0.2;
        s.firstLayerHeight = 0.2;
        s.supportEnabled = 0;
        SliceResult fixedR = Slicer.SliceMesh(sphere, s);
        Check(fixedR.Ok, "sphere slices with fixed layers");

        s.zContourEnabled = 1;
        s.zContourMode = 0;
        s.zContourMinHeight = 0.06;
        s.zContourMaxHeight = 0.3;
        s.zContourDetail = 1.0;
        s.zContourSmooth = 2;
        SliceResult adaptive = Slicer.SliceMesh(sphere, s);
        Check(adaptive.Ok, "sphere slices with Z-axis contouring");
        double minH = 1e9, maxH = 0;
        // The last layer is trimmed to the model top, so it is checked separately.
        for (int i = 0; i + 1 < adaptive.Layers.Count; ++i)
        {
            minH = Math.Min(minH, adaptive.Layers[i].Height);
            maxH = Math.Max(maxH, adaptive.Layers[i].Height);
        }
        Check(adaptive.Layers.Count > fixedR.Layers.Count, "adaptive layers add thin layers on the dome");
        Check(maxH - minH > 0.05, "adaptive layer heights vary");
        Check(maxH <= s.zContourMaxHeight + 1e-6 && minH >= s.zContourMinHeight - 1e-6, "adaptive heights stay in bounds");
        Check(adaptive.Moves.Count > fixedR.Moves.Count, "adaptive slice has more moves");

        // Manual profile mode.
        Settings m = s.Clone();
        m.zContourMode = 1;
        m.ZContourProfile = new List<Vec2> { new(0.0, 0.3), new(10.0, 0.1), new(30.0, 0.3) };
        var layers = Slicer.ComputeLayers(sphere, m);
        Check(layers.Count > 0, "manual contour profile produces layers");
        double firstRegion = layers.Count > 10 ? layers[5].Height : 0.0;
        Check(firstRegion > 0.2, "manual profile uses thick layers at low Z");
        SliceResult manual = Slicer.SliceMesh(sphere, m);
        Check(manual.Ok, "manual Z contour profile slices");
    }

    private static void TestInfillAndOverrides()
    {
        Mesh box = MakeBox(30, 30, 6);
        double gridPatternFil = 0.0, cubicFil = 0.0, adaptiveFil = 0.0, lightningFil = 0.0;
        for (int pattern = 0; pattern < 9; ++pattern)
        {
            var s = new Settings();
            s.infillPattern = pattern;
            s.infillDensity = 25;
            s.perimeters = 1;
            s.firstLayerHeight = 0.2;
            s.solidTopLayers = 1;
            s.solidBottomLayers = 1;
            SliceResult r = Slicer.SliceMesh(box, s);
            Check(r.Ok, "pattern slices (" + pattern + ")");
            Check(HasFeature(r, Feature.Infill), "sparse infill present (" + pattern + ")");
            double infil = r.Stats.ByFeature[(int)Feature.Infill].FilamentMm;
            Check(infil > 1.0, "sparse infill has filament (" + pattern + ")");
            if (pattern == 1) gridPatternFil = infil;
            if (pattern == 5) cubicFil = infil;
            if (pattern == 7) lightningFil = infil;
            if (pattern == 8) adaptiveFil = infil;
        }
        Check(lightningFil < gridPatternFil, "lightning infill uses less filament than grid");
        Check(adaptiveFil > cubicFil, "adaptive cubic uses more filament than cubic near the walls");
        Check(SettingsTable.Find("infillPattern")!.EnumNames!.Length == 9, "nine infill patterns are listed");
        // Z-range override: fully solid in a middle band.
        var s2 = new Settings();
        s2.infillDensity = 10;
        s2.perimeters = 1;
        s2.firstLayerHeight = 0.2;
        s2.solidTopLayers = 1;
        s2.solidBottomLayers = 1;
        SliceResult baseR = Slicer.SliceMesh(box, s2);
        var zr = new ZRangeOverride { StartZ = 2.0, EndZ = 4.0 };
        zr.Values["infillDensity"] = 100.0;
        SliceResult over = Slicer.SliceMesh(box, s2, new List<ZRangeOverride> { zr });
        Check(over.Ok, "Z-range override slices");
        Check(over.Stats.FilamentMm > baseR.Stats.FilamentMm, "Z-range override adds material");

        // Per-object delta helpers.
        Settings mod = s2.Clone();
        mod.layerHeight = 0.1;
        mod.infillDensity = 55;
        SettingsDelta d = SettingsOps.Diff(s2, mod);
        Check(d.Count == 2 && d.Contains("layerHeight") && d.Contains("infillDensity"), "Diff finds changed keys");
        Settings applied = SettingsOps.ApplyDelta(s2, d);
        Check(Math.Abs(applied.layerHeight - 0.1) < 1e-12 && Math.Abs(applied.infillDensity - 55.0) < 1e-12, "ApplyDelta");
        // Settings key lookup.
        mod.Set("supportEnabled", 1.0);
        Check(mod.GetBool("supportEnabled"), "settings set/get by key");
        SettingDef? def = SettingsTable.Find("layerHeight");
        Check(def != null && def.Type == SettingType.Double, "setting definition lookup");
        Check(SettingsTable.Defs.Count >= 50, "settings table has all fields");
        Check(SettingsTable.OverrideKeys.Count == 42, "42 override keys");
    }

    private static void TestBrimAndFirstLayer()
    {
        Mesh box = MakeBox(20, 20, 2);
        var s = new Settings();
        s.brimWidth = 3.0;
        s.skirtLoops = 0;
        s.firstLayerHeight = 0.2;
        SliceResult r = Slicer.SliceMesh(box, s);
        Check(r.Ok, "brim slice");
        Check(HasFeature(r, Feature.Brim), "brim present");
        Check(!HasFeature(r, Feature.Skirt), "skirt disabled");
    }

    private static void TestWorkSession()
    {
        string tmp = Path.Combine(Path.GetTempPath(), "ss_session_" + Environment.ProcessId);
        Directory.CreateDirectory(tmp);
        string model = Path.Combine(tmp, "box.stl");
        File.WriteAllBytes(model, WriteBinaryStl(MakeBox(20, 20, 10)));

        var session = new WorkSession();
        session.ActiveProcessObj.Settings.supportEnabled = 1;
        session.ActiveProcessObj.Settings.supportType = 2;
        session.ActiveProcessObj.Settings.infillDensity = 20;
        SceneObject? obj = session.LoadModel(model);
        Check(obj != null, "session loads a model");
        Check(obj != null && Math.Abs(obj.Position.Z) < 1e-9, "loaded model sits on the bed");

        Check(session.SliceAll(), "session slices");
        Check(session.LayerCount > 5, "session layer count");
        string summary = session.SlicingSummary();
        Check(summary.Contains("layers=") && summary.Contains("moves="), "slicing summary has the stats");
        string g1 = Path.Combine(tmp, "out.gcode");
        Check(session.ExportGcode(g1), "session exports G-code");
        string gcode = File.ReadAllText(g1);
        Check(gcode.Length > 2000 && gcode.Contains(";LAYER:0") && gcode.Contains("G28") && gcode.Contains("M84"), "exported G-code has content and markers");

        // Project round trip.
        obj!.Rotation = new Vec3(0, 0, 15);
        obj.Position = new Vec3(3, -4, 0);
        obj.Overrides["perimeters"] = 1;
        session.ActiveProcessObj.Name = "My Process";
        session.ActiveProcessObj.Settings.layerHeight = 0.16;
        string proj = Path.Combine(tmp, "proj.slicerstudio");
        Check(session.SaveProject(proj), "session saves a project");
        Check(File.Exists(proj), "project file written");

        var s2 = new WorkSession();
        Check(s2.OpenProject(proj), "session opens the project");
        Check(s2.Objects.Count == 1 && Math.Abs(s2.Objects[0].Position.X - 3) < 1e-9, "object position restored");
        Check(s2.Processes.Count == 3 && s2.Processes[s2.ActiveProcess].Name == "My Process", "process restored");
        Check(Math.Abs(s2.ActiveProcessObj.Settings.layerHeight - 0.16) < 1e-9, "process setting restored");
        Check(s2.Objects[0].Overrides.Count == 1 && s2.Objects[0].Overrides.Contains("perimeters"), "per-object override restored");
        Check(s2.SliceAll(), "session slices after reopening the project");
        string g2 = Path.Combine(tmp, "out2.gcode");
        Check(s2.ExportGcode(g2) && new FileInfo(g2).Length > 2000, "second G-code file has content");

        // Mesh asset: object without source file is written next to the project.
        s2.Objects[0].FilePath = "";
        s2.Objects[0].Mesh = MeshOps.Transform(s2.Objects[0].Mesh, Mat4.Mirror(0));
        string proj2 = Path.Combine(tmp, "proj2.slicerstudio");
        Check(s2.SaveProject(proj2), "project with asset saves");
        Check(Directory.Exists(Path.Combine(tmp, "proj2_assets")), "asset folder created");
        var s3 = new WorkSession();
        Check(s3.OpenProject(proj2) && s3.Objects.Count == 1 && s3.Objects[0].Mesh.Triangles.Count == 12, "project with asset reopens");

        try { Directory.Delete(tmp, true); } catch (Exception) { }
    }

    // ---------------------------------------------------------------------------------------
    // Area 1/2 feature tests
    // ---------------------------------------------------------------------------------------

    private static Vec3 FirstOuterStart(SliceResult r, int layer)
    {
        foreach (var m in r.Moves)
            if (m.Layer == layer && m.Feature == Feature.PerimeterOuter && m.Extrusion > 0)
                return m.From;
        return new Vec3(1e9, 1e9, 0);
    }

    private static int CountMoves(SliceResult r, Feature f)
    {
        int n = 0;
        foreach (var m in r.Moves) if (m.Feature == f) ++n;
        return n;
    }
}
