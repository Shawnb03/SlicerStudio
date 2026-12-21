// SlicerStudio - CPU core assignment: keep core 0 for Windows, pin slicing workers to the other cores
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;

namespace SlicerStudio.Core;

/// <summary>
/// Core layout helper. Logical core 0 is reserved for Windows (system interrupts, drivers, the
/// desktop). SlicerStudio keeps its process off core 0 and pins slicing worker threads to the
/// remaining cores so one core does not carry all the work.
/// </summary>
public static class CpuAffinity
{
    [DllImport("kernel32.dll")]
    private static extern IntPtr GetCurrentThread();

    [DllImport("kernel32.dll")]
    private static extern UIntPtr SetThreadAffinityMask(IntPtr hThread, UIntPtr dwThreadAffinityMask);

    private static bool _reserved;
    private static string _summary = "";

    public static int TotalCores => Math.Max(1, Environment.ProcessorCount);

    /// <summary>True when the process can choose CPU cores (Windows with more than one core).</summary>
    public static bool CanPin => OperatingSystem.IsWindows() && TotalCores > 1;

    /// <summary>Logical core 0 stays with Windows.</summary>
    public const int SystemCore = 0;

    /// <summary>Number of cores left for SlicerStudio (all cores except core 0 when pinning is possible).</summary>
    public static int UsableCores => CanPin ? TotalCores - 1 : TotalCores;

    public static string Summary
    {
        get
        {
            if (!string.IsNullOrEmpty(_summary)) return _summary;
            if (!OperatingSystem.IsWindows())
                return "CPU core pinning is Windows-only. " + TotalCores + " logical core(s) seen.";
            if (TotalCores <= 1)
                return "Only one logical core: core 0 is shared with Windows.";
            return "Core 0 stays with Windows. SlicerStudio uses core(s) 1-" + (TotalCores - 1) + " (" + UsableCores + " core(s)).";
        }
    }

    /// <summary>
    /// Takes logical core 0 out of this process's affinity mask, so Windows keeps core 0 for
    /// itself and the app is scheduled on the other cores. Safe to call more than once.
    /// </summary>
    public static string ReserveSystemCore()
    {
        if (_reserved) return Summary;
        _reserved = true;
        if (!OperatingSystem.IsWindows() || TotalCores <= 1) return Summary;
        try
        {
            using System.Diagnostics.Process p = System.Diagnostics.Process.GetCurrentProcess();
            long mask = p.ProcessorAffinity.ToInt64();
            long usable = mask & ~(1L << SystemCore);
            if (usable != 0 && usable != mask)
                p.ProcessorAffinity = new IntPtr(usable);
        }
        catch (Exception)
        {
            // The process keeps its default mask when Windows refuses the change.
        }
        _summary = Summary;
        return _summary;
    }

    /// <summary>
    /// Pins the calling thread to one usable logical core (1 .. TotalCores-1). The slot spreads
    /// parallel work over the cores. Returns the chosen core, or -1 when pinning is not available.
    /// Call this only on worker threads, never on the UI thread.
    /// </summary>
    public static int PinCurrentThread(int slot)
    {
        if (!OperatingSystem.IsWindows() || TotalCores <= 1) return -1;
        int usable = TotalCores - 1;
        int s = ((slot % usable) + usable) % usable;
        int core = 1 + s; // skip core 0
        if (core >= 63) return -1;
        try
        {
            ulong bit = 1UL << core;
            SetThreadAffinityMask(GetCurrentThread(), new UIntPtr(bit));
            return core;
        }
        catch (Exception)
        {
            return -1;
        }
    }
}
