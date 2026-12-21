// SlicerStudio - mesh file loaders (STL binary/ASCII, OBJ, 3MF) and binary STL writer
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Xml.Linq;

namespace SlicerStudio.Core;

public sealed class MeshLoadResult
{
    public bool Ok;
    public string Error = "";
    public string Format = "";
    public Mesh Mesh = new();
}

public static class MeshIo
{
    public static MeshLoadResult LoadMeshFile(string path)
    {
        var res = new MeshLoadResult();
        string ext = Path.GetExtension(path).TrimStart('.').ToLowerInvariant();
        if (ext == "3mf") return Load3mfFromFile(path);
        if (ext != "stl" && ext != "obj")
        {
            res.Error = $"Unsupported file type '.{ext}' (supported: STL, OBJ, 3MF)";
            return res;
        }
        byte[] data;
        try
        {
            data = File.ReadAllBytes(path);
        }
        catch (Exception)
        {
            res.Error = "Cannot read file: " + path;
            return res;
        }
        if (ext == "stl") return LoadStlFromMemory(data);
        return LoadObjFromMemory(Encoding.UTF8.GetString(data));
    }

    public static MeshLoadResult LoadStlFromMemory(byte[] data)
    {
        var res = new MeshLoadResult();
        if (data.Length < 15)
        {
            res.Error = "STL file is empty or too small";
            return res;
        }
        bool binary = false;
        if (data.Length >= 84)
        {
            uint n = BitConverter.ToUInt32(data, 80);
            if (84UL + (ulong)n * 50UL == (ulong)data.Length) binary = true;
        }
        if (binary)
        {
            uint n = BitConverter.ToUInt32(data, 80);
            if (n == 0)
            {
                res.Error = "STL file has no triangles";
                return res;
            }
            var m = res.Mesh;
            int off = 84;
            for (uint i = 0; i < n; ++i, off += 50)
            {
                int b = m.Vertices.Count;
                for (int k = 0; k < 3; ++k)
                {
                    int o = off + 12 + k * 12;
                    m.Vertices.Add(new Vec3(
                        BitConverter.ToSingle(data, o),
                        BitConverter.ToSingle(data, o + 4),
                        BitConverter.ToSingle(data, o + 8)));
                }
                m.Triangles.Add(new Triangle(b, b + 1, b + 2));
            }
            res.Ok = true;
            res.Format = "stl-binary";
            return res;
        }
        // ASCII STL
        string text = Encoding.UTF8.GetString(data);
        var tokens = text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        var current = new List<Vec3>(3);
        for (int i = 0; i < tokens.Length; ++i)
        {
            string tok = tokens[i];
            if (tok == "vertex")
            {
                if (i + 3 >= tokens.Length) break;
                if (double.TryParse(tokens[i + 1], NumberStyles.Float, CultureInfo.InvariantCulture, out double x) &&
                    double.TryParse(tokens[i + 2], NumberStyles.Float, CultureInfo.InvariantCulture, out double y) &&
                    double.TryParse(tokens[i + 3], NumberStyles.Float, CultureInfo.InvariantCulture, out double z))
                {
                    current.Add(new Vec3(x, y, z));
                    if (current.Count == 3)
                    {
                        int b = res.Mesh.Vertices.Count;
                        res.Mesh.Vertices.AddRange(current);
                        res.Mesh.Triangles.Add(new Triangle(b, b + 1, b + 2));
                        current.Clear();
                    }
                    i += 3;
                }
            }
            else if (tok == "endfacet")
            {
                current.Clear();
            }
        }
        if (res.Mesh.Triangles.Count == 0)
        {
            res.Error = "No triangles found in STL file";
            return res;
        }
        res.Ok = true;
        res.Format = "stl-ascii";
        return res;
    }

    public static MeshLoadResult LoadObjFromMemory(string text)
    {
        var res = new MeshLoadResult();
        foreach (string rawLine in text.Split('\n'))
        {
            string line = rawLine.TrimEnd('\r');
            int hash = line.IndexOf('#');
            if (hash >= 0) line = line.Substring(0, hash);
            var parts = line.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
            if (parts.Length == 0) continue;
            if (parts[0] == "v")
            {
                if (parts.Length >= 4 &&
                    double.TryParse(parts[1], NumberStyles.Float, CultureInfo.InvariantCulture, out double x) &&
                    double.TryParse(parts[2], NumberStyles.Float, CultureInfo.InvariantCulture, out double y) &&
                    double.TryParse(parts[3], NumberStyles.Float, CultureInfo.InvariantCulture, out double z))
                {
                    res.Mesh.Vertices.Add(new Vec3(x, y, z));
                }
            }
            else if (parts[0] == "f")
            {
                var idx = new List<int>();
                for (int k = 1; k < parts.Length; ++k)
                {
                    string item = parts[k];
                    int slash = item.IndexOf('/');
                    string vs = slash >= 0 ? item.Substring(0, slash) : item;
                    if (vs.Length == 0) continue;
                    if (!long.TryParse(vs, NumberStyles.Integer, CultureInfo.InvariantCulture, out long vi)) continue;
                    long count = res.Mesh.Vertices.Count;
                    vi = vi < 0 ? count + vi : vi - 1;
                    if (vi < 0 || vi >= count)
                    {
                        res.Error = "OBJ face refers to a missing vertex";
                        res.Mesh = new Mesh();
                        return res;
                    }
                    idx.Add((int)vi);
                }
                for (int k = 1; k + 1 < idx.Count; ++k)
                    res.Mesh.Triangles.Add(new Triangle(idx[0], idx[k], idx[k + 1]));
            }
        }
        if (res.Mesh.Triangles.Count == 0)
        {
            res.Error = "No faces found in OBJ file";
            return res;
        }
        res.Ok = true;
        res.Format = "obj";
        return res;
    }

    // ---------------------------------------------------------------------------------------
    // 3MF: ZIP archive with an XML model part
    // ---------------------------------------------------------------------------------------

    private sealed class Object3mf
    {
        public Mesh Mesh = new();
        public List<(string ObjectId, Mat4 Transform)> Components = new();
    }

    private static bool Parse3mfMatrix(string s, Mat4 m)
    {
        var v = new List<double>();
        foreach (string tok in s.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries))
            if (double.TryParse(tok, NumberStyles.Float, CultureInfo.InvariantCulture, out double d)) v.Add(d);
        if (v.Count != 12) return false;
        // 3MF uses row vectors [x y z 1] * M; our Mat4 uses column vectors.
        m.M[0, 0] = v[0]; m.M[0, 1] = v[3]; m.M[0, 2] = v[6]; m.M[0, 3] = v[9];
        m.M[1, 0] = v[1]; m.M[1, 1] = v[4]; m.M[1, 2] = v[7]; m.M[1, 3] = v[10];
        m.M[2, 0] = v[2]; m.M[2, 1] = v[5]; m.M[2, 2] = v[8]; m.M[2, 3] = v[11];
        m.M[3, 0] = 0; m.M[3, 1] = 0; m.M[3, 2] = 0; m.M[3, 3] = 1;
        return true;
    }

    public static MeshLoadResult Load3mfFromFile(string path)
    {
        var res = new MeshLoadResult();
        try
        {
            using var zip = ZipFile.OpenRead(path);
            ZipArchiveEntry? best = null;
            int bestScore = -1;
            foreach (var entry in zip.Entries)
            {
                string n = entry.FullName.ToLowerInvariant();
                if (!n.EndsWith(".model")) continue;
                int score = n.Contains("3dmodel.model") ? 2 : 1;
                if (score > bestScore)
                {
                    bestScore = score;
                    best = entry;
                }
            }
            if (best == null)
            {
                res.Error = "3MF archive has no 3D model part";
                return res;
            }
            using var stream = best.Open();
            using var reader = new StreamReader(stream, Encoding.UTF8);
            return Parse3mfXml(reader.ReadToEnd());
        }
        catch (Exception)
        {
            res.Error = "Cannot open 3MF archive";
            return res;
        }
    }

    public static MeshLoadResult Parse3mfXml(string xml)
    {
        var res = new MeshLoadResult();
        XDocument doc;
        try
        {
            doc = XDocument.Parse(xml);
        }
        catch (Exception)
        {
            res.Error = "3MF model part is not valid XML";
            return res;
        }

        var objects = new Dictionary<string, Object3mf>();
        var items = new List<(string ObjectId, Mat4 Transform)>();
        double unitScale = 1.0;

        static string? Attr(XElement e, string name) => e.Attributes().FirstOrDefault(a => a.Name.LocalName == name)?.Value;
        static double D(string? s) => double.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out double d) ? d : 0.0;

        foreach (var model in doc.Descendants().Where(e => e.Name.LocalName == "model"))
        {
            string? unit = Attr(model, "unit");
            unitScale = unit switch
            {
                "micron" => 0.001,
                "centimeter" => 10.0,
                "inch" => 25.4,
                "foot" => 304.8,
                "meter" => 1000.0,
                _ => 1.0,
            };
        }

        foreach (var objEl in doc.Descendants().Where(e => e.Name.LocalName == "object"))
        {
            string? id = Attr(objEl, "id");
            if (id == null) continue;
            if (!objects.TryGetValue(id, out var obj)) objects[id] = obj = new Object3mf();
            foreach (var meshEl in objEl.Elements().Where(e => e.Name.LocalName == "mesh"))
            {
                foreach (var v in meshEl.Descendants().Where(e => e.Name.LocalName == "vertex"))
                {
                    string? xs = Attr(v, "x"), ys = Attr(v, "y"), zs = Attr(v, "z");
                    if (xs != null && ys != null && zs != null) obj.Mesh.Vertices.Add(new Vec3(D(xs), D(ys), D(zs)));
                }
                foreach (var t in meshEl.Descendants().Where(e => e.Name.LocalName == "triangle"))
                {
                    if (int.TryParse(Attr(t, "v1"), NumberStyles.Integer, CultureInfo.InvariantCulture, out int v1) &&
                        int.TryParse(Attr(t, "v2"), NumberStyles.Integer, CultureInfo.InvariantCulture, out int v2) &&
                        int.TryParse(Attr(t, "v3"), NumberStyles.Integer, CultureInfo.InvariantCulture, out int v3) &&
                        v1 >= 0 && v2 >= 0 && v3 >= 0 &&
                        v1 < obj.Mesh.Vertices.Count && v2 < obj.Mesh.Vertices.Count && v3 < obj.Mesh.Vertices.Count)
                    {
                        obj.Mesh.Triangles.Add(new Triangle(v1, v2, v3));
                    }
                }
            }
            foreach (var comp in objEl.Descendants().Where(e => e.Name.LocalName == "component"))
            {
                string? oid = Attr(comp, "objectid");
                if (oid == null) continue;
                var xf = Mat4.Identity();
                string? tr = Attr(comp, "transform");
                if (tr != null) Parse3mfMatrix(tr, xf);
                obj.Components.Add((oid, xf));
            }
        }

        foreach (var item in doc.Descendants().Where(e => e.Name.LocalName == "item"))
        {
            string? oid = Attr(item, "objectid");
            if (oid == null) continue;
            var xf = Mat4.Identity();
            string? tr = Attr(item, "transform");
            if (tr != null) Parse3mfMatrix(tr, xf);
            // Build items can also appear inside other namespaces; only trust them if the object exists.
            items.Add((oid, xf));
        }

        var output = new Mesh();

        void BuildObject(string id, Mat4 xf, int depth)
        {
            if (depth > 8) return;
            if (!objects.TryGetValue(id, out var obj)) return;
            if (obj.Mesh.Triangles.Count > 0) output.AppendTransformed(obj.Mesh, xf);
            foreach (var c in obj.Components) BuildObject(c.ObjectId, xf * c.Transform, depth + 1);
        }

        var validItems = items.Where(i => objects.ContainsKey(i.ObjectId)).ToList();
        if (validItems.Count > 0)
        {
            foreach (var it in validItems) BuildObject(it.ObjectId, it.Transform, 0);
        }
        else
        {
            foreach (var kv in objects) BuildObject(kv.Key, Mat4.Identity(), 0);
        }
        if (Math.Abs(unitScale - 1.0) > 1e-12)
            output = MeshOps.Transform(output, Mat4.Scaling(new Vec3(unitScale, unitScale, unitScale)));
        if (output.Triangles.Count == 0)
        {
            res.Error = "No mesh data found in 3MF file";
            return res;
        }
        res.Ok = true;
        res.Format = "3mf";
        res.Mesh = output;
        return res;
    }

    // ---------------------------------------------------------------------------------------
    // Binary STL writer (used for project assets)
    // ---------------------------------------------------------------------------------------

    public static bool WriteBinaryStl(Mesh mesh, string path)
    {
        try
        {
            using var fs = new FileStream(path, FileMode.Create, FileAccess.Write);
            using var bw = new BinaryWriter(fs);
            var header = new byte[80];
            Encoding.ASCII.GetBytes("SlicerStudio binary STL").CopyTo(header, 0);
            bw.Write(header);
            bw.Write((uint)mesh.Triangles.Count);
            foreach (var t in mesh.Triangles)
            {
                bw.Write(0f); bw.Write(0f); bw.Write(0f);
                for (int k = 0; k < 3; ++k)
                {
                    var v = mesh.Vertices[t[k]];
                    bw.Write((float)v.X); bw.Write((float)v.Y); bw.Write((float)v.Z);
                }
                bw.Write((ushort)0);
            }
            return true;
        }
        catch (Exception)
        {
            return false;
        }
    }

    /// <summary>Writes a mesh as ASCII STL (used by tests and simple export tools).</summary>
    public static string ToAsciiStl(Mesh mesh, string name)
    {
        var sb = new StringBuilder();
        sb.Append("solid ").Append(name).Append('\n');
        foreach (var t in mesh.Triangles)
        {
            Vec3 a = mesh.Vertices[t.A], b = mesh.Vertices[t.B], c = mesh.Vertices[t.C];
            Vec3 n = (b - a).Cross(c - a).Normalized();
            sb.AppendFormat(CultureInfo.InvariantCulture, "facet normal {0:0.######} {1:0.######} {2:0.######}\n", n.X, n.Y, n.Z);
            sb.Append(" outer loop\n");
            foreach (var v in new[] { a, b, c })
                sb.AppendFormat(CultureInfo.InvariantCulture, "  vertex {0:0.######} {1:0.######} {2:0.######}\n", v.X, v.Y, v.Z);
            sb.Append(" endloop\nendfacet\n");
        }
        sb.Append("endsolid ").Append(name).Append('\n');
        return sb.ToString();
    }
}
