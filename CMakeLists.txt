cmake_minimum_required(VERSION 3.20)
project(SlicerStudio VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Threads REQUIRED)

if(WIN32)
  # Keep std::min / std::max usable when Windows headers pull in the min/max macros.
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# --- third-party ---
add_library(clipper2 STATIC
  third_party/clipper2/src/clipper.engine.cpp
  third_party/clipper2/src/clipper.offset.cpp
  third_party/clipper2/src/clipper.rectclip.cpp
  third_party/clipper2/src/clipper.triangulation.cpp)
target_include_directories(clipper2 PUBLIC third_party/clipper2/include)
target_compile_definitions(clipper2 PUBLIC CLIPPER2_64)

add_library(miniz STATIC third_party/miniz/miniz.c)
target_include_directories(miniz PUBLIC third_party/miniz)

add_library(tinyxml2 STATIC third_party/tinyxml2/tinyxml2.cpp)
target_include_directories(tinyxml2 PUBLIC third_party/tinyxml2)

# --- core engine ---
add_library(slicerstudio_core STATIC
  src/core/Polygons.cpp
  src/core/Settings.cpp
  src/core/SettingsDefs.cpp
  src/core/Scene.cpp
  src/core/Mesh.cpp
  src/core/MeshIo.cpp
  src/core/MeshRepair.cpp
  src/core/Supports.cpp
  src/core/Slicer.cpp
  src/core/GCode.cpp
  src/core/Profiles.cpp
  src/core/Arranger.cpp
  src/core/Calibration.cpp
  src/core/CpuAffinity.cpp
  src/core/DuetClient.cpp
  src/core/GCode3mf.cpp
  src/core/MeshTools.cpp
  src/core/TextEmboss.cpp
  src/core/PrusaEngine.cpp
  src/core/WorkSession.cpp
  src/core/WorkSession.Project.cpp)
target_include_directories(slicerstudio_core PUBLIC src/core third_party/nlohmann third_party/httplib)
target_link_libraries(slicerstudio_core PUBLIC clipper2 miniz tinyxml2 Threads::Threads)

if(WIN32)
  target_link_libraries(slicerstudio_core PUBLIC psapi)
endif()

# --- tests ---
add_executable(SlicerStudioCoreTests tests/core_tests/main.cpp)
target_link_libraries(SlicerStudioCoreTests PRIVATE slicerstudio_core)

# --- app ---
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/main.cpp)
  set(APP_SOURCES src/app/main.cpp)
  # The desktop GUI uses Qt 6 Widgets; the 3D viewport uses an OpenGL 2.0 engine.
  find_package(Qt6 QUIET COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)
  if(Qt6_FOUND)
    list(APPEND APP_SOURCES
      src/app/AppStyle.cpp
      src/app/Icons.cpp
      src/app/SettingsView.cpp
      src/app/Dialogs.cpp
      src/app/DuetWindow.cpp
      src/app/PrinterProfileWindow.cpp
      src/app/Layouts.cpp
      src/app/GL2Api.cpp
      src/app/ViewportGL.cpp
      src/app/MainWindow.cpp)
  else()
    message(STATUS "Qt6 not found: building the CLI only (no desktop GUI).")
  endif()
  add_executable(SlicerStudio ${APP_SOURCES})
  target_include_directories(SlicerStudio PRIVATE src/app)
  target_link_libraries(SlicerStudio PRIVATE slicerstudio_core)
  target_compile_definitions(SlicerStudio PRIVATE SLICERSTUDIO_VERSION="${PROJECT_VERSION}")
  if(Qt6_FOUND)
    target_compile_definitions(SlicerStudio PRIVATE SLICERSTUDIO_HAVE_QT=1)
    target_link_libraries(SlicerStudio PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets)
    if(WIN32)
      # Build a GUI-subsystem executable so no extra console window opens on start.
      # Qt's entry-point library supplies WinMain and calls main().
      set_target_properties(SlicerStudio PROPERTIES WIN32_EXECUTABLE TRUE)
      if(TARGET Qt6::EntryPointPrivate)
        target_link_libraries(SlicerStudio PRIVATE Qt6::EntryPointPrivate)
      elseif(TARGET Qt6::EntryPoint)
        target_link_libraries(SlicerStudio PRIVATE Qt6::EntryPoint)
      endif()
    endif()
    if(UNIX AND NOT APPLE)
      target_link_libraries(SlicerStudio PRIVATE dl)
    endif()
  endif()
endif()
