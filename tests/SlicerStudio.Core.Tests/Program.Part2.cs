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
    private static void TestSeamAndQuality()
    {
        Mesh box = MakeBox(20, 20, 4);
        Func<Settings> baseSettings = () =>
        {
            var s = new Settings();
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
            SliceResult r = Slicer.SliceMesh(box, s);
            Vec3 st = FirstOuterStart(r, 8);
            Check(r.Ok && st.Y < -9.0, "seam Rear starts the outer wall at the rear edge");
        }
        // Seam: aligned keeps the start point in the same XY across layers.
        {
            Settings s = baseSettings();
            s.seamPosition = 1;
            SliceResult r = Slicer.SliceMesh(box, s);
            Vec3 first = FirstOuterStart(r, 5);
            bool same = true;
            for (int l = 6; l <= 12; ++l)
            {
                Vec3 p = FirstOuterStart(r, l);
                if ((new Vec2(p.X, p.Y) - new Vec2(first.X, first.Y)).Length > 0.05) same = false;
            }
            Check(r.Ok && same, "seam Aligned keeps the start point across layers");
        }
        // Seam: random moves the start point between layers.
        {
            Settings s = baseSettings();
            s.seamPosition = 3;
            SliceResult r = Slicer.SliceMesh(box, s);
            double maxDist = 0.0;
            Vec3 first = FirstOuterStart(r, 5);
            for (int l = 6; l <= 18; ++l)
            {
                Vec3 p = FirstOuterStart(r, l);
                maxDist = Math.Max(maxDist, (new Vec2(p.X, p.Y) - new Vec2(first.X, first.Y)).Length);
            }
            Check(r.Ok && maxDist > 1.0, "seam Random moves the start point between layers");
        }
        // Paint-on seam: the outer wall start goes to the painted point.
        {
            Settings s = baseSettings();
            s.seamPosition = 2; // painted points override the mode
            var paints = new List<Vec2> { new(9.9, 0.0) };
            SliceResult r = Slicer.SliceMesh(box, s, null, null, null, null, paints);
            Vec3 st = FirstOuterStart(r, 8);
            Check(r.Ok && st.X > 8.5, "painted seam point moves the outer wall start");
        }
        // Ironing: top surfaces get slow low-flow passes.
        {
            Settings plain = baseSettings();
            SliceResult r0 = Slicer.SliceMesh(box, plain);
            Settings s = baseSettings();
            s.ironingEnabled = 1;
            s.ironingSpeed = 30;
            s.ironingFlow = 10;
            SliceResult r = Slicer.SliceMesh(box, s);
            Check(r.Ok && HasFeature(r, Feature.Ironing), "ironing adds Ironing moves");
            Check(r.Stats.ByFeature[(int)Feature.Ironing].FilamentMm > 0.0, "ironing extrudes a small flow");
            Check(r.Stats.TimeSeconds > r0.Stats.TimeSeconds, "ironing adds time");
            string g = GCodeWriter.WriteGcode(r, s, "box.stl");
            Check(g.Contains(";TYPE:Ironing"), "gcode marks ironing moves");
        }
        // Fuzzy skin: resamples the outer wall with side offsets.
        {
            Settings plain = baseSettings();
            SliceResult r0 = Slicer.SliceMesh(box, plain);
            Settings s = baseSettings();
            s.fuzzySkin = 1;
            s.fuzzySkinThickness = 0.3;
            s.fuzzySkinPointDist = 0.8;
            SliceResult r = Slicer.SliceMesh(box, s);
            Check(r.Ok && CountMoves(r, Feature.PerimeterOuter) > CountMoves(r0, Feature.PerimeterOuter), "fuzzy skin adds points on the outer wall");
            double plainMax = 0.0, fuzzyMax = 0.0;
            foreach (var m in r0.Moves)
                if (m.Feature == Feature.PerimeterOuter) plainMax = Math.Max(plainMax, Math.Abs(m.To.X));
            foreach (var m in r.Moves)
                if (m.Feature == Feature.PerimeterOuter) fuzzyMax = Math.Max(fuzzyMax, Math.Abs(m.To.X));
            Check(fuzzyMax > plainMax + 0.05, "fuzzy skin moves the outer wall in and out");
        }
        // Scarf joint: tapered extrusion at the outer wall seam lowers the wall filament.
        {
            Settings plain = baseSettings();
            SliceResult r0 = Slicer.SliceMesh(box, plain);
            Settings s = baseSettings();
            s.scarfJoint = 1;
            s.scarfJointLength = 8.0;
            SliceResult r = Slicer.SliceMesh(box, s);
            double f0 = r0.Stats.ByFeature[(int)Feature.PerimeterOuter].FilamentMm;
            double f1 = r.Stats.ByFeature[(int)Feature.PerimeterOuter].FilamentMm;
            Check(r.Ok && f1 < f0 && f1 > f0 * 0.6, "scarf joint tapers the outer wall flow at the seam");
        }
        // Gap fill: small slivers left by solid infill are filled with extra lines.
        {
            Settings s = baseSettings();
            s.gapFill = 1;
            SliceResult r = Slicer.SliceMesh(box, s);
            Check(r.Ok && HasFeature(r, Feature.GapFill), "gap fill adds GapFill moves");
            Check(r.Stats.ByFeature[(int)Feature.GapFill].FilamentMm > 0.0, "gap fill extrudes filament");
            string g = GCodeWriter.WriteGcode(r, s, "box.stl");
            Check(g.Contains(";TYPE:GapFill"), "gcode marks gap fill moves");
        }
        // Variable-width walls: a thin wall gets one thin loop with a measured width.
        {
            Mesh thin = MakeBox(30, 1.2, 4);
            Settings s = new();
            s.layerHeight = 0.2;
            s.firstLayerHeight = 0.2;
            s.perimeters = 2;
            s.skirtLoops = 0;
            SliceResult r0 = Slicer.SliceMesh(thin, s);
            Check(r0.Ok && !HasFeature(r0, Feature.PerimeterInner), "thin wall: fixed perimeters leave no inner loop");
            s.variableWidthWalls = 1;
            SliceResult r = Slicer.SliceMesh(thin, s);
            Check(r.Ok && HasFeature(r, Feature.PerimeterInner), "variable-width walls add a thin-wall loop");
            Check(r.Stats.ByFeature[(int)Feature.PerimeterInner].FilamentMm > 0.0, "thin-wall loop extrudes filament");
        }
    }

    private static void TestModifiersAndPainting()
    {
        // Settings modifier: a volume with infillDensity = 100 makes its half of the part solid.
        {
            Mesh box = MakeBox(30, 30, 6);
            var s = new Settings { layerHeight = 0.2, firstLayerHeight = 0.2, perimeters = 1, infillDensity = 15, solidTopLayers = 1, solidBottomLayers = 1 };
            SliceResult baseR = Slicer.SliceMesh(box, s);
            var mv = new ModifierVolume { Kind = ModifierKind.Settings, Mesh = MakeBox(14, 30, 6, 8, 0, 0) };
            mv.Overrides["infillDensity"] = 100.0;
            SliceResult r = Slicer.SliceMesh(box, s, null, null, new List<ModifierVolume> { mv });
            Check(r.Ok, "settings modifier slices");
            Check(r.Stats.FilamentMm > baseR.Stats.FilamentMm + 50.0, "settings modifier makes its region solid");

            // Per-object override plus modifier through the session.
            var session = new WorkSession();
            string tmp = Path.Combine(Path.GetTempPath(), "ss_mod_" + Environment.ProcessId);
            Directory.CreateDirectory(tmp);
            string boxFile = Path.Combine(tmp, "box.stl");
            File.WriteAllBytes(boxFile, WriteBinaryStl(box));
            SceneObject? o = session.LoadModel(boxFile);
            Check(o != null, "modifier test model loads");
            session.ActiveProcessObj.Settings.infillDensity = 15;
            session.ActiveProcessObj.Settings.perimeters = 1;
            session.ActiveProcessObj.Settings.solidTopLayers = 1;
            session.ActiveProcessObj.Settings.solidBottomLayers = 1;
            Check(session.SliceAll(), "session slices without modifier");
            double plain = session.Result!.Stats.FilamentMm;
            o!.Modifiers.Add(mv);
            Check(session.SliceAll(), "session slices with a modifier volume");
            Check(session.Result!.Stats.FilamentMm > plain + 50.0, "session passes modifier volumes to the slicer");

            // Project round trip keeps modifiers and paints.
            o.SupportPaints.Add(new SupportPaint { Blocker = true, Radius = 3.0, Points = { new Vec2(1, 2), new Vec2(3, 4) } });
            o.SeamPaints.Add(new Vec2(5, 6));
            string proj = Path.Combine(tmp, "mod.slicerstudio");
            Check(session.SaveProject(proj), "project with modifier saves");
            var s2 = new WorkSession();
            Check(s2.OpenProject(proj), "project with modifier opens");
            Check(s2.Objects.Count == 1 && s2.Objects[0].Modifiers.Count == 1 && s2.Objects[0].Modifiers[0].Overrides.Get("infillDensity") == 100.0, "modifier volume restored");
            Check(s2.Objects[0].SupportPaints.Count == 1 && s2.Objects[0].SupportPaints[0].Points.Count == 2, "support paint strokes restored");
            Check(s2.Objects[0].SeamPaints.Count == 1, "painted seam points restored");
            try { Directory.Delete(tmp, true); } catch (Exception) { }
        }
        // Paint-on support enforcer: forces a column where normal supports are suppressed by a large gap.
        {
            Mesh sphere = MakeSphere(10.0, 12, 24, 0.0);
            var s = new Settings { layerHeight = 0.3, firstLayerHeight = 0.3, supportEnabled = 1, supportType = 0, supportThresholdAngle = 60, supportXYGap = 15.0, supportInterfaceLayers = 0 };
            SliceResult none = Slicer.SliceMesh(sphere, s);
            Check(none.Ok && !HasFeature(none, Feature.Support), "large X/Y gap removes all automatic supports");
            var enforcer = new PaintRegion { Blocker = false, Radius = 2.0, Points = { new Vec2(5, 0) } };
            SliceResult r = Slicer.SliceMesh(sphere, s, null, null, null, new List<PaintRegion> { enforcer });
            Check(r.Ok && HasFeature(r, Feature.Support), "paint-on support enforcer adds a support column");
            Check(r.Stats.ByFeature[(int)Feature.Support].FilamentMm > 0.0, "support enforcer extrudes filament");
        }
        // Paint-on support blocker: removes the automatic supports under the painted stroke.
        {
            Mesh sphere = MakeSphere(10.0, 12, 24, 0.0);
            var s = new Settings { layerHeight = 0.3, firstLayerHeight = 0.3, supportEnabled = 1, supportType = 0, supportThresholdAngle = 60, supportInterfaceLayers = 0 };
            SliceResult baseR = Slicer.SliceMesh(sphere, s);
            double baseSupport = baseR.Stats.ByFeature[(int)Feature.Support].FilamentMm;
            Check(baseR.Ok && baseSupport > 1.0, "sphere has automatic supports");
            var blocker = new PaintRegion { Blocker = true, Radius = 60.0, Points = { new Vec2(0, 0) } };
            SliceResult r = Slicer.SliceMesh(sphere, s, null, null, null, new List<PaintRegion> { blocker });
            Check(r.Ok && r.Stats.ByFeature[(int)Feature.Support].FilamentMm < baseSupport * 0.1, "paint-on support blocker removes supports");
        }
        // Support enforcer and blocker modifier volumes.
        {
            Mesh sphere = MakeSphere(10.0, 12, 24, 0.0);
            var s = new Settings { layerHeight = 0.3, firstLayerHeight = 0.3, supportEnabled = 1, supportType = 0, supportThresholdAngle = 60, supportXYGap = 15.0, supportInterfaceLayers = 0 };
            var en = new ModifierVolume { Kind = ModifierKind.SupportEnforcer, Mesh = MakeBox(8, 8, 2, -6, 0, 0) };
            SliceResult re = Slicer.SliceMesh(sphere, s, null, null, new List<ModifierVolume> { en });
            Check(re.Ok && HasFeature(re, Feature.Support), "support enforcer modifier volume adds supports");
            var s2b = new Settings { layerHeight = 0.3, firstLayerHeight = 0.3, supportEnabled = 1, supportType = 0, supportThresholdAngle = 60, supportInterfaceLayers = 0 };
            var bl = new ModifierVolume { Kind = ModifierKind.SupportBlocker, Mesh = MakeBox(60, 60, 30, 0, 0, 0) };
            SliceResult rb = Slicer.SliceMesh(sphere, s2b, null, null, new List<ModifierVolume> { bl });
            SliceResult rb0 = Slicer.SliceMesh(sphere, s2b);
            Check(rb.Ok && rb.Stats.ByFeature[(int)Feature.Support].FilamentMm < rb0.Stats.ByFeature[(int)Feature.Support].FilamentMm * 0.1, "support blocker modifier volume removes supports");
        }
    }

    private static void TestMeshRepair()
    {
        Mesh box = MakeBox(20, 20, 10);
        // (a) All normals flipped: negative volume becomes positive, mesh stays watertight.
        {
            var flipped = new Mesh { Vertices = new List<Vec3>(box.Vertices) };
            foreach (var t in box.Triangles) flipped.Triangles.Add(new Triangle(t.A, t.C, t.B));
            Check(MeshOps.SignedVolume(flipped) < 0, "flipped box has negative volume");
            Mesh fixedMesh = MeshRepair.Repair(flipped, out RepairReport rep);
            Check(MeshOps.IsWatertight(fixedMesh) && MeshOps.SignedVolume(fixedMesh) > 0, "repair fixes flipped normals");
            Check(Math.Abs(MeshOps.SignedVolume(fixedMesh) - 4000.0) < 1e-6, "repaired volume matches the box");
            Check(rep.Changed && rep.FlippedTriangles > 0, "repair reports flipped triangles");
        }
        // (b) One triangle with reversed winding inside an otherwise good box.
        {
            var mixed = box.Clone();
            Triangle t0 = mixed.Triangles[0];
            mixed.Triangles[0] = new Triangle(t0.A, t0.C, t0.B);
            Mesh fixedMesh = MeshRepair.Repair(mixed, out RepairReport rep);
            Check(MeshOps.IsWatertight(fixedMesh) && Math.Abs(MeshOps.SignedVolume(fixedMesh) - 4000.0) < 1e-6, "repair fixes one inconsistent triangle");
            Check(rep.FlippedTriangles >= 1, "repair reports the inconsistent triangle");
        }
        // (c) A hole (two top triangles missing) is filled and the mesh becomes watertight again.
        {
            var holed = new Mesh { Vertices = new List<Vec3>(box.Vertices) };
            for (int i = 2; i < box.Triangles.Count; ++i) holed.Triangles.Add(box.Triangles[i]);
            Check(!MeshOps.IsWatertight(holed), "box with a missing face is not watertight");
            Mesh fixedMesh = MeshRepair.Repair(holed, out RepairReport rep);
            Check(MeshOps.IsWatertight(fixedMesh), "repair fills the hole and makes the mesh watertight");
            Check(rep.HolesFilled == 1 && rep.AddedTriangles >= 2, "repair reports the filled hole");
            Check(Math.Abs(MeshOps.SignedVolume(fixedMesh) - 4000.0) < 1e-3, "repaired hole keeps the volume");
        }
        // (d) Clean box: report says clean, mesh unchanged.
        {
            Mesh fixedMesh = MeshRepair.Repair(box, out RepairReport rep);
            Check(!rep.Changed && fixedMesh.Triangles.Count == 12, "clean mesh needs no repair");
        }
    }

    private static void TestZRangeLayerHeight()
    {
        Mesh box = MakeBox(20, 20, 12);
        var s = new Settings { layerHeight = 0.2, firstLayerHeight = 0.2 };
        List<LayerInfo> baseLayers = Slicer.ComputeLayers(box, s);
        var zr = new ZRangeOverride { StartZ = 2.0, EndZ = 4.0 };
        zr.Values["layerHeight"] = 0.3;
        var ranges = new List<ZRangeOverride> { zr };
        List<LayerInfo> layers = Slicer.ComputeLayers(box, s, ranges);
        Check(layers.Count < baseLayers.Count, "layerHeight in a Z range changes the layer count");
        int thick = 0, wrong = 0;
        foreach (var l in layers)
        {
            if (l.Z > 2.05 && l.Z < 3.95)
            {
                if (Math.Abs(l.Height - 0.3) < 1e-6) ++thick;
                else ++wrong;
            }
        }
        Check(thick >= 6 && wrong == 0, "layer spacing inside the Z range follows the override (0.3 mm)");
        // Outside the band the spacing stays 0.2 mm.
        bool outsideOk = true;
        foreach (var l in layers)
            if ((l.Z > 0.5 && l.Z < 1.95) || (l.Z > 4.4 && l.Z < 11.9))
                if (Math.Abs(l.Height - 0.2) > 1e-6) outsideOk = false;
        Check(outsideOk, "layer spacing outside the Z range stays 0.2 mm");
        SliceResult r = Slicer.SliceMesh(box, s, ranges);
        Check(r.Ok && r.Layers.Count == layers.Count, "slice uses the Z-range layer grid");
        Check(HasFeature(r, Feature.Infill), "slice with Z-range layer heights prints infill");
    }

    private static void TestArrangeAndPlates()
    {
        // Arrange: second object must turn 90 degrees to fit next to the first one.
        {
            var a = new SceneObject { Name = "a", Mesh = MakeBox(100, 40, 5) };
            var b = new SceneObject { Name = "b", Mesh = MakeBox(35, 30, 5) };
            var list = new List<SceneObject> { a, b };
            List<Arranger.Placement> p = Arranger.Arrange(list, 150, 50, 5.0);
            Check(p.Count == 2, "arrange places both objects");
            bool inBed = true;
            foreach (var pl in p)
                if (pl.MinX < -75.01 || pl.MaxX > 75.01 || pl.MinY < -25.01 || pl.MaxY > 25.01) inBed = false;
            Check(inBed, "arranged objects stay inside the bed");
            bool rotated = Math.Abs(p[1].RotationZ - 90.0) < 1e-6 || Math.Abs(p[1].RotationZ - 270.0) < 1e-6;
            Check(rotated, "arrange rotates the second object 90 degrees to fit");
            bool overlap = !(p[0].MaxX <= p[1].MinX + 1e-6 || p[1].MaxX <= p[0].MinX + 1e-6 || p[0].MaxY <= p[1].MinY + 1e-6 || p[1].MaxY <= p[0].MinY + 1e-6);
            Check(!overlap, "arranged objects do not overlap");
            double gapX = Math.Abs(p[1].MinX - p[0].MaxX);
            Check(gapX >= 4.99, "arranged objects keep the gap");
        }
        // Arrange: two 60 x 40 boxes fit on a 130 x 100 bed as a nested pair, without overlap.
        {
            var a = new SceneObject { Name = "a", Mesh = MakeBox(60, 40, 5) };
            var b = new SceneObject { Name = "b", Mesh = MakeBox(60, 40, 5) };
            List<Arranger.Placement> p = Arranger.Arrange(new List<SceneObject> { a, b }, 130, 100, 5.0);
            bool inBed = true;
            foreach (var pl in p)
                if (pl.MinX < -65.01 || pl.MaxX > 65.01 || pl.MinY < -50.01 || pl.MaxY > 50.01) inBed = false;
            bool overlap = !(p[0].MaxX <= p[1].MinX + 1e-6 || p[1].MaxX <= p[0].MinX + 1e-6 || p[0].MaxY <= p[1].MinY + 1e-6 || p[1].MaxY <= p[0].MinY + 1e-6);
            Check(inBed && !overlap, "arrange nests a second row / rotated object without overlap");
            Check(Arranger.Describe(p, 130, 100).StartsWith("2 of 2"), "arrange summary reports placed models");
        }
        // Multi-plate session.
        {
            string tmp = Path.Combine(Path.GetTempPath(), "ss_plate_" + Environment.ProcessId);
            Directory.CreateDirectory(tmp);
            string model = Path.Combine(tmp, "box.stl");
            File.WriteAllBytes(model, WriteBinaryStl(MakeBox(20, 20, 5)));
            var session = new WorkSession();
            SceneObject? o = session.LoadModel(model);
            Check(o != null && o.PlateIndex == 0 && session.PlateCount == 1, "model loads on plate 1");
            int plate = session.AddPlate();
            Check(plate == 1 && session.PlateCount == 2, "add plate creates plate 2");
            session.MoveObjectToPlate(o!, 1);
            Check(!session.SliceAll(), "plate 1 with no models does not slice");
            Check(session.LastError.Contains("Plate 1"), "empty plate slice reports the plate");
            session.SetActivePlate(1);
            Check(session.SliceAll() && session.LayerCount > 5, "plate 2 slices its own models");
            string proj = Path.Combine(tmp, "plates.slicerstudio");
            Check(session.SaveProject(proj), "multi-plate project saves");
            var s2 = new WorkSession();
            Check(s2.OpenProject(proj), "multi-plate project opens");
            Check(s2.PlateCount == 2 && s2.ActivePlate == 1 && s2.Objects.Count == 1 && s2.Objects[0].PlateIndex == 1, "plates restored from the project");
            Check(s2.RemoveLastPlate() && s2.PlateCount == 1 && s2.Objects[0].PlateIndex == 0 && s2.ActivePlate == 0, "removing the last plate moves its models back");
            try { Directory.Delete(tmp, true); } catch (Exception) { }
        }
    }

    private static void TestProfilesAndSnapshots()
    {
        string tmp = Path.Combine(Path.GetTempPath(), "ss_prof_" + Environment.ProcessId);
        Directory.CreateDirectory(tmp);
        var p = new PrinterProfile
        {
            Name = "Test Printer 0.6",
            Printer = "Duet 3 6HC",
            BedX = 300, BedY = 200, BedZ = 250, Nozzle = 0.6, Flavor = 1,
            FilamentName = "PETG", FilamentDiameter = 1.75, FilamentDensity = 1.27,
            NozzleTemp = 240, NozzleTempFirstLayer = 245, BedTemp = 80, BedTempFirstLayer = 85,
        };
        string file = Path.Combine(tmp, "p.json");
        Check(p.Save(file), "printer profile saves");
        PrinterProfile? loaded = PrinterProfile.Load(file);
        Check(loaded != null && loaded.Name == p.Name && loaded.BedX == 300 && loaded.BedY == 200 && loaded.BedZ == 250 && loaded.Nozzle == 0.6, "printer profile loads bed and nozzle");
        Check(loaded != null && loaded.Flavor == 1 && loaded.FilamentName == "PETG" && loaded.NozzleTemp == 240 && loaded.BedTemp == 80, "printer profile loads flavour and filament");
        var s = new Settings();
        loaded!.ApplyTo(s);
        Check(s.bedSizeX == 300 && s.bedSizeY == 200 && s.bedSizeZ == 250 && s.nozzleDiameter == 0.6, "profile applies to settings (bed and nozzle)");
        Check(s.gcodeFlavor == 1 && s.filamentDensity == 1.27 && s.nozzleTemp == 240 && s.bedTempFirstLayer == 85, "profile applies to settings (flavour and filament)");
        string storeDir = Path.Combine(tmp, "store");
        Check(ProfileStore.Save(p, storeDir, out string savedPath) && File.Exists(savedPath), "profile store saves a named profile");
        var all = ProfileStore.LoadAll(storeDir);
        Check(all.Count == 1 && all[0].Name == p.Name, "profile store lists saved profiles");
        Check(ProfileStore.EnsureDefaultProfile(Path.Combine(tmp, "profiles")), "default profile is written");
        var def = ProfileStore.DefaultProfile();
        Check(def.BedX == 370 && def.BedY == 250 && def.BedZ == 270 && def.Nozzle == 0.4 && def.Flavor == 0, "default profile matches the Duet 3 6HC printer");

        // Session snapshot (undo/redo base).
        var session = new WorkSession();
        string model = Path.Combine(tmp, "box.stl");
        File.WriteAllBytes(model, WriteBinaryStl(MakeBox(20, 20, 5)));
        SceneObject? o = session.LoadModel(model);
        o!.Position = new Vec3(5, 6, 0);
        SessionSnapshot snap = session.Snapshot();
        o.Position = new Vec3(-3, -4, 0);
        session.ActiveProcessObj.Settings.layerHeight = 0.1;
        session.AddPlate();
        session.Restore(snap);
        Check(session.Objects.Count == 1 && Math.Abs(session.Objects[0].Position.X - 5) < 1e-9 && Math.Abs(session.Objects[0].Position.Y - 6) < 1e-9, "snapshot restore brings object transforms back");
        Check(Math.Abs(session.ActiveProcessObj.Settings.layerHeight - 0.2) < 1e-9, "snapshot restore brings process settings back");
        Check(session.PlateCount == 1, "snapshot restore brings the plate count back");
        try { Directory.Delete(tmp, true); } catch (Exception) { }
    }

    private static int Main()
    {
        Console.WriteLine("SlicerStudio core tests (" + Slicer.Version + ")");
        TestLoaders();
        TestMeshOps();
        TestSliceCube();
        TestSliceSupports();
        TestZContouring();
        TestInfillAndOverrides();
        TestBrimAndFirstLayer();
        TestWorkSession();
        TestSeamAndQuality();
        TestModifiersAndPainting();
        TestMeshRepair();
        TestZRangeLayerHeight();
        TestArrangeAndPlates();
        TestProfilesAndSnapshots();
        Console.WriteLine($"{_checks} checks, {_failures} failures");
        return _failures == 0 ? 0 : 1;
    }
}
