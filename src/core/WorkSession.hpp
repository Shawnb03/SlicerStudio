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
    // Adds a mesh as a new model object, centred and resting on the bed.
    SceneObject* addMeshObject(const Mesh& mesh, const std::string& name);
    std::string repairObject(SceneObject& o);
    // Rotates the object so the chosen face rests on the bed.
    bool placeOnFace(SceneObject& o, int faceIndex);
    // Reduces the triangle count by vertex clustering (ratio 0.05..1.0).
    bool reduceObject(SceneObject& o, double ratio);
    // Cuts the object with a free-form plane (world coordinates). Optionally keeps both parts
    // and adds separate alignment dowel pin objects across the cut.
    bool cutObject(SceneObject& o, Vec3 planePointWorld, Vec3 planeNormalWorld, bool keepPositive,
        bool keepBoth, bool addDowels, double dowelDiameter = 6.0, double dowelLength = 12.0);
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
    // Exports the G-code inside a .gcode.3mf archive (Orca/Bambu style).
    bool exportGcode3mf(const std::string& path);
    // Runs the post-processing command. {file} (or the argument) is the saved G-code path.
    static std::string runPostProcess(const std::string& script, const std::string& gcodePath, const Settings& s, const std::string& modelName);

    // Project files
    bool saveProject(const std::string& path);
    bool openProject(const std::string& path);

    // Application configuration file: processes and the active process (no models).
    bool saveConfig(const std::string& path);
    bool loadConfig(const std::string& path);
};

} // namespace ss
