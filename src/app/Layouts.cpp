// SlicerStudio - layout comparison view: Simplify3D 6.0, PrusaSlicer, OrcaSlicer and SlicerStudio side by side
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Layouts.hpp"

#include "AppStyle.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWidget>

#include <string>
#include <vector>

namespace {

struct Box {
    double l = 0, t = 0, w = 0, h = 0;
    QColor c;
    QString label;
};

struct LayoutSpec {
    QString title;
    QString style;
    std::vector<Box> boxes;
    std::vector<QString> facts;
    QString mapping;
};

class SchematicWidget : public QWidget {
public:
    explicit SchematicWidget(std::vector<Box> boxes) : boxes_(std::move(boxes)) {
        setFixedSize(240, 240);
        setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor(0x1a, 0x1d, 0x24));
        QFont f = p.font();
        f.setPointSizeF(6.0);
        p.setFont(f);
        for (const Box& b : boxes_) {
            QRectF r(b.l, b.t, b.w, b.h);
            p.setPen(QPen(QColor(0x4a, 0x54, 0x66), 1.0));
            p.setBrush(b.c);
            p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
            p.setPen(QColor(0xe4, 0xe9, 0xf0));
            p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, b.label);
        }
    }

private:
    std::vector<Box> boxes_;
};

QWidget* buildColumn(const LayoutSpec& spec) {
    auto* panelWidget = new QWidget();
    auto* panel = new QVBoxLayout(panelWidget);
    panel->setContentsMargins(8, 8, 8, 8);
    panel->setSpacing(6);

    auto* title = new QLabel(spec.title);
    QFont tf = title->font();
    tf.setBold(true);
    tf.setPointSize(11);
    title->setFont(tf);
    panel->addWidget(title);

    auto* style = new QLabel(spec.style);
    style->setWordWrap(true);
    style->setStyleSheet(QStringLiteral("color: #9aa6b8; font-size: 10px;"));
    panel->addWidget(style);

    auto* canvas = new SchematicWidget(spec.boxes);
    panel->addWidget(canvas, 0, Qt::AlignLeft);

    for (const QString& fact : spec.facts) {
        auto* l = new QLabel(QStringLiteral("- ") + fact);
        l->setWordWrap(true);
        l->setStyleSheet(QStringLiteral("color: #e4e9f0; font-size: 10px;"));
        panel->addWidget(l);
    }

    auto* mapBox = new QLabel(QStringLiteral("SlicerStudio: ") + spec.mapping);
    mapBox->setWordWrap(true);
    mapBox->setStyleSheet(QStringLiteral(
        "background-color: #1c1f26; border: 1px solid #343b47; border-radius: 4px; padding: 6px; "
        "color: #9aa6b8; font-size: 10px;"));
    panel->addWidget(mapBox);
    panel->addStretch(1);

    auto* border = new QWidget();
    border->setStyleSheet(QStringLiteral("background-color: #262b34; border: 1px solid #343b47; border-radius: 6px;"));
    auto* bl = new QVBoxLayout(border);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->addWidget(panelWidget);
    panelWidget->setStyleSheet(QStringLiteral("background: transparent;"));
    return border;
}

} // namespace

struct LayoutCompareWindow::Impl {
    std::vector<LayoutSpec> specs;
};

LayoutCompareWindow::LayoutCompareWindow(QWidget* parent) : QDialog(parent), d(new Impl()) {
    setWindowTitle(QStringLiteral("Compare Reference Layouts - Simplify3D 6.0, PrusaSlicer, OrcaSlicer, SlicerStudio"));
    setStyleSheet(ssgui::appStyleSheet());
    setMinimumSize(980, 640);
    resize(1360, 860);

    using C = QColor;
    auto box = [](double l, double t, double w, double h, QColor c, const QString& label) {
        Box b; b.l = l; b.t = t; b.w = w; b.h = h; b.c = c; b.label = label; return b;
    };

    LayoutSpec simpl;
    simpl.title = QStringLiteral("Simplify3D 6.0");
    simpl.style = QStringLiteral("Layout target: model list top left, process list bottom left, right toolbar and settings panel.");
    simpl.boxes = {
        box(0, 0, 240, 20, C("#3a4150"), QStringLiteral("Menu: File Edit View Mesh Tools Help")),
        box(0, 22, 74, 118, C("#2f5d8a"), QStringLiteral("Models\nlist")),
        box(0, 142, 74, 98, C("#2f6f7a"), QStringLiteral("Processes\nlist")),
        box(76, 22, 104, 218, C("#22314a"), QStringLiteral("Build plate\n(preview:\nlayer + speed\nsliders below)")),
        box(182, 22, 26, 218, C("#4a5466"), QStringLiteral("Tool\nbar")),
        box(210, 22, 30, 218, C("#3a4256"), QStringLiteral("Model /\nprocess\nsettings")),
    };
    simpl.facts = {
        QStringLiteral("Process list with named profiles; per-model process assignment."),
        QStringLiteral("Right toolbar: Import, Select, Move, Scale, Rotate, Mirror, Cut, Place on Bed, Measure, Slice, Preview."),
        QStringLiteral("Preview: layer slider, speed slider, feature legend, play button."),
        QStringLiteral("6.0 adds tree / fan / gusset supports, support editing in the view, overhang heatmap, machine simulation, network printing, up to 16 tools."),
    };
    simpl.mapping = QStringLiteral("SlicerStudio follows this layout. 6.0-only items (fan/gusset supports, in-view support editing, machine simulation, network printing, 16 tools) are still missing.");

    LayoutSpec prusa;
    prusa.title = QStringLiteral("PrusaSlicer");
    prusa.style = QStringLiteral("Tabbed workspace: Plater tab on top, settings tabs on the right.");
    prusa.boxes = {
        box(0, 0, 240, 20, C("#3a4150"), QStringLiteral("Tabs: Plater | Print Settings | Filament | Printer")),
        box(0, 22, 74, 120, C("#2f5d8a"), QStringLiteral("Object list\n+ Add / Delete\n/ Arrange")),
        box(0, 144, 74, 96, C("#2f6f7a"), QStringLiteral("Object\nmanipulation\n(rotate, scale,\nplace on face)")),
        box(76, 22, 104, 152, C("#22314a"), QStringLiteral("3D plate\n(mouse select,\nseam painting,\nsupport painting)")),
        box(76, 176, 104, 64, C("#2a3346"), QStringLiteral("Preview with\nlayer + vertical\nslider, legend")),
        box(182, 22, 58, 218, C("#3a4256"), QStringLiteral("Layer height,\nInfill, Support,\nSpeed, Infill,\nFilament,\nPrinter, Notes")),
    };
    prusa.facts = {
        QStringLiteral("Settings live in tabs on the right, with a search box and expert / simple switch."),
        QStringLiteral("Per-object settings, modifiers, height ranges, support and seam painting, cut tool, measurement."),
        QStringLiteral("Filament and printer profiles are separate libraries."),
        QStringLiteral("Arrange (auto-placement), place on face, variable layer height editor in the preview."),
    };
    prusa.mapping = QStringLiteral("SlicerStudio has per-object overrides, modifier volumes, Z ranges, seam/support painting, a cut tool, measurement, arrange and printer/filament profiles. Missing: place on face, per-layer height editor in the preview, profile libraries, support blockers painted on the bed with full Prusa behaviour.");

    LayoutSpec orca;
    orca.title = QStringLiteral("OrcaSlicer");
    orca.style = QStringLiteral("Tabbed workspace like PrusaSlicer with a combined process/filament/printer bar and a calibration menu.");
    orca.boxes = {
        box(0, 0, 240, 20, C("#3a4150"), QStringLiteral("Tabs: Prepare | Preview | Device | Project | Calibration")),
        box(0, 22, 56, 218, C("#2f5d8a"), QStringLiteral("Object\nlist,\nAdd,\nAuto\norient,\nArrange")),
        box(58, 22, 90, 152, C("#22314a"), QStringLiteral("3D plate\n+\nseam / support /\nheight painting")),
        box(58, 176, 90, 64, C("#2a3346"), QStringLiteral("Preview:\nlayer slider,\nhorizontal + vertical\nmove slider")),
        box(150, 22, 90, 218, C("#3a4256"), QStringLiteral("Process,\nFilament,\nPrinter,\nSupport,\nSpeed,\nCalibration")),
    };
    orca.facts = {
        QStringLiteral("Process, filament and printer selectors on one bar; many printer profiles."),
        QStringLiteral("Organic / Tree Slim / Strong / Hybrid supports, clean walls, scarf seam, fuzzy skin, ironing."),
        QStringLiteral("Calibration tools (flow, pressure advance, temperature, retraction, tolerance)."),
        QStringLiteral("Multi-plate projects, per-object and per-feature settings, pressure advance and input shaping."),
    };
    orca.mapping = QStringLiteral("SlicerStudio has tree organic/slim, grid and snug supports, scarf joints, fuzzy skin, ironing, gap fill, variable-width walls, multi-plate projects and 9 infill patterns. Missing: the calibration suite, printer profile library, per-feature overrides and Arachne-grade wall quality.");

    LayoutSpec self;
    self.title = QStringLiteral("SlicerStudio (this app)");
    self.style = QStringLiteral("Simplify3D-style layout in Qt 6, C++20, with an OpenGL 2.0 viewport. Extras: Z-axis contouring, tree supports, modifier volumes.");
    self.boxes = {
        box(0, 0, 240, 20, C("#3a4150"), QStringLiteral("Menu: File Edit View Mesh Tools Help")),
        box(0, 22, 74, 108, C("#2f5d8a"), QStringLiteral("Models list\n+ plate bar\n(Plate 1/1)")),
        box(0, 132, 74, 108, C("#2f6f7a"), QStringLiteral("Processes\nlist\n+ Z-Contour")),
        box(76, 22, 104, 168, C("#22314a"), QStringLiteral("Build plate\n(Prepare: heatmap,\npaint tools)\n(Preview: layer\n+ speed sliders)")),
        box(76, 192, 104, 48, C("#2a3346"), QStringLiteral("Stats + legend\n(feature checkboxes)")),
        box(182, 22, 26, 218, C("#4a5466"), QStringLiteral("Tool\nbar")),
        box(210, 22, 30, 218, C("#3a4256"), QStringLiteral("Model\nSettings\n+ quick\nbuttons")),
    };
    self.facts = {
        QStringLiteral("Same workflow as Simplify3D: model list, process list, right toolbar, Model Settings panel, preview panel."),
        QStringLiteral("Printer and filament profiles (JSON), undo/redo, keyboard shortcuts, per-object overrides, Z ranges."),
        QStringLiteral("Extra: Z-axis contouring (auto or profile), tree organic / slim supports, modifier volumes, support and seam painting."),
        QStringLiteral("Duet RRF 3 default G-code; Marlin 2, Klipper, Smoothieware, Repetier and OctoPrint flavours."),
    };
    self.mapping = QStringLiteral("Independent engine and UI. Not built with OrcaSlicer or Avalonia; see docs/feature-comparison.md and docs/orca-engine-notes.md for the gaps.");

    d->specs = {simpl, prusa, orca, self};

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(4);
    auto* header = new QLabel(QStringLiteral("Reference layouts: Simplify3D 6.0, PrusaSlicer and OrcaSlicer compared with SlicerStudio"));
    QFont hf = header->font();
    hf.setBold(true);
    hf.setPointSize(12);
    header->setFont(hf);
    header->setContentsMargins(2, 0, 2, 0);
    root->addWidget(header);
    auto* note = new QLabel(QStringLiteral(
        "Schematics show where the main panels sit. The notes list what each reference has and how SlicerStudio maps to it. "
        "Panel colours: models, processes, viewport, preview, toolbar, settings."));
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color: #9aa6b8; font-size: 11px;"));
    root->addWidget(note);

    auto* gridWidget = new QWidget();
    auto* grid = new QHBoxLayout(gridWidget);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(10);
    for (const LayoutSpec& spec : d->specs) {
        auto* scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(buildColumn(spec));
        grid->addWidget(scroll, 1);
    }
    root->addWidget(gridWidget, 1);
}

LayoutCompareWindow::~LayoutCompareWindow() = default;
