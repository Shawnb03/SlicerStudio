// SlicerStudio - G-code writer (Duet RRF 3, Marlin 2, Klipper, Smoothieware, Repetier, OctoPrint)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "GCode.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

namespace ss {
namespace GCodeWriter {

const std::vector<std::string> FlavorNames = {
    "Duet RRF 3", "Marlin 2", "Klipper", "Smoothieware", "Repetier", "OctoPrint"};

namespace {

std::string fmt(const char* f, double v) {
    char buf[128];
    std::snprintf(buf, sizeof buf, f, v);
    return std::string(buf);
}

bool isBlank(const std::string& s) {
    for (unsigned char c : s)
        if (!std::isspace(c)) return false;
    return true;
}

std::string replaceAll(std::string text, const std::string& from, const std::string& to) {
    if (from.empty()) return text;
    size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

std::string trimRight(const std::string& s) {
    size_t e = s.size();
    while (e > 0 && std::isspace((unsigned char)s[e - 1])) --e;
    return s.substr(0, e);
}

std::string shaperName(int idx) {
    static const char* names[] = {"mzv", "zv", "zvd", "ei", "2hump_ei", "3hump_ei"};
    if (idx < 0 || idx > 5) idx = 2;
    return names[idx];
}

// Settings of one tool. Tool 0 uses the main filament/nozzle settings; tools 1..15 use
// the per-tool extruder list (Settings::extruders).
struct ToolInfo {
    double nozzle = 0.4;
    double filamentDiameter = 1.75;
    double filamentDensity = 1.24;
    double nozzleTemp = 210;
    double nozzleTempFirstLayer = 210;
};

ToolInfo toolInfo(const Settings& s, int tool) {
    ToolInfo t;
    if (tool <= 0) {
        t.nozzle = (double)s.nozzleDiameter;
        t.filamentDiameter = (double)s.filamentDiameter;
        t.filamentDensity = (double)s.filamentDensity;
        t.nozzleTemp = (double)s.nozzleTemp;
        t.nozzleTempFirstLayer = (double)s.nozzleTempFirstLayer;
        return t;
    }
    if (tool < (int)s.extruders.size()) {
        const Extruder& e = s.extruders[(size_t)tool];
        t.nozzle = e.nozzle;
        t.filamentDiameter = e.filamentDiameter;
        t.filamentDensity = e.filamentDensity;
        t.nozzleTemp = e.nozzleTemp;
        t.nozzleTempFirstLayer = e.nozzleTempFirstLayer;
    }
    return t;
}

} // namespace

std::string flavorName(const Settings& s) {
    int i = (int)std::llround((double)s.gcodeFlavor);
    return i >= 0 && i < (int)FlavorNames.size() ? FlavorNames[i] : FlavorNames[0];
}

std::string fanOnCommand(const Settings& s) {
    int f = (int)std::llround((double)s.gcodeFlavor);
    std::string pct = fmt("%.2f", Math::clamp((double)s.fanSpeed, 0.0, 100.0) / 100.0);
    if (f == 0) return "M106 P0 S" + pct + " ; part cooling fan";
    if (f == 3) return "M106 S" + pct + " ; part cooling fan";
    return "M106 S" + fmt("%.0f", Math::clamp((double)s.fanSpeed, 0.0, 100.0) * 2.55) + " ; part cooling fan";
}

std::string applyScript(const std::string& script, const Settings& s, const std::string& modelName,
    int layer, double z, const std::string& file) {
    if (script.empty()) return "";
    std::string text = script;
    text = replaceAll(text, "{nozzleTempFirstLayer}", fmt("%.0f", (double)s.nozzleTempFirstLayer));
    text = replaceAll(text, "{nozzleTemp}", fmt("%.0f", (double)s.nozzleTemp));
    text = replaceAll(text, "{bedTempFirstLayer}", fmt("%.0f", (double)s.bedTempFirstLayer));
    text = replaceAll(text, "{bedTemp}", fmt("%.0f", (double)s.bedTemp));
    text = replaceAll(text, "{fanSpeed}", fmt("%.0f", Math::clamp((double)s.fanSpeed, 0.0, 100.0)));
    text = replaceAll(text, "{layerHeight}", fmt("%.2f", (double)s.layerHeight));
    text = replaceAll(text, "{model}", modelName);
    text = replaceAll(text, "{layer}", std::to_string(layer));
    text = replaceAll(text, "{z}", fmt("%.3f", z));
    text = replaceAll(text, "{file}", file);
    text = replaceAll(text, "\r\n", "\n");
    std::string out;
    out.reserve(text.size());
    for (char c : text) out += c == '\r' ? '\n' : c;
    return out;
}

std::string writeGcode(const SliceResult& result, const Settings& s, const std::string& modelName,
    const Process* process) {
    std::string sb;
    sb.reserve(result.moves.size() * 28 + 2048);
    auto line = [&sb](const std::string& l) {
        sb += l;
        sb += '\n';
    };

    ProcessScripts emptyScripts;
    const ProcessScripts& scripts = process ? process->scripts : emptyScripts;

    auto emitScript = [&](const std::string& script, int layer = 0, double z = 0.0) {
        std::string expanded = applyScript(script, s, modelName, layer, z, "");
        if (isBlank(expanded)) return;
        size_t start = 0;
        while (true) {
            size_t nl = expanded.find('\n', start);
            std::string raw = nl == std::string::npos ? expanded.substr(start) : expanded.substr(start, nl - start);
            line(trimRight(raw));
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
    };

    bool fanEnabled = s.getBool("fanEnabled");
    int flavor = (int)std::llround((double)s.gcodeFlavor);
    double bedT = (double)s.bedTempFirstLayer, nozT = (double)s.nozzleTempFirstLayer;
    // Tools used by this print (at least tool 0).
    std::vector<int> usedTools{0};
    for (const auto& m : result.moves) {
        if (m.tool >= 0 && m.tool < 16 && std::find(usedTools.begin(), usedTools.end(), m.tool) == usedTools.end())
            usedTools.push_back(m.tool);
    }
    std::sort(usedTools.begin(), usedTools.end());
    line(std::string("; generated by SlicerStudio ") + Slicer::VERSION);
    line("; model: " + modelName);
    line("; g-code flavour: " + flavorName(s) + " (relative extrusion, M83)");
    {
        char buf[256];
        std::snprintf(buf, sizeof buf, "; layer height: %.2f mm, infill: %.0f%%, supports: %s%s",
            (double)s.layerHeight, (double)s.infillDensity,
            s.getBool("supportEnabled") ? Supports::supportTypeName(s).c_str() : "none",
            s.getBool("zContourEnabled") ? ", Z-axis contouring: on" : "");
        line(buf);
    }
    line("; layers: " + std::to_string(result.stats.layers) + ", moves: " + std::to_string(result.stats.moves));
    line("; filament: " + Slicer::formatFilament(result.stats.filamentMm) + " (" + fmt("%.1f", result.stats.filamentGrams) + " g)");
    line("; estimated print time: " + Slicer::formatDuration(result.stats.timeSeconds));
    line("; part cooling fan: " + (fanEnabled ? fmt("%.0f", (double)s.fanSpeed) + "%" : std::string("off")));
    line(";");

    if (!isBlank(scripts.start)) {
        emitScript(scripts.start);
    } else {
        line("G21 ; millimetres");
        line("G90 ; absolute coordinates");
        line("M83 ; relative extrusion");
        line("M140 S" + fmt("%.0f", bedT) + " ; set bed temperature");
        for (int t : usedTools) {
            ToolInfo ti = toolInfo(s, t);
            if (flavor == 0) {
                // Duet RRF 3: tool temperatures use G10/T0 and M116 (M104/M109 are deprecated).
                line("G10 P" + std::to_string(t) + " R" + fmt("%.0f", ti.nozzleTempFirstLayer) +
                     " S" + fmt("%.0f", ti.nozzleTempFirstLayer) + " ; set tool " + std::to_string(t) + " temperature");
            } else if (t == 0) {
                line("M104 S" + fmt("%.0f", ti.nozzleTempFirstLayer) + " ; set nozzle temperature");
            } else {
                line("M104 T" + std::to_string(t) + " S" + fmt("%.0f", ti.nozzleTempFirstLayer) +
                     " ; set tool " + std::to_string(t) + " temperature");
            }
        }
        line("G28 ; home all axes");
        if (flavor == 0) {
            line("T0 ; select tool 0");
            line("G10 P0 R" + fmt("%.0f", nozT) + " S" + fmt("%.0f", nozT) + " ; tool 0 active temperature");
            line("M190 S" + fmt("%.0f", bedT) + " ; wait for bed");
            line(usedTools.size() == 1 ? "M116 ; wait for tool 0 temperature" : "M116 ; wait for tool temperatures");
        } else {
            line("M190 S" + fmt("%.0f", bedT) + " ; wait for bed");
            line("M104 S" + fmt("%.0f", nozT) + " ; set nozzle temperature");
            line("M109 S" + fmt("%.0f", nozT) + " ; wait for nozzle");
        }
        line("G92 E0 ; reset extruder");
        line("M107 ; fan off");
        // Pressure advance (linear advance).
        double pa = (double)s.pressureAdvance;
        if (pa > 1e-9) {
            if (flavor == 2) {
                line("SET_PRESSURE_ADVANCE ADVANCE=" + fmt("%.3f", pa) + " ; pressure advance");
            } else if (flavor == 1 || flavor == 4 || flavor == 5) {
                line("M900 K" + fmt("%.3f", pa) + " ; pressure advance");
            } else {
                line("M572 D0 S" + fmt("%.3f", pa) + " ; pressure advance");
            }
        }
        // Input shaping (resonance compensation).
        if (s.getBool("inputShapingEnabled")) {
            int st = (int)Math::clamp(std::nearbyint((double)s.inputShapingType), 0.0, 5.0);
            std::string sn = shaperName(st);
            std::string fx = fmt("%.1f", (double)s.inputShapingFreqX);
            std::string fy = fmt("%.1f", (double)s.inputShapingFreqY);
            if (flavor == 2) {
                line("SET_INPUT_SHAPER SHAPER_TYPE=" + sn + " SHAPER_FREQ_X=" + fx + " SHAPER_FREQ_Y=" + fy + " ; input shaping");
            } else if (flavor == 1) {
                line("M593 F" + fx + " ; input shaping");
            } else {
                line("M593 P\"" + sn + "\" F" + fx + " ; input shaping");
            }
        }
    }
    // Initial tool selection (tool 0). Runs once after the start script.
    emitScript(scripts.toolChange);

    // The slicer uses the bed centre as X0 Y0. Printers expect X0 Y0 at the front-left corner.
    double offsetX = (double)s.bedSizeX * 0.5, offsetY = (double)s.bedSizeY * 0.5;
    double curZ = 0.0;
    int lastLayer = -1;
    int lastFeature = -1;
    int curTool = 0;
    double prevLayerZ = 0.0;

    for (const auto& m : result.moves) {
        // Layer change comments.
        if (m.layer != lastLayer) {
            lastLayer = m.layer;
            double zTop = m.to.z, h = 0.0;
            if (m.layer >= 0 && m.layer < (int)result.layers.size()) {
                zTop = result.layers[m.layer].z;
                h = result.layers[m.layer].height;
            }
            line(";LAYER_CHANGE");
            line(";Z:" + fmt("%.3f", zTop));
            line(";HEIGHT:" + fmt("%.3f", h));
            line(";LAYER:" + std::to_string(m.layer));
            // Temperature changes between first and later layers.
            double wantBed = m.layer == 0 ? (double)s.bedTempFirstLayer : (double)s.bedTemp;
            if (m.layer == 1) {
                for (int t : usedTools) {
                    ToolInfo ti = toolInfo(s, t);
                    if (flavor == 0) {
                        line("G10 P" + std::to_string(t) + " R" + fmt("%.0f", ti.nozzleTemp) +
                             " S" + fmt("%.0f", ti.nozzleTemp) + " ; tool " + std::to_string(t) + " temperature for upper layers");
                    } else if (t == 0) {
                        line("M104 S" + fmt("%.0f", ti.nozzleTemp) + " ; nozzle temperature for upper layers");
                    } else {
                        line("M104 T" + std::to_string(t) + " S" + fmt("%.0f", ti.nozzleTemp) +
                             " ; tool " + std::to_string(t) + " temperature for upper layers");
                    }
                }
                line("M140 S" + fmt("%.0f", wantBed) + " ; bed temperature for upper layers");
            }
            // Fan control. Off = no M106 command at all (fanEnabled is false).
            int fanOffLayers = (int)(double)s.fanOffFirstLayers;
            if (fanEnabled && m.layer == fanOffLayers) line(fanOnCommand(s));
            if (!fanEnabled && m.layer == fanOffLayers) line("M107 ; part cooling fan off");
            // Process change script: runs on the first layer above every Z-range start.
            if (process != nullptr && !isBlank(scripts.processChange)) {
                for (const auto& r : process->zRanges) {
                    double start = std::min(r.startZ, r.endZ);
                    if (start > 1e-3 && prevLayerZ < start - 1e-9 && zTop >= start - 1e-9) {
                        line(";PROCESS_CHANGE");
                        emitScript(scripts.processChange, m.layer, zTop);
                    }
                }
            }
            // Layer change script.
            if (!isBlank(scripts.layerChange)) {
                line(";SCRIPT layer change");
                emitScript(scripts.layerChange, m.layer, zTop);
            }
            prevLayerZ = zTop;
        }
        // Multi-extruder / multi-material tool changes.
        if (m.tool != curTool) {
            int nt = m.tool;
            ToolInfo ti = toolInfo(s, nt);
            line(";TOOL_CHANGE");
            line("T" + std::to_string(nt) + " ; select tool " + std::to_string(nt));
            if (flavor == 0) {
                line("G10 P" + std::to_string(nt) + " R" + fmt("%.0f", ti.nozzleTemp) +
                     " S" + fmt("%.0f", ti.nozzleTemp) + " ; set tool " + std::to_string(nt) + " temperature");
                line("M116 ; wait for tool temperatures");
            } else {
                line("M104 T" + std::to_string(nt) + " S" + fmt("%.0f", ti.nozzleTemp) +
                     " ; set tool " + std::to_string(nt) + " temperature");
            }
            curTool = nt;
            line("G92 E0 ; reset extruder");
            if (!isBlank(scripts.toolChange)) {
                line(";SCRIPT tool change");
                emitScript(scripts.toolChange, m.layer, curZ);
            }
        }
        if ((int)m.feature != lastFeature) {
            lastFeature = (int)m.feature;
            line(";TYPE:" + SettingsTable::featureName(m.feature));
        }

        double dx = m.to.x - m.from.x, dy = m.to.y - m.from.y;
        double xyDist = std::sqrt(dx * dx + dy * dy);
        double dz = m.to.z - m.from.z;
        if (std::abs(m.to.z - curZ) > 1e-9 && std::abs(dz) > 1e-9) {
            // Pure Z move (layer change or Z hop).
            if (std::abs(m.from.z - curZ) > 1e-9) {
                line("G1 Z" + fmt("%.3f", m.from.z) + " F" + fmt("%.0f", (double)s.travelSpeed * 60.0));
                curZ = m.from.z;
            }
            if (xyDist < 1e-9) {
                line("G1 Z" + fmt("%.3f", m.to.z) + " F" + fmt("%.0f", (double)s.travelSpeed * 60.0));
                curZ = m.to.z;
            }
        }
        if (xyDist > 1e-9) {
            if (std::abs(m.to.z - curZ) > 1e-9) {
                line("G1 Z" + fmt("%.3f", m.to.z) + " F" +
                     fmt("%.0f", std::max((double)s.travelSpeed, (double)s.perimeterSpeed) * 60.0));
                curZ = m.to.z;
            }
            if (m.extrusion > 0.0) {
                line("G1 X" + fmt("%.3f", m.to.x + offsetX) + " Y" + fmt("%.3f", m.to.y + offsetY) + " E" + fmt("%.5f", m.extrusion) +
                     " F" + fmt("%.0f", m.speed * 60.0));
            } else {
                line("G1 X" + fmt("%.3f", m.to.x + offsetX) + " Y" + fmt("%.3f", m.to.y + offsetY) + " F" + fmt("%.0f", m.speed * 60.0));
            }
        } else if (std::abs(m.extrusion) > 1e-9) {
            line("G1 E" + fmt("%.5f", m.extrusion) + " F" + fmt("%.0f", m.speed * 60.0));
            // Retraction script: runs after every retract move (negative extrusion).
            if (m.extrusion < -1e-9 && !isBlank(scripts.retraction)) {
                line(";SCRIPT retraction");
                emitScript(scripts.retraction, m.layer, curZ);
            }
        }
    }

    // End G-code.
    line(";END");
    if (!isBlank(scripts.end)) {
        emitScript(scripts.end, lastLayer, curZ);
    } else {
        line("M104 S0 ; turn off nozzle");
        for (int t : usedTools) {
            if (t <= 0) continue;
            if (flavor == 0) line("G10 P" + std::to_string(t) + " S0 R0 ; turn off tool " + std::to_string(t));
            else line("M104 T" + std::to_string(t) + " S0 ; turn off tool " + std::to_string(t));
        }
        line("M140 S0 ; turn off bed");
        line("M107 ; fan off");
        line("G1 Z" + fmt("%.3f", std::min((double)s.bedSizeZ, curZ + 5.0)) + " F600 ; lift nozzle");
        line("G28 X Y ; home X and Y");
        line("M84 ; disable motors");
    }
    return sb;
}

} // namespace GCodeWriter
} // namespace ss
