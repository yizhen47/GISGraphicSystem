#include "GISView.h"

QList<int> GISView::selectedIds() const
{
    QList<int> ids;
    for (const auto *f : marked) ids.append(f->featureId());
    return ids;
}

void GISView::setSelection(GISDocument::Selection features)
{
    endDrag(true);
    queryFirst = querySecond = 0;
    for (auto *f : marked) f->setSelected(false);
    marked = std::move(features);
    for (auto *f : marked) f->setSelected(true);
    selected = marked.size() == 1 ? *marked.begin() : nullptr;
    update();
    emit changed();
}

void GISView::select(GISFeature *feature)
{
    GISDocument::Selection single;
    if (feature) single.insert(feature);
    setSelection(std::move(single));
}

void GISView::selectBox(QPointF start, QPointF end, bool toggle)
{
    const bool click = QLineF(start, end).length() < 4;
    const auto box = QRectF(coordinates(start), coordinates(end)).normalized();
    auto matches = toggle ? marked : GISDocument::Selection{};
    for (auto it = document.items().rbegin(); it != document.items().rend(); ++it) {
        auto *f = it->get();
        if (!f->isVisible()) continue;
        if (click ? !f->IsClicked(end - origin(), document.style(f->layerId())) : !f->intersectsBox(box)) continue;
        if (!matches.remove(f)) matches.insert(f);
        if (click) break;
    }
    setSelection(std::move(matches));
}

void GISView::beginDrag()
{
    for (auto *f : marked) dragItems.push_back({f, f->clone()});
    emit changed();
}

void GISView::setSnapping(bool value)
{
    if (snapEnabled == value) return;
    snapEnabled = value;
    clearSnap();
    emit snappingChanged();
}

void GISView::clearSnap()
{
    if (snapText.isEmpty()) return;
    snapText.clear();
    emit snapChanged();
}

GeoCoord GISView::resolveSnap(GeoCoord target, bool bypass)
{
    if (!snapEnabled || bypass) {
        clearSnap();
        return target;
    }
    // 在地理坐标中计算最近位置，容差固定为十个屏幕像素。顶点优先于边。
    double vertexDistance = 10 / pixelsPerMeter(), edgeDistance = vertexDistance;
    GeoCoord result = target;
    QString label;
    bool foundVertex = false;
    for (auto it = document.items().rbegin(); it != document.items().rend(); ++it) {
        const auto &f = *it;
        if (!f->isVisible() || (dragVertex >= 0 && selected == f.get())) continue;
        const auto &points = f->points();
        for (int i = 0; i < points.size(); ++i) {
            const double distance = QLineF(target, points[i]).length();
            if (distance < vertexDistance) {
                vertexDistance = distance;
                result = points[i];
                foundVertex = true;
                const bool endpoint = f->layer() == 1 && (i == 0 || i == points.size() - 1);
                label = QString("%1  #%2").arg(points.size() == 1 ? "点" : endpoint ? "端点" : "顶点").arg(f->featureId());
            }
            if (foundVertex || i == 0) continue;
            const auto foot = GISFeature::nearestOnSegment(target, points[i - 1], points[i]);
            const double distanceToEdge = QLineF(target, foot).length();
            if (distanceToEdge < edgeDistance) {
                edgeDistance = distanceToEdge;
                result = foot;
                label = QString("边  #%1").arg(f->featureId());
            }
        }
    }
    if (label.isEmpty()) clearSnap();
    else {
        snapText = label;
        snapPosition = origin() + QPointF(result.x(), -result.y()) * pixelsPerMeter();
        emit snapChanged();
    }
    return result;
}

QVariantMap GISView::measurement() const
{
    if (!measuring()) return {};
    const bool finished = !measured.isEmpty();
    const bool area = mode == "测面";
    QPolygonF path = finished ? measured : draft;
    if (!finished && !path.isEmpty() && path.last() != cursorGeo) path.append(cursorGeo);
    const double segment = path.size() > 1 ? QLineF(path[path.size() - 2], path.last()).length() : 0;
    if (area && !path.isEmpty() && !path.isClosed()) path.append(path.first());
    return {{"finished", finished}, {"area", area ? GISPolygon::area(path) : 0.0},
            {"length", GISFeature::pathLength(path)}, {"segment", segment}};
}
