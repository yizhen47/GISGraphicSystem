#include "GISFeature.h"
#include <algorithm>

GISFeature::GISFeature(int id, QString name, QColor color, QPolygonF vertices)
    : id(id), name(name), color(color), vertices(vertices) {}

// 地图上 1 米对应 10 像素。屏幕 Y 轴朝下，因此取反。
QPointF GISFeature::GeoToScreen(GeoCoord geo) const
{
    return {geo.x() * scale * zoom, -geo.y() * scale * zoom};
}

GeoCoord GISFeature::ScreenToGeo(QPointF screen) const
{
    return {screen.x() / (scale * zoom), -screen.y() / (scale * zoom)};
}

QPolygonF GISFeature::screenVertices() const
{
    QPolygonF points;
    for (GeoCoord v : vertices)
        points.append(GeoToScreen(v));
    return points;
}

void GISFeature::Move(GeoCoord delta)
{
    for (GeoCoord &v : vertices)
        v += delta;
}

// 相对按下时的几何位置计算位移，移动面首点时同步末端闭合点。
void GISFeature::dragFrom(const GISFeature &original, int vertex, QPointF targetOrDelta)
{
    vertices = original.vertices;
    if (vertex < 0) Move(targetOrDelta);
    else if (vertex < vertices.size()) {
        vertices[vertex] = targetOrDelta; // 直接使用捕捉坐标，避免差值相加产生缝隙。
        if (vertex == 0 && type() == "面") vertices.last() = vertices.first();
    }
}

// 顶点坐标单位为米。面的首尾已闭合，最后一段也计入周长。
double GISFeature::length() const
{
    return pathLength(vertices);
}

double GISFeature::pathLength(const QPolygonF &vertices)
{
    double total = 0;
    for (int i = 1; i < vertices.size(); ++i)
        total += QLineF(vertices[i - 1], vertices[i]).length();
    return total;
}

// 鞋带公式。以首点为局部原点，减小大坐标相减时的精度损失。
double GISPolygon::area(const QPolygonF &points)
{
    double twiceArea = 0;
    for (int i = 2; i < points.size(); ++i) {
        QPointF a = points[i - 1] - points.first();
        QPointF b = points[i] - points.first();
        twiceArea += a.x() * b.y() - a.y() * b.x();
    }
    return qAbs(twiceArea) / 2;
}

QColor GISLayerStyle::ink(QColor source) const
{
    QColor result = color.isValid() ? color : source;
    result.setAlphaF(opacity / 100.0);
    return result;
}

static QPen stroke(QColor color, const GISLayerStyle &style, int width)
{
    return QPen(style.ink(color), width, style.pattern == 1 ? Qt::DashLine :
                style.pattern == 2 ? Qt::DotLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

void GISPoint::Draw(QPainter *painter, const GISLayerStyle &style) const
{
    const QPointF center = GeoToScreen(vertices.first());
    const int r = style.size ? style.size : radius;
    const QColor ink = style.ink(symbolColor());
    painter->setBrush(ink);
    painter->setPen(QPen(selected ? QColor(Qt::red) : ink, 2));
    if (style.pattern == 1) painter->drawRect(QRectF(center.x() - r, center.y() - r, r * 2, r * 2));
    else if (style.pattern == 2) painter->drawPolygon(QPolygonF{center + QPointF(0, -r), center + QPointF(r, 0),
                                                               center + QPointF(0, r), center + QPointF(-r, 0)});
    else painter->drawEllipse(center, r, r);
    if (selected) {
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(center, r + 5, r + 5);
    }
}

bool GISPoint::IsClicked(QPointF screen, const GISLayerStyle &style) const
{
    const QPointF d = screen - GeoToScreen(vertices.first());
    const int r = (style.size ? style.size : radius) + 2;
    if (style.pattern == 1) return qMax(qAbs(d.x()), qAbs(d.y())) <= r;
    if (style.pattern == 2) return qAbs(d.x()) + qAbs(d.y()) <= r;
    return QPointF::dotProduct(d, d) <= r * r;
}

void GISLine::Draw(QPainter *painter, const GISLayerStyle &style) const
{
    const auto pixels = screenVertices();
    const int width = style.size ? style.size : 3;
    if (selected) {
        painter->setPen(QPen(Qt::red, width + 4));
        painter->drawPolyline(pixels);
    }
    painter->setPen(stroke(symbolColor(), style, width));
    painter->drawPolyline(pixels);
}

// 鼠标到线段的距离。投影超出线段时，最近点就是某个端点。
QPointF GISFeature::nearestOnSegment(QPointF p, QPointF a, QPointF b)
{
    QPointF ab = b - a;
    double length2 = QPointF::dotProduct(ab, ab);
    if (length2 == 0)
        return a;
    double t = QPointF::dotProduct(p - a, ab) / length2;
    return a + std::clamp(t, 0.0, 1.0) * ab;
}

static double distanceToSegment(QPointF p, QPointF a, QPointF b)
{
    return QLineF(p, GISFeature::nearestOnSegment(p, a, b)).length();
}

// 用地理坐标判断相交。折线不补首尾连线，避免选中开口内的空白区域。
bool GISFeature::intersectsBox(const QRectF &box) const
{
    for (const auto &p : vertices)
        if (box.contains(p)) return true;
    const QLineF edges[] = {{box.topLeft(), box.topRight()}, {box.topRight(), box.bottomRight()},
                            {box.bottomRight(), box.bottomLeft()}, {box.bottomLeft(), box.topLeft()}};
    for (int i = 1; i < vertices.size(); ++i) {
        QLineF segment(vertices[i - 1], vertices[i]);
        for (const auto &edge : edges)
            if (segment.intersects(edge) == QLineF::BoundedIntersection) return true;
    }
    const auto *polygon = dynamic_cast<const GISPolygon *>(this);
    return polygon && polygon->contains(box.center());
}

bool GISLine::IsClicked(QPointF screen, const GISLayerStyle &) const
{
    QPolygonF points = screenVertices();
    for (int i = 1; i < points.size(); ++i)
        if (distanceToSegment(screen, points[i - 1], points[i]) <= 10)
            return true;
    return false;
}

static bool segmentsIntersect(const QLineF &a, const QLineF &b)
{
    // 平行且重叠的线段至少有一个端点落在对方线段上。
    return a.intersects(b) == QLineF::BoundedIntersection ||
           distanceToSegment(a.p1(), b.p1(), b.p2()) < 1e-8 ||
           distanceToSegment(a.p2(), b.p1(), b.p2()) < 1e-8 ||
           distanceToSegment(b.p1(), a.p1(), a.p2()) < 1e-8 ||
           distanceToSegment(b.p2(), a.p1(), a.p2()) < 1e-8;
}

bool GISLine::intersects(const GISLine &other) const
{
    for (int i = 1; i < vertices.size(); ++i) {
        QLineF a(vertices[i - 1], vertices[i]);
        for (int j = 1; j < other.vertices.size(); ++j) {
            QLineF b(other.vertices[j - 1], other.vertices[j]);
            if (segmentsIntersect(a, b)) return true;
        }
    }
    return false;
}

bool GISPolygon::selfIntersects(const QPolygonF &points)
{
    // 草稿可能尚未闭合，已闭合的面只计算一次首点。
    const int n = points.size() - (points.isClosed() ? 1 : 0);
    for (int i = 0; i < n; ++i) {
        const QLineF edge(points[i], points[(i + 1) % n]);
        for (int j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) continue; // 首尾边也相邻。
            if (segmentsIntersect(edge, QLineF(points[j], points[(j + 1) % n]))) return true;
        }
    }
    return false;
}

GISPolygon::GISPolygon(int id, QString name, QColor color, QPolygonF points)
    : GISFeature(id, name, color, points)
{
    if (!vertices.isClosed())
        vertices.append(vertices.first());
}

void GISPolygon::Draw(QPainter *painter, const GISLayerStyle &style) const
{
    QColor fill = style.ink(symbolColor());
    fill.setAlphaF(fill.alphaF() * style.fill / 100.0);
    painter->setBrush(fill);
    int width = style.size ? style.size : 2;
    painter->setPen(selected ? QPen(Qt::red, width + 2) : stroke(symbolColor(), style, width));
    painter->drawPolygon(screenVertices());
}

bool GISPolygon::contains(GeoCoord p) const
{
    // 射线法：从 p 向右引射线，穿过奇数条边时在面内。边界也算命中。
    bool inside = false;
    for (int i = 1; i < vertices.size(); ++i) {
        GeoCoord a = vertices[i - 1], b = vertices[i];
        if (distanceToSegment(p, a, b) < 1e-8)
            return true;
        if ((a.y() > p.y()) != (b.y() > p.y())) {
            double x = a.x() + (p.y() - a.y()) * (b.x() - a.x()) / (b.y() - a.y());
            if (x > p.x())
                inside = !inside;
        }
    }
    return inside;
}

bool GISPolygon::IsClicked(QPointF screen, const GISLayerStyle &) const
{
    return contains(ScreenToGeo(screen));
}
