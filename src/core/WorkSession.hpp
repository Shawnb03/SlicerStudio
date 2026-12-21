// SlicerStudio - application work session (models, modifiers, processes, plates, slicing, project files)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Arranger.hpp"
#include "GCode.hpp"
#include "Profiles.hpp"
#include "Scene.hpp"
#include "Slicer.hpp"

#include <optional>
#include <string>
#include <vector>

namespace ss {

struct SessionSnapshot {
    std::vector<SceneObject> objects;
    std::vector<Process> processes;
    int activeProcess = 0;
    int plateCount = 1;
    int activePlate = 0;
    std::string projectPath;
    bool modified = false;
};

// UI-free state and actions of one SlicerStudio session: models, processes, multi-plate
// projects, slicing and project files. The GUI and the automated tests both use this class.
class WorkSession {
public:
    std::vector<SceneObject> objects;
    std::vector<Process> processes = StarterProcesses::defaultProcesses();
    int activeProcess = 0;
    std::string projectPath;
    bool modified = false;
    int plateCount = 1;
    int activePlate = 0;
    std::optional<SliceResult> result;
    std::string lastError;

    bool hasResult() const { return result.has_value() && result->ok; }
    int layerCount() const { return result ? (int)result->layers.size() : 0; }
    Process& activeProcessObj();
    const Process& activeProcessObj() const;
    Process& processFor(SceneObject& obj);

    void newProject();

    // Undo / redo snapshots
    SessionSnapshot snapshot() const;
    void restore(const SessionSnapshot& s);

    // Plates
    void setActivePlate(int plate);
    int addPlate();
    bool removeLastPlate();
    void moveObjectToPlate(SceneObject& o, int plate);

    // Models
    SceneObject* loadModel(const std::string& path, bool repair = false);
    std::string repairObject(SceneObject& o);
    ModifierVolume* addModifier(SceneObject& parent, const std::string& meshPath, ModifierKind kind);

    // Slicing
    bool sliceAll();
    std::string slicingSummary() const;
    std::string visibleModelNames() const;

    // Arrange and printer profiles
    std::vector<Arranger::Placement> arrangeObjects(double gap = 5.0);
    void applyPrinterProfile(const PrinterProfile& profile);

    // G-code
    std::string buildGcode();
    bool exportGcode(const std::string& path);
    // Runs the post-processing command. {file} (or the argument) is the saved G-code path.
    static std::string runPostProcess(const std::string& script, const std::string& gcodePath, const Settings& s, const std::string& modelName);

    // Project files
    bool saveProject(const std::string& path);
    bool openProject(const std::string& path);
};

} // namespace ss
