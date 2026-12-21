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
    // ---------------------------------------------------------------------------------------

    public string BuildGcode()
    {
        if (!HasResult || Result == null) SliceAll();
        if (Result == null) return "";
        return GCodeWriter.WriteGcode(Result, ActiveProcessObj.Settings, VisibleModelNames(), ActiveProcessObj);
    }

    public bool ExportGcode(string path)
    {
        LastError = "";
        if (!HasResult || Result == null)
        {
            if (!SliceAll()) return false;
        }
        try
        {
            File.WriteAllText(path, BuildGcode());
        }
        catch (Exception)
        {
            LastError = $"Cannot write {path}";
            return false;
        }
        // Post-processing script: an external command that runs after the G-code file is saved.
        string post = ActiveProcessObj.Scripts.PostProcess;
        if (!string.IsNullOrWhiteSpace(post))
        {
            string err = RunPostProcess(post, path, ActiveProcessObj.Settings, VisibleModelNames());
            if (err.Length > 0) LastError = "Post-processing failed: " + err;
        }
        return true;
    }

    /// <summary>Runs the post-processing command. {file} (or the argument) is the saved G-code path.</summary>
    public static string RunPostProcess(string script, string gcodePath, Settings s, string modelName)
    {
        try
        {
            string quoted = "\"" + gcodePath + "\"";
            string cmd = script.Contains("{file}", StringComparison.Ordinal)
                ? GCodeWriter.ApplyScript(script, s, modelName, 0, 0.0, gcodePath)
                : GCodeWriter.ApplyScript(script, s, modelName, 0, 0.0, gcodePath) + " " + quoted;
            var psi = new System.Diagnostics.ProcessStartInfo
            {
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardError = true,
                RedirectStandardOutput = true,
            };
            if (OperatingSystem.IsWindows())
            {
                psi.FileName = "cmd.exe";
                psi.ArgumentList.Add("/c");
                psi.ArgumentList.Add(cmd);
            }
            else
            {
                psi.FileName = "/bin/sh";
                psi.ArgumentList.Add("-c");
                psi.ArgumentList.Add(cmd);
            }
            using System.Diagnostics.Process? p = System.Diagnostics.Process.Start(psi);
            if (p == null) return "cannot start the command";
            string err = p.StandardError.ReadToEnd();
            p.WaitForExit(60000);
            return p.ExitCode == 0 ? "" : ($"exit code {p.ExitCode} {err}").Trim();
        }
        catch (Exception ex)
        {
            return ex.Message;
        }
    }
}
