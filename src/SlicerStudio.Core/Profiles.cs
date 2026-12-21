// SlicerStudio - printer and filament profiles (save / load JSON)
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace SlicerStudio.Core;

/// <summary>Printer and filament settings that are shared by all processes.</summary>
public sealed class PrinterProfile
{
    public string Name = "My printer";
    public string Printer = "Duet 3 6HC (SBC mode)";
    public double BedX = 370, BedY = 250, BedZ = 270;
    public double Nozzle = 0.4;
    public int Flavor; // index into GCodeWriter.FlavorNames
    public string FilamentName = "PLA";
    public double FilamentDiameter = 1.75;
    public double FilamentDensity = 1.24;
    public double NozzleTemp = 210, NozzleTempFirstLayer = 210;
    public double BedTemp = 60, BedTempFirstLayer = 60;

    public PrinterProfile Clone() => (PrinterProfile)MemberwiseClone();

    /// <summary>The owner's printer: Duet 3 6HC in SBC mode, 0.4 mm nozzle, 370 x 250 x 270 mm.</summary>
    public static PrinterProfile DefaultDuet() => new();

    public static PrinterProfile FromSettings(Settings s, string name, string printer, string filament)
    {
        return new PrinterProfile
        {
            Name = name,
            Printer = printer,
            BedX = s.bedSizeX,
            BedY = s.bedSizeY,
            BedZ = s.bedSizeZ,
            Nozzle = s.nozzleDiameter,
            Flavor = (int)Math.Round(s.gcodeFlavor),
            FilamentName = filament,
            FilamentDiameter = s.filamentDiameter,
            FilamentDensity = s.filamentDensity,
            NozzleTemp = s.nozzleTemp,
            NozzleTempFirstLayer = s.nozzleTempFirstLayer,
            BedTemp = s.bedTemp,
            BedTempFirstLayer = s.bedTempFirstLayer,
        };
    }

    /// <summary>Writes the printer and filament values into a settings object.</summary>
    public void ApplyTo(Settings s)
    {
        s.bedSizeX = Math.Max(20.0, BedX);
        s.bedSizeY = Math.Max(20.0, BedY);
        s.bedSizeZ = Math.Max(10.0, BedZ);
        s.nozzleDiameter = SsMath.Clamp(Nozzle, 0.1, 2.0);
        s.gcodeFlavor = Math.Clamp(Flavor, 0, GCodeWriter.FlavorNames.Length - 1);
        s.filamentDiameter = Math.Max(0.5, FilamentDiameter);
        s.filamentDensity = Math.Max(0.5, FilamentDensity);
        s.nozzleTemp = NozzleTemp;
        s.nozzleTempFirstLayer = NozzleTempFirstLayer;
        s.bedTemp = BedTemp;
        s.bedTempFirstLayer = BedTempFirstLayer;
    }

    public JsonObject ToJson()
    {
        return new JsonObject
        {
            ["type"] = "printer-filament",
            ["version"] = Slicer.Version,
            ["name"] = Name,
            ["printer"] = Printer,
            ["bedX"] = BedX,
            ["bedY"] = BedY,
            ["bedZ"] = BedZ,
            ["nozzle"] = Nozzle,
            ["flavor"] = Flavor,
            ["flavorName"] = GCodeWriter.FlavorNames[Math.Clamp(Flavor, 0, GCodeWriter.FlavorNames.Length - 1)],
            ["filamentName"] = FilamentName,
            ["filamentDiameter"] = FilamentDiameter,
            ["filamentDensity"] = FilamentDensity,
            ["nozzleTemp"] = NozzleTemp,
            ["nozzleTempFirstLayer"] = NozzleTempFirstLayer,
            ["bedTemp"] = BedTemp,
            ["bedTempFirstLayer"] = BedTempFirstLayer,
        };
    }

    public static PrinterProfile? FromJson(JsonObject o)
    {
        if ((o["type"]?.GetValue<string>() ?? "printer-filament") != "printer-filament") return null;
        double D(string key, double def) => o[key] is JsonValue v && v.TryGetValue(out double d) ? d : def;
        string S(string key, string def) => o[key] is JsonValue v && v.TryGetValue(out string? s) && s != null ? s : def;
        var p = new PrinterProfile
        {
            Name = S("name", "Profile"),
            Printer = S("printer", ""),
            BedX = D("bedX", 370),
            BedY = D("bedY", 250),
            BedZ = D("bedZ", 270),
            Nozzle = D("nozzle", 0.4),
            Flavor = (int)Math.Round(D("flavor", 0)),
            FilamentName = S("filamentName", "PLA"),
            FilamentDiameter = D("filamentDiameter", 1.75),
            FilamentDensity = D("filamentDensity", 1.24),
            NozzleTemp = D("nozzleTemp", 210),
            NozzleTempFirstLayer = D("nozzleTempFirstLayer", 210),
            BedTemp = D("bedTemp", 60),
            BedTempFirstLayer = D("bedTempFirstLayer", 60),
        };
        if (p.Flavor < 0 || p.Flavor >= GCodeWriter.FlavorNames.Length) p.Flavor = 0;
        return p;
    }

    public bool Save(string path)
    {
        try
        {
            string? dir = Path.GetDirectoryName(Path.GetFullPath(path));
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            File.WriteAllText(path, ToJson().ToJsonString(new JsonSerializerOptions { WriteIndented = true }));
            return true;
        }
        catch (Exception)
        {
            return false;
        }
    }

    public static PrinterProfile? Load(string path)
    {
        try
        {
            return JsonNode.Parse(File.ReadAllText(path)) is JsonObject o ? FromJson(o) : null;
        }
        catch (Exception)
        {
            return null;
        }
    }
}

public static class ProfileStore
{
    /// <summary>Folder for saved printer/filament profiles: %APPDATA%/SlicerStudio/profiles (or the user's home).</summary>
    public static string DefaultDirectory()
    {
        string appData = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
        if (string.IsNullOrEmpty(appData)) appData = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        if (string.IsNullOrEmpty(appData)) appData = ".";
        return Path.Combine(appData, "SlicerStudio", "profiles");
    }

    public static string FileNameFor(string name)
    {
        var chars = name.Trim().ToCharArray();
        for (int i = 0; i < chars.Length; ++i)
            if (!char.IsLetterOrDigit(chars[i]) && chars[i] != '-' && chars[i] != '_' && chars[i] != ' ') chars[i] = '_';
        string s = new string(chars).Trim();
        if (s.Length == 0) s = "profile";
        return s + ".json";
    }

    public static bool Save(PrinterProfile profile, string directory, out string path)
    {
        Directory.CreateDirectory(directory);
        path = Path.Combine(directory, FileNameFor(profile.Name));
        return profile.Save(path);
    }

    public static List<PrinterProfile> LoadAll(string directory)
    {
        var list = new List<PrinterProfile>();
        if (!Directory.Exists(directory)) return list;
        foreach (string f in Directory.GetFiles(directory, "*.json"))
        {
            PrinterProfile? p = PrinterProfile.Load(f);
            if (p != null) list.Add(p);
        }
        list.Sort((a, b) => string.Compare(a.Name, b.Name, StringComparison.OrdinalIgnoreCase));
        return list;
    }

    /// <summary>Writes the built-in default profile (the owner's Duet 3 6HC printer) into a folder.</summary>
    public static bool EnsureDefaultProfile(string directory)
    {
        Directory.CreateDirectory(directory);
        string path = Path.Combine(directory, "Duet 3 6HC - 0.4 PLA.json");
        if (File.Exists(path)) return true;
        return DefaultProfile().Save(path);
    }

    public static PrinterProfile DefaultProfile()
    {
        var p = PrinterProfile.DefaultDuet();
        p.Name = "Duet 3 6HC - 0.4 PLA";
        return p;
    }
}
