// SlicerStudio - application work session (models, modifiers, processes, plates, slicing, project files)
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace SlicerStudio.Core;

public sealed partial class WorkSession
{
    // Project files (.slicerstudio = JSON)
    // ---------------------------------------------------------------------------------------

    private static JsonObject DeltaToJson(SettingsDelta d)
    {
        var o = new JsonObject();
        foreach (var kv in d.Items) o[kv.Key] = kv.Value;
        return o;
    }

    private static SettingsDelta DeltaFromJson(JsonObject? o)
    {
        var d = new SettingsDelta();
        if (o == null) return d;
        foreach (var kv in o)
        {
            if (kv.Value == null) continue;
            if (kv.Value is JsonValue v && v.TryGetValue(out double dv)) d[kv.Key] = dv;
            else if (double.TryParse(kv.Value.ToString(), NumberStyles.Float, CultureInfo.InvariantCulture, out double dp)) d[kv.Key] = dp;
        }
        return d;
    }

    private static JsonArray VecToJson(Vec3 v) => new(v.X, v.Y, v.Z);

    private static Vec3 VecFromJson(JsonNode? n, Vec3 def)
    {
        if (n is JsonArray a && a.Count == 3)
        {
            double D(JsonNode? x) => x is JsonValue vv && vv.TryGetValue(out double d) ? d : 0.0;
            return new Vec3(D(a[0]), D(a[1]), D(a[2]));
        }
        return def;
    }

    public bool SaveProject(string path)
    {
        try
        {
            string fullPath = Path.GetFullPath(path);
            string dir = Path.GetDirectoryName(fullPath) ?? ".";
            string assetDirName = Path.GetFileNameWithoutExtension(fullPath) + "_assets";
            string assetDir = Path.Combine(dir, assetDirName);

            var root = new JsonObject
            {
                ["app"] = "SlicerStudio",
                ["version"] = Slicer.Version,
                ["activeProcess"] = ActiveProcess,
                ["plateCount"] = PlateCount,
                ["activePlate"] = ActivePlate,
            };

            var procs = new JsonArray();
            foreach (var p in Processes)
            {
                var po = new JsonObject { ["name"] = p.Name };
                var so = new JsonObject();
                foreach (var def in SettingsTable.Defs) so[def.Key] = p.Settings.Get(def.Key);
                po["settings"] = so;
                var prof = new JsonArray();
                foreach (var v in p.Settings.ZContourProfile) prof.Add(new JsonArray(v.X, v.Y));
                po["zContourProfile"] = prof;
                var ranges = new JsonArray();
                foreach (var r in p.ZRanges)
                    ranges.Add(new JsonObject { ["startZ"] = r.StartZ, ["endZ"] = r.EndZ, ["values"] = DeltaToJson(r.Values) });
                po["zRanges"] = ranges;
                po["scripts"] = new JsonObject
                {
                    ["start"] = p.Scripts.Start,
                    ["layerChange"] = p.Scripts.LayerChange,
                    ["retraction"] = p.Scripts.Retraction,
                    ["toolChange"] = p.Scripts.ToolChange,
                    ["processChange"] = p.Scripts.ProcessChange,
                    ["end"] = p.Scripts.End,
                    ["postProcess"] = p.Scripts.PostProcess,
                };
                procs.Add(po);
            }
            root["processes"] = procs;

            var objs = new JsonArray();
            for (int i = 0; i < Objects.Count; ++i)
            {
                var o = Objects[i];
                var jo = new JsonObject { ["name"] = o.Name };
                string file;
                if (string.IsNullOrEmpty(o.FilePath))
                {
                    // Mesh was modified or cut: store it next to the project file.
                    Directory.CreateDirectory(assetDir);
                    string rel = assetDirName + "/mesh_" + i.ToString(CultureInfo.InvariantCulture) + ".stl";
                    if (!MeshIo.WriteBinaryStl(o.Mesh, Path.Combine(dir, assetDirName, $"mesh_{i}.stl")))
                    {
                        LastError = $"Cannot write mesh asset {Path.Combine(assetDir, $"mesh_{i}.stl")}";
                        return false;
                    }
                    file = rel;
                }
                else
                {
                    file = o.FilePath;
                }
                jo["file"] = file;
                jo["position"] = VecToJson(o.Position);
                jo["rotation"] = VecToJson(o.Rotation);
                jo["scale"] = VecToJson(o.Scale);
                jo["visible"] = o.Visible;
                jo["processIndex"] = o.ProcessIndex;
                jo["overrides"] = DeltaToJson(o.Overrides);
                jo["color"] = new JsonArray((int)o.Color.R, (int)o.Color.G, (int)o.Color.B);
                jo["plateIndex"] = o.PlateIndex;

                // Modifier volumes: their meshes are always stored as project assets.
                var mods = new JsonArray();
                for (int j = 0; j < o.Modifiers.Count; ++j)
                {
                    var mv = o.Modifiers[j];
                    Directory.CreateDirectory(assetDir);
                    string rel = assetDirName + "/mesh_" + i.ToString(CultureInfo.InvariantCulture) + "_mod_" + j.ToString(CultureInfo.InvariantCulture) + ".stl";
                    if (!MeshIo.WriteBinaryStl(mv.Mesh, Path.Combine(dir, assetDirName, $"mesh_{i}_mod_{j}.stl")))
                    {
                        LastError = $"Cannot write modifier mesh asset mesh_{i}_mod_{j}.stl";
                        return false;
                    }
                    mods.Add(new JsonObject
                    {
                        ["name"] = mv.Name,
                        ["kind"] = (int)mv.Kind,
                        ["file"] = rel,
                        ["position"] = VecToJson(mv.Position),
                        ["rotation"] = VecToJson(mv.Rotation),
                        ["scale"] = VecToJson(mv.Scale),
                        ["overrides"] = DeltaToJson(mv.Overrides),
                    });
                }
                jo["modifiers"] = mods;

                var paints = new JsonArray();
                foreach (var sp in o.SupportPaints)
                {
                    var pts = new JsonArray();
                    foreach (var p in sp.Points) pts.Add(new JsonArray(p.X, p.Y));
                    paints.Add(new JsonObject { ["blocker"] = sp.Blocker, ["radius"] = sp.Radius, ["points"] = pts });
                }
                jo["supportPaints"] = paints;

                var seams = new JsonArray();
                foreach (var p in o.SeamPaints) seams.Add(new JsonArray(p.X, p.Y));
                jo["seamPaints"] = seams;
                objs.Add(jo);
            }
            root["objects"] = objs;

            string json = root.ToJsonString(new JsonSerializerOptions { WriteIndented = true });
            File.WriteAllText(path, json);
            ProjectPath = path;
            Modified = false;
            return true;
        }
        catch (Exception ex)
        {
            LastError = $"Cannot write project file {path}: {ex.Message}";
            return false;
        }
    }

    public bool OpenProject(string path)
    {
        JsonObject? root;
        try
        {
            root = JsonNode.Parse(File.ReadAllText(path)) as JsonObject;
        }
        catch (Exception ex)
        {
            LastError = $"Project file is not valid JSON: {ex.Message}";
            return false;
        }
        if (root == null || (root["app"]?.GetValue<string>() ?? "") != "SlicerStudio")
        {
            LastError = "Not a SlicerStudio project file.";
            return false;
        }

        var procs = new List<Process>();
        if (root["processes"] is JsonArray pa)
        {
            foreach (var pn in pa)
            {
                if (pn is not JsonObject po) continue;
                var p = new Process { Name = po["name"]?.GetValue<string>() ?? "Process" };
                if (po["settings"] is JsonObject so)
                {
                    foreach (var kv in so)
                    {
                        if (SettingsTable.Find(kv.Key) == null || kv.Value == null) continue;
                        if (kv.Value is JsonValue vv && vv.TryGetValue(out double dv)) p.Settings.Set(kv.Key, dv);
                    }
                }
                if (po["zContourProfile"] is JsonArray prof)
                {
                    var list = new List<Vec2>();
                    foreach (var pv in prof)
                    {
                        if (pv is JsonArray a2 && a2.Count == 2)
                        {
                            double Z(JsonNode? x) => x is JsonValue v2 && v2.TryGetValue(out double d2) ? d2 : 0.0;
                            list.Add(new Vec2(Z(a2[0]), Z(a2[1])));
                        }
                    }
                    p.Settings.ZContourProfile = list;
                }
                if (po["zRanges"] is JsonArray ranges)
                {
                    foreach (var rn in ranges)
                    {
                        if (rn is not JsonObject ro) continue;
                        double D(string key) => ro[key] is JsonValue v3 && v3.TryGetValue(out double d3) ? d3 : 0.0;
                        p.ZRanges.Add(new ZRangeOverride
                        {
                            StartZ = D("startZ"),
                            EndZ = D("endZ"),
                            Values = DeltaFromJson(ro["values"] as JsonObject),
                        });
                    }
                }
                if (po["scripts"] is JsonObject sc)
                {
                    string S(string key) => sc[key] is JsonValue sv && sv.TryGetValue(out string? sval) && sval != null ? sval : "";
                    p.Scripts.Start = S("start");
                    p.Scripts.LayerChange = S("layerChange");
                    p.Scripts.Retraction = S("retraction");
                    p.Scripts.ToolChange = S("toolChange");
                    p.Scripts.ProcessChange = S("processChange");
                    p.Scripts.End = S("end");
                    p.Scripts.PostProcess = S("postProcess");
                }
                procs.Add(p);
            }
        }
        if (procs.Count == 0) procs = StarterProcesses.DefaultProcesses();

        string dir = Path.GetDirectoryName(Path.GetFullPath(path)) ?? ".";
        var objs = new List<SceneObject>();
        var failed = new List<string>();
        if (root["objects"] is JsonArray ja)
        {
            foreach (var on in ja)
            {
                if (on is not JsonObject jo) continue;
                string file = jo["file"]?.GetValue<string>() ?? "";
                string full = Path.IsPathRooted(file) ? file : Path.Combine(dir, file.Replace('/', Path.DirectorySeparatorChar));
                MeshLoadResult r = MeshIo.LoadMeshFile(full);
                if (!r.Ok)
                {
                    failed.Add($"{file} ({r.Error})");
                    continue;
                }
                bool isAsset = Path.IsPathRooted(file) || file.Contains("_assets/");
                var o = new SceneObject
                {
                    Name = jo["name"]?.GetValue<string>() ?? Path.GetFileNameWithoutExtension(file),
                    FilePath = isAsset ? "" : full,
                    Mesh = r.Mesh,
                    Position = VecFromJson(jo["position"], new Vec3(0, 0, 0)),
                    Rotation = VecFromJson(jo["rotation"], new Vec3(0, 0, 0)),
                    Scale = VecFromJson(jo["scale"], new Vec3(1, 1, 1)),
                    Visible = jo["visible"] is JsonValue vb && vb.TryGetValue(out bool bv) ? bv : true,
                    ProcessIndex = jo["processIndex"] is JsonValue pi && pi.TryGetValue(out int piv) ? piv : -1,
                    Overrides = DeltaFromJson(jo["overrides"] as JsonObject),
                    PlateIndex = jo["plateIndex"] is JsonValue pl && pl.TryGetValue(out int plv) ? Math.Max(0, plv) : 0,
                };
                if (o.ProcessIndex >= procs.Count) o.ProcessIndex = -1;
                if (jo["color"] is JsonArray col && col.Count == 3)
                {
                    byte C(JsonNode? x) => (byte)Math.Clamp(x is JsonValue cv && cv.TryGetValue(out int ci2) ? ci2 : 0, 0, 255);
                    o.Color = new Rgb(C(col[0]), C(col[1]), C(col[2]));
                }
                if (jo["modifiers"] is JsonArray mods)
                {
                    foreach (var mn in mods)
                    {
                        if (mn is not JsonObject mo) continue;
                        string mfile = mo["file"]?.GetValue<string>() ?? "";
                        string mfull = Path.IsPathRooted(mfile) ? mfile : Path.Combine(dir, mfile.Replace('/', Path.DirectorySeparatorChar));
                        MeshLoadResult mr = MeshIo.LoadMeshFile(mfull);
                        if (!mr.Ok)
                        {
                            failed.Add($"{mfile} ({mr.Error})");
                            continue;
                        }
                        int kind = mo["kind"] is JsonValue kv && kv.TryGetValue(out int kiv) ? Math.Clamp(kiv, 0, 2) : 0;
                        o.Modifiers.Add(new ModifierVolume
                        {
                            Name = mo["name"]?.GetValue<string>() ?? "Modifier",
                            Kind = (ModifierKind)kind,
                            Mesh = mr.Mesh,
                            Position = VecFromJson(mo["position"], new Vec3(0, 0, 0)),
                            Rotation = VecFromJson(mo["rotation"], new Vec3(0, 0, 0)),
                            Scale = VecFromJson(mo["scale"], new Vec3(1, 1, 1)),
                            Overrides = DeltaFromJson(mo["overrides"] as JsonObject),
                        });
                    }
                }
                if (jo["supportPaints"] is JsonArray paints)
                {
                    foreach (var pn in paints)
                    {
                        if (pn is not JsonObject pj) continue;
                        var sp = new SupportPaint
                        {
                            Blocker = pj["blocker"] is JsonValue bv2 && bv2.TryGetValue(out bool bb) && bb,
                            Radius = pj["radius"] is JsonValue rv && rv.TryGetValue(out double rd) ? rd : 2.5,
                        };
                        if (pj["points"] is JsonArray pts)
                            foreach (var pt in pts)
                                if (pt is JsonArray q && q.Count == 2)
                                {
                                    double Q(JsonNode? x) => x is JsonValue v && v.TryGetValue(out double d) ? d : 0.0;
                                    sp.Points.Add(new Vec2(Q(q[0]), Q(q[1])));
                                }
                        if (sp.Points.Count > 0) o.SupportPaints.Add(sp);
                    }
                }
                if (jo["seamPaints"] is JsonArray seams)
                {
                    foreach (var sn in seams)
                    {
                        if (sn is JsonArray q && q.Count == 2)
                        {
                            double Q(JsonNode? x) => x is JsonValue v && v.TryGetValue(out double d) ? d : 0.0;
                            o.SeamPaints.Add(new Vec2(Q(q[0]), Q(q[1])));
                        }
                    }
                }
                objs.Add(o);
            }
        }

        Processes = procs;
        Objects = objs;
        ActiveProcess = root["activeProcess"] is JsonValue ap && ap.TryGetValue(out int apv) ? apv : 0;
        if (ActiveProcess < 0 || ActiveProcess >= Processes.Count) ActiveProcess = 0;
        PlateCount = Math.Max(1, root["plateCount"] is JsonValue pc && pc.TryGetValue(out int pcv) ? pcv : 1);
        ActivePlate = Math.Clamp(root["activePlate"] is JsonValue ac && ac.TryGetValue(out int acv) ? acv : 0, 0, PlateCount - 1);
        foreach (var o in Objects)
            if (o.PlateIndex >= PlateCount) o.PlateIndex = PlateCount - 1;
        ProjectPath = path;
        Modified = false;
        Result = null;
        LastError = failed.Count > 0 ? "Some models could not be loaded: " + string.Join("; ", failed) : "";
        return true;
    }
}
