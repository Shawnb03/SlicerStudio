// SlicerStudio - CPU core assignment: keep core 0 for Windows, pin slicing workers to the other cores
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CpuAffinity.hpp"

#include <algorithm>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ss {
namespace CpuAffinity {

namespace {
bool g_reserved = false;
std::string g_summary;
} // namespace

int totalCores() {
    unsigned n = std::thread::hardware_concurrency();
    return std::max(1, (int)n);
}

bool canPin() {
#ifdef _WIN32
    return totalCores() > 1;
#else
    return false;
#endif
}

int usableCores() {
    return canPin() ? totalCores() - 1 : totalCores();
}

std::string summary() {
    if (!g_summary.empty()) return g_summary;
#ifndef _WIN32
    return "CPU core pinning is Windows-only. " + std::to_string(totalCores()) + " logical core(s) seen.";
#else
    int tc = totalCores();
    if (tc <= 1) return "Only one logical core: core 0 is shared with Windows.";
    return "Core 0 stays with Windows. SlicerStudio uses core(s) 1-" + std::to_string(tc - 1) +
           " (" + std::to_string(usableCores()) + " core(s)).";
#endif
}

// Takes logical core 0 out of this process's affinity mask. Safe to call more than once.
std::string reserveSystemCore() {
    if (g_reserved) return summary();
    g_reserved = true;
#ifdef _WIN32
    if (totalCores() > 1) {
        DWORD_PTR procMask = 0, sysMask = 0;
        if (GetProcessAffinityMask(GetCurrentProcess(), &procMask, &sysMask)) {
            DWORD_PTR usable = procMask & ~(DWORD_PTR(1) << SystemCore);
            if (usable != 0 && usable != procMask)
                SetProcessAffinityMask(GetCurrentProcess(), usable);
        }
    }
    g_summary = summary();
    return g_summary;
#else
    return summary();
#endif
}

// Pins the calling thread to one usable logical core (1 .. totalCores-1).
int pinCurrentThread(int slot) {
#ifdef _WIN32
    int tc = totalCores();
    if (tc <= 1) return -1;
    int usable = tc - 1;
    int s = ((slot % usable) + usable) % usable;
    int core = 1 + s; // skip core 0
    if (core >= 63) return -1;
    DWORD_PTR bit = (DWORD_PTR)1 << core;
    if (SetThreadAffinityMask(GetCurrentThread(), bit) == 0) return -1;
    return core;
#else
    (void)slot;
    return -1;
#endif
}

} // namespace CpuAffinity
} // namespace ss
