#include "GISView.h"
#include <QJsonObject>
#include <QPainterPath>
#include <QRegion>
#include <algorithm>

QVariantMap GISLayerStyle::values() const
{
    return {{"color", color.isValid() ? color.name() : QStringLiteral("")}, {"size", size},
            {"pattern", pattern}, {"opacity", opacity}, {"fill", fill},
            {"labels", labels}, {"fontSize", fontSize}};
}

bool GISLayerStyle::parse(const QVariantMap &values, int layer, GISLayerStyle &result)
{
    if (layer < 0 || layer > 2) return false;
    const auto obj = QJsonObject::fromVariantMap(values);
    if (!obj["color"].isString() || !obj["labels"].isBool()) return false;
    const QString hex = obj["color"].toString();
    GISLayerStyle style;
    if (!hex.isEmpty()) {
        style.color = QColor(hex);
        if (hex.size() != 7 || !hex.startsWith('#') || !style.color.isValid()) return false;
    }
    style.size = obj["size"].toInt(-1);
    style.pattern = obj["pattern"].toInt(-1);
    style.opacity = obj["opacity"].toInt(-1);
    style.fill = obj["fill"].toInt(-1);
    style.labels = obj["labels"].toBool();
    style.fontSize = obj["fontSize"].toInt(-1);
    if (style.size < 0 || style.size > (layer == 2 ? 18 : 10) || style.pattern < 0 || style.pattern > 2
        || style.opacity < 0 || style.opacity > 100 || style.fill < 0 || style.fill > 100
        || style.fontSize < 10 || style.fontSize > 24) return false;
    result = style;
    return true;
}

QVariantMap GISView::layerStyle(int layer) const
{
    return layer < 0 || layer >= document.layerCount() ? QVariantMap{} : document.style(layer).values();
}

bool GISView::applyStyle(int layer, const QVariantMap &values)
{
    GISLayerStyle style;
    if (layer < 0 || layer >= document.layerCount() || !GISLayerStyle::parse(values, document.geometry(layer), style)) return false;
    document.changeStyle(layer, style);
    return true;
}

void GISSymbolPreview::paint(QPainter *painter)
{
    GISLayerStyle style;
    if (!GISLayerStyle::parse(symbol, layer, style)) return;
    const bool small = width() < 50;
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(width() / 2, height() / 2);
    const double x = (width() / 2 - 3) / GISFeature::scale;
    const double y = (height() / 2 - 3) / GISFeature::scale;
    if (layer == 2) {
        if (small) style.size = qMin(7, style.size ? style.size : 8);
        GISPoint(1, {}, sourceColor, QPolygonF{{0, 0}}).Draw(painter, style);
    } else if (layer == 1) {
        GISLine(1, {}, sourceColor, QPolygonF{{-x, 0}, {x, 0}}).Draw(painter, style);
    } else {
        GISPolygon(1, {}, sourceColor, QPolygonF{{-x, -y}, {x, -y}, {x, y}, {-x, y}}).Draw(painter, style);
    }
}

void GISView::drawLabels(QPainter *painter) const
{
    const auto order = document.layerOrder();
    if (std::none_of(order.begin(), order.end(), [this](int id) { return document.style(id).labels; })) return;
    painter->save();
    const QRectF viewport = boundingRect().translated(-origin());
    QRegion occupied;
    // 从上层开始排字，给点符号留出空间，优先排布点名再排线名、面名。
    for (const auto &f : document.items()) {
        if (!f->isVisible() || f->layer() != 2) continue;
        const int radius = document.style(f->layerId()).size ? document.style(f->layerId()).size : 8;
        const QPointF p = f->GeoToScreen(f->points().first());
        if (viewport.contains(p)) occupied += QRectF(p.x() - radius, p.y() - radius, 2 * radius, 2 * radius).toAlignedRect();
    }
    for (auto it = document.items().rbegin(); it != document.items().rend(); ++it) {
        const auto &f = **it;
        const auto &style = document.style(f.layerId());
        if (!style.labels || !style.opacity || !f.isVisible() || f.featureName().isEmpty()) continue;
        const auto pixels = f.screenVertices();
        const auto bounds = pixels.boundingRect();
        if (!viewport.intersects(bounds.adjusted(-1, -1, 1, 1))) continue;
        QFont font = painter->font();
        font.setPixelSize(style.fontSize);
        font.setWeight(QFont::Medium);
        QFontMetricsF metrics(font);
        const QString name = metrics.elidedText(f.featureName(), Qt::ElideRight, 220);
        const double w = metrics.horizontalAdvance(name) + 8, h = metrics.height() + 4;
        QList<QPointF> anchors;
        QPainterPath interior;
        if (f.layer() == 2) {
            const double dx = (style.size ? style.size : 8) + w / 2 + 4;
            for (int sign : {1, -1}) {
                anchors << pixels.first() + QPointF(sign * dx, -h / 2)
                        << pixels.first() + QPointF(sign * dx, h / 2);
            }
        } else if (f.layer() == 1) {
            QPainterPath path(pixels.first());
            for (int i = 1; i < pixels.size(); ++i) path.lineTo(pixels[i]);
            // 沿局部法线选取候选位置，竖向道路的文字排在路侧，不压在路中间。
            for (double t : {0.33, 0.67, 0.5, 0.2, 0.8}) {
                const auto anchor = path.pointAtPercent(t);
                const QLineF tangent(path.pointAtPercent(t - 0.01), path.pointAtPercent(t + 0.01));
                if (tangent.isNull()) continue;
                const QPointF n = tangent.normalVector().unitVector().p2() - tangent.p1();
                const QPointF offset = n * ((qAbs(n.x()) * w + qAbs(n.y()) * h) / 2 + 4 + style.size / 2.0);
                anchors << anchor + offset << anchor - offset;
            }
        } else {
            // 整个标注框都应落在面内，避免小地块和凹角上的文字越界。
            interior.addPolygon(pixels);
            const auto visible = bounds.intersected(viewport);
            for (double y : {0.5, 0.25, 0.75})
                for (double x : {0.5, 0.25, 0.75}) {
                    const QPointF p(visible.x() + x * visible.width(), visible.y() + y * visible.height());
                    anchors << p;
                }
        }
        for (const auto &p : anchors) {
            const QRectF box(p.x() - w / 2, p.y() - h / 2, w, h);
            if (f.layer() == 0 && !interior.contains(box)) continue;
            if (!viewport.contains(box) || occupied.intersects(box.toAlignedRect())) continue;
            occupied += box.toAlignedRect();
            QPainterPath text;
            text.addText(box.left() + 4, box.top() + 2 + metrics.ascent(), font, name);
            painter->strokePath(text, QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->fillPath(text, QColor("#152a3d"));
            break;
        }
    }
    painter->restore();
}
