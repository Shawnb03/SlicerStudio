// SlicerStudio - small vector icons drawn in code (no external assets)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Icons.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <cmath>

namespace ssgui {

namespace {

// All helpers draw in a 48x48 logical grid.
void line(QPainter& p, double x1, double y1, double x2, double y2) {
    p.drawLine(QPointF(x1, y1), QPointF(x2, y2));
}

void polyline(QPainter& p, std::initializer_list<QPointF> pts, bool close = false) {
    QPolygonF poly;
    for (const auto& pt : pts) poly << pt;
    if (close) p.drawPolygon(poly);
    else p.drawPolyline(poly);
}

void rect(QPainter& p, double x, double y, double w, double h) {
    p.drawRect(QRectF(x, y, w, h));
}

void circle(QPainter& p, double cx, double cy, double r) {
    p.drawEllipse(QPointF(cx, cy), r, r);
}

void arrowHead(QPainter& p, double tipX, double tipY, double fromX, double fromY, double size = 8.0) {
    double dx = fromX - tipX, dy = fromY - tipY;
    double len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-9) return;
    dx /= len;
    dy /= len;
    double px = -dy, py = dx;
    p.drawLine(QPointF(tipX, tipY), QPointF(tipX + dx * size + px * size * 0.65, tipY + dy * size + py * size * 0.65));
    p.drawLine(QPointF(tipX, tipY), QPointF(tipX + dx * size - px * size * 0.65, tipY + dy * size - py * size * 0.65));
}

void drawGlyph(QPainter& p, const QString& name, double stroke) {
    QPen pen(p.pen());
    pen.setWidthF(stroke);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);

    if (name == QLatin1String("import")) {
        rect(p, 9, 20, 30, 20);
        line(p, 24, 28, 24, 8);
        arrowHead(p, 24, 8, 24, 28, 8);
    } else if (name == QLatin1String("select")) {
        QPainterPath path;
        path.moveTo(16, 9);
        path.lineTo(16, 35);
        path.lineTo(22, 29);
        path.lineTo(27, 39);
        path.lineTo(31, 37);
        path.lineTo(26, 27);
        path.lineTo(34, 26);
        path.closeSubpath();
        p.fillPath(path, p.brush());
        p.drawPath(path);
    } else if (name == QLatin1String("move")) {
        line(p, 24, 8, 24, 40);
        line(p, 8, 24, 40, 24);
        arrowHead(p, 24, 8, 24, 40, 7);
        arrowHead(p, 24, 40, 24, 8, 7);
        arrowHead(p, 8, 24, 40, 24, 7);
        arrowHead(p, 40, 24, 8, 24, 7);
    } else if (name == QLatin1String("scale")) {
        rect(p, 10, 20, 18, 18);
        rect(p, 22, 10, 16, 16);
        line(p, 18, 30, 36, 18);
    } else if (name == QLatin1String("rotate")) {
        QPainterPath arc;
        arc.arcMoveTo(QRectF(10, 10, 28, 28), 55);
        arc.arcTo(QRectF(10, 10, 28, 28), 55, 292);
        p.drawPath(arc);
        // Arrow head at the top right end of the arc.
        line(p, 32, 12, 39, 11);
        line(p, 32, 12, 33, 19);
    } else if (name == QLatin1String("mirror")) {
        polyline(p, {QPointF(22, 12), QPointF(22, 36), QPointF(8, 36)}, true);
        polyline(p, {QPointF(26, 12), QPointF(26, 36), QPointF(40, 36)}, true);
        line(p, 24, 6, 24, 42);
    } else if (name == QLatin1String("cut")) {
        line(p, 12, 8, 32, 32);
        line(p, 36, 8, 16, 32);
        circle(p, 14, 37, 4.5);
        circle(p, 34, 37, 4.5);
    } else if (name == QLatin1String("arrange")) {
        rect(p, 8, 8, 14, 14);
        rect(p, 26, 8, 14, 14);
        rect(p, 8, 26, 14, 14);
        rect(p, 26, 26, 14, 14);
    } else if (name == QLatin1String("bed")) {
        line(p, 8, 38, 40, 38);
        line(p, 24, 8, 24, 30);
        arrowHead(p, 24, 30, 24, 8, 8);
    } else if (name == QLatin1String("measure")) {
        rect(p, 8, 18, 32, 12);
        for (double x : {13.0, 19.0, 25.0, 31.0, 37.0}) line(p, x, 18, x, 25);
    } else if (name == QLatin1String("slice") || name == QLatin1String("preview")) {
        for (double y : {8.0, 16.0, 24.0, 32.0}) {
            polyline(p, {QPointF(24, y), QPointF(40, y + 4), QPointF(24, y + 8), QPointF(8, y + 4)}, true);
        }
    } else if (name == QLatin1String("export")) {
        line(p, 8, 14, 18, 14);
        polyline(p, {QPointF(8, 14), QPointF(8, 38), QPointF(34, 38), QPointF(34, 26)});
        line(p, 24, 24, 40, 8);
        polyline(p, {QPointF(29, 8), QPointF(40, 8), QPointF(40, 19)});
    } else if (name == QLatin1String("duet")) {
        rect(p, 10, 16, 28, 18);
        polyline(p, {QPointF(14, 16), QPointF(14, 10), QPointF(34, 10), QPointF(34, 16)});
        line(p, 16, 22, 32, 22);
        line(p, 16, 27, 26, 27);
        line(p, 6, 38, 42, 38);
    } else if (name == QLatin1String("edit")) {
        polyline(p, {QPointF(10, 38), QPointF(12, 28), QPointF(32, 8), QPointF(40, 16), QPointF(20, 36)}, true);
        line(p, 28, 12, 36, 20);
    } else if (name == QLatin1String("delete")) {
        line(p, 12, 15, 36, 15);
        polyline(p, {QPointF(16, 15), QPointF(16, 39), QPointF(32, 39), QPointF(32, 15)});
        line(p, 20, 10, 28, 10);
        line(p, 21, 21, 21, 33);
        line(p, 27, 21, 27, 33);
    } else if (name == QLatin1String("duplicate")) {
        rect(p, 10, 14, 18, 22);
        rect(p, 18, 8, 20, 22);
    } else if (name == QLatin1String("settings")) {
        circle(p, 24, 24, 7);
        for (int i = 0; i < 8; ++i) {
            double a = i * 3.14159265358979 / 4.0;
            line(p, 24 + std::cos(a) * 11, 24 + std::sin(a) * 11, 24 + std::cos(a) * 16, 24 + std::sin(a) * 16);
        }
    } else if (name == QLatin1String("open")) {
        polyline(p, {QPointF(8, 36), QPointF(8, 12), QPointF(20, 12), QPointF(24, 17), QPointF(40, 17), QPointF(40, 36)}, true);
    } else if (name == QLatin1String("save")) {
        polyline(p, {QPointF(10, 10), QPointF(34, 10), QPointF(38, 14), QPointF(38, 38), QPointF(10, 38)}, true);
        rect(p, 16, 10, 14, 12);
        rect(p, 16, 26, 16, 12);
    } else if (name == QLatin1String("zcontour")) {
        line(p, 8, 14, 32, 14);
        line(p, 8, 22, 22, 22);
        line(p, 8, 30, 34, 30);
        line(p, 8, 38, 26, 38);
        line(p, 40, 40, 40, 10);
        arrowHead(p, 40, 10, 40, 40, 7);
    } else if (name == QLatin1String("tree")) {
        line(p, 24, 40, 24, 24);
        line(p, 24, 24, 14, 12);
        line(p, 24, 24, 34, 12);
        line(p, 24, 24, 21, 8);
        line(p, 24, 24, 30, 8);
    } else {
        // "app" and fallback: a circle.
        circle(p, 24, 24, 12);
    }
}

} // namespace

QPixmap iconPixmap(const QString& name, int size, const QColor& color, double stroke) {
    if (size < 8) size = 8;
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(size / 48.0, size / 48.0);
    QPen pen(color);
    pen.setWidthF(stroke);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(color);
    drawGlyph(p, name, stroke);
    p.end();
    return pm;
}

QIcon iconFor(const QString& name, int size) {
    QIcon icon;
    icon.addPixmap(iconPixmap(name, size));
    icon.addPixmap(iconPixmap(name, size * 2));
    return icon;
}

} // namespace ssgui
