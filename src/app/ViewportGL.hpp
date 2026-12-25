// SlicerStudio - 3D viewport rendered with OpenGL 2.0 (GLSL 1.20 shaders, VBOs): model view,
// toolpath preview, bed, picking, tools.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Geometry.hpp"
#include "Scene.hpp"
#include "Settings.hpp"
#include "Slicer.hpp"

#include <QColor>
#include <QImage>
#include <QPointF>
#include <QWidget>

#include <functional>
#include <memory>
#include <vector>

class QPainter;

namespace ssgui {

enum class ViewTool { Select, Move, Scale, Rotate, Mirror, Cut, Measure, PaintSupport, PaintSeam, PaintMaterial };
enum class ViewMode { Prepare, Preview };

struct VtxBatch;

class Viewport : public QWidget {
public:
    explicit Viewport(QWidget* parent = nullptr);
    ~Viewport() override;

    // Callbacks to the main window.
    std::function<void(int)> objectPicked;
    std::function<void()> objectMoved;
    std::function<void(const QString&)> measureChanged;
    std::function<void(const QString&)> cursorPosition;
    std::function<void()> paintStrokeStarting;
    std::function<void()> paintChanged;

    // Paint tool: true = support blocker stroke, false = support enforcer stroke.
    bool paintBlocker = false;
    double paintRadius = 2.5;
    // Tool number (0..15) used by the PaintMaterial tool.
    int materialTool = 1;

    void setObjects(std::vector<ss::SceneObject>* objects);
    // Marks the scene for a redraw (objects or settings changed without a setter call).
    void refresh();
    void setBed(ss::Vec3 bed);
    void setSelected(int index);
    ViewTool tool() const { return tool_; }
    ViewMode mode() const { return mode_; }
    void setTool(ViewTool t);
    // Overhang heatmap in Prepare mode: flatter downward faces turn from orange to red.
    void setOverhangHeat(bool on, double thresholdAngleDeg);
    void setMode(ViewMode m);
    void setPreview(const ss::SliceResult* result, const ss::Settings& settings);
    void clearPreview();
    void setCurrentLayer(int layer, int moveLimit = -1);
    void setShowModelInPreview(bool v);
    // Scales the preview toolpath line thickness (1.0 = default).
    void setLayerLineScale(double scale);
    void setFeatureVisible(ss::Feature f, bool v);
    // Machine simulation: shows a toolhead marker at the given tool position.
    void setToolhead(bool visible, const ss::Vec3& pos);

    void clearMeasure();
    void resetView();
    void frameBounds(const ss::Aabb& b);
    void viewIso();
    void viewTop();
    void viewFront();
    void viewRight();
    bool project(const ss::Vec3& world, QPointF& screen) const;

    static QColor featureColor(ss::Feature f);

    // Renders the viewport into an offscreen image with an OpenGL 2.0 context (EGL surfaceless
    // on Linux, Qt offscreen surface where available). Used by --screenshot and --self-test.
    // Returns a null image when no OpenGL 2.0 context can be created.
    QImage renderOffscreenGL(int logicalW, int logicalH, double dpr = 1.0);

    // Paints the 2D overlay (PREPARE/PREVIEW badge, hints, axis letters, measure label) in
    // logical coordinates.
    void paintOverlay(QPainter& p, int w, int h) const;

protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;

private:
    struct GLCtx;
    class GLView;

    // OpenGL 2.0 widget callbacks (called by the inner QOpenGLWidget on desktop platforms).
    void initGLWidget();
    void paintGLWidget();
    void resizeGLWidget(int w, int h);
    void updateCameraBasis();
    void computeViewProj(float out[16], double w, double h) const;
    bool projectWith(const ss::Vec3& world, double w, double h, QPointF& screen) const;
    void screenToRay(const QPointF& pos, ss::Vec3& origin, ss::Vec3& dir) const;
    bool pickPoint(const QPointF& pos, ss::Vec3& hit) const;
    bool pickObjectSurface(const QPointF& pos, int& index, ss::Vec3& hitPoint) const;
    bool pickPaintSurface(const QPointF& pos, ss::Vec3& hit) const;
    void paintAt(const QPointF& pos);
    void buildBatches(std::vector<VtxBatch>& out, bool includeCompleted = true) const;
    void markDirty();
    // Requests a repaint of the GL widget (desktop) and of the fallback widget.
    void redraw();

    std::vector<ss::SceneObject>* objects_ = nullptr;
    int selected_ = -1;
    ViewTool tool_ = ViewTool::Select;
    ViewMode mode_ = ViewMode::Prepare;

    ss::Vec3 bed_{370, 250, 270};
    ss::Vec3 target_{0, 0, 20};
    double yaw_ = -55.0;
    double pitch_ = 27.0;
    double distance_ = 360.0;
    static constexpr double kFov = 32.0;
    // camera basis
    ss::Vec3 eye_, fwd_, right_, up_;

    const ss::SliceResult* preview_ = nullptr;
    ss::Settings previewSettings_;
    int currentLayer_ = -1;
    int moveLimit_ = -1;
    bool showModelInPreview_ = false;
    double layerLineScale_ = 1.0;
    bool featureVisible_[ss::FEATURE_COUNT];
    int lastLayerCount_ = -1;
    int lastMoveCount_ = -1;

    bool overhangHeat_ = false;
    double heatAngle_ = 45.0;

    // mouse state
    bool pressed_ = false;
    bool dragging_ = false;
    bool dragOrbit_ = false;
    bool dragPan_ = false;
    bool dragObject_ = false;
    QPointF pressPos_, lastPos_;
    double dragPlaneZ_ = 0;
    ss::Vec2 dragStartHit_;
    ss::Vec3 dragStartObjPos_;

    bool painting_ = false;
    ss::SupportPaint* paintStroke_ = nullptr;
    ss::MaterialPaint* materialStroke_ = nullptr;
    bool paintHover_ = false;
    ss::Vec3 paintHoverWorld_;
    bool toolheadVisible_ = false;
    ss::Vec3 toolheadPos_;

    std::vector<ss::Vec3> measure_;

    // View size in logical units used by project()/overlay. Equal to the widget size, except
    // during offscreen rendering.
    mutable double viewW_ = 0, viewH_ = 0;
    double savedViewW_ = 0, savedViewH_ = 0;

    bool dirty_ = true;
    bool previewCacheDirty_ = true;
    int batchesLayer_ = -1;
    int batchesLimit_ = -1;
    const ss::SliceResult* batchesPreview_ = nullptr;

    std::unique_ptr<GLCtx> glctx_;
    GLView* glView_ = nullptr;
};

} // namespace ssgui
