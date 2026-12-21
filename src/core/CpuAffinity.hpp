// SlicerStudio - CPU core assignment: keep core 0 for Windows, pin slicing workers to the other cores
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <string>

namespace ss {

// Core layout helper. Logical core 0 is reserved for Windows (system interrupts, drivers, the
// desktop). SlicerStudio keeps its process off core 0 and pins slicing worker threads to the
// remaining cores so one core does not carry all the work.
namespace CpuAffinity {
int totalCores();
bool canPin();
constexpr int SystemCore = 0;
int usableCores();
std::string summary();
std::string reserveSystemCore();
// Pins the calling thread to one usable logical core. Returns the chosen core, or -1 when pinning is not available.
int pinCurrentThread(int slot);
} // namespace CpuAffinity

} // namespace ss
