#pragma once
#include <QPainter>
#include <QPolygonF>
#include <memory>
#include <QVariantMap>

// 地理坐标单位为米，向东为 X 正方向，向北为 Y 正方向。
using GeoCoord = QPointF;

// 图层制图参数与要素的源颜色分开；无统一色时沿用每个要素的颜色。
struct GISLayerStyle {
    QColor color;
    int size = 0;          // 点半径或线宽（屏幕像素）；0 使用该类型默认值
    int pattern = 0;       // 点：圆/方/菱形；线与边界：实/虚/点
    int opacity = 100;
    int fill = 25;
    bool labels = false;
    int fontSize = 13;
    QColor ink(QColor source) const;
    QVariantMap values() const;
    static bool parse(const QVariantMap &values, int layer, GISLayerStyle &result);
};

class GISFeature
{
    // 编号、名称、颜色统一由文档校验和修改，避免产生重复编号。
    friend class GISDocument;
    int id;
    int ownerLayer = -1;
    QString name;
    QColor color;
protected:
    bool selected = false;
    double zoom = 1.0; // 缩放坐标，符号大小和点击容差仍按像素计算
    bool visible = true;  // 只控制当前画布显示，不写入要素文件
    QPolygonF vertices;  // 点只存中心，线和面依次存各个顶点

public:
    QVariantMap properties;
    int featureId() const { return id; }
    const QString &featureName() const { return name; }
    QColor symbolColor() const { return color; }
    const QPolygonF &points() const { return vertices; }
    bool isVisible() const { return visible; }
    void setVisible(bool value) { visible = value; }
    bool isSelected() const { return selected; }
    bool intersectsBox(const QRectF &box) const;
    static QPointF nearestOnSegment(QPointF p, QPointF a, QPointF b);
    void setSelected(bool value) { selected = value; }
    void setZoom(double value) { zoom = value; }
    void dragFrom(const GISFeature &original, int vertex, QPointF targetOrDelta);

    GISFeature(int id, QString name, QColor color, QPolygonF vertices);
    virtual ~GISFeature() = default;
    virtual std::unique_ptr<GISFeature> clone() const = 0;
    virtual void Draw(QPainter *painter, const GISLayerStyle &style = {}) const = 0;
    virtual bool IsClicked(QPointF screen, const GISLayerStyle &style = {}) const = 0;
    virtual QString type() const = 0;
    virtual int layer() const = 0; // 几何类型：0 面、1 线、2 点
    int layerId() const { return ownerLayer < 0 ? layer() : ownerLayer; }
    void Move(GeoCoord delta);
    double length() const;
    static double pathLength(const QPolygonF &points);

    // 按指导书声明为纯虚函数。三类要素使用同一比例尺，复用基类中的换算公式。
    static constexpr double scale = 10.0;
    virtual QPointF GeoToScreen(GeoCoord geo) const = 0;
    virtual GeoCoord ScreenToGeo(QPointF screen) const = 0;
    QPolygonF screenVertices() const;
};

class GISPoint : public GISFeature
{
    int radius = 8;
public:
    using GISFeature::GISFeature;
    std::unique_ptr<GISFeature> clone() const override { return std::make_unique<GISPoint>(*this); }
    QString type() const override { return "点"; }
    int layer() const override { return 2; }
    void Draw(QPainter *painter, const GISLayerStyle &style = {}) const override;
    bool IsClicked(QPointF screen, const GISLayerStyle &style = {}) const override;
    QPointF GeoToScreen(GeoCoord p) const override { return GISFeature::GeoToScreen(p); }
    GeoCoord ScreenToGeo(QPointF p) const override { return GISFeature::ScreenToGeo(p); }
};

class GISLine : public GISFeature
{
public:
    using GISFeature::GISFeature;
    std::unique_ptr<GISFeature> clone() const override { return std::make_unique<GISLine>(*this); }
    QString type() const override { return "线"; }
    int layer() const override { return 1; }
    void Draw(QPainter *painter, const GISLayerStyle &style = {}) const override;
    bool IsClicked(QPointF screen, const GISLayerStyle &style = {}) const override;
    QPointF GeoToScreen(GeoCoord p) const override { return GISFeature::GeoToScreen(p); }
    GeoCoord ScreenToGeo(QPointF p) const override { return GISFeature::ScreenToGeo(p); }
    bool intersects(const GISLine &other) const;
};

class GISPolygon : public GISFeature
{
public:
    GISPolygon(int id, QString name, QColor color, QPolygonF vertices);
    std::unique_ptr<GISFeature> clone() const override { return std::make_unique<GISPolygon>(*this); }
    QString type() const override { return "面"; }
    int layer() const override { return 0; }
    void Draw(QPainter *painter, const GISLayerStyle &style = {}) const override;
    bool IsClicked(QPointF screen, const GISLayerStyle &style = {}) const override;
    QPointF GeoToScreen(GeoCoord p) const override { return GISFeature::GeoToScreen(p); }
    GeoCoord ScreenToGeo(QPointF p) const override { return GISFeature::ScreenToGeo(p); }
    static double area(const QPolygonF &points);
    static bool selfIntersects(const QPolygonF &points);
    bool contains(GeoCoord point) const;
};
