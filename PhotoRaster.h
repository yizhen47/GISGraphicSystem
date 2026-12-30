#pragma once
#include <QImage>
#include <QJsonObject>
#include <QMap>
#include <QPainterPath>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QPointer>
#include <QTemporaryDir>
#include <functional>

#ifdef Q_OS_WIN
void photoJob(QObject *owner, const QString &script, QStringList args,
              std::function<void(QByteArray, QString)> done);
#endif

// 影像坐标以左上外角为原点，始终使用原始像素，不使用预览图尺寸。
class PhotoRaster : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString drawingPath READ drawingPath NOTIFY drawingChanged)
    Q_PROPERTY(QString selectedHouse READ selectedHouse NOTIFY drawingChanged)
    Q_PROPERTY(QVariantList houseVertices READ houseVertices NOTIFY drawingChanged)
    Q_PROPERTY(bool drawingDirty READ drawingDirty NOTIFY drawingChanged)
    Q_PROPERTY(bool canUndoHouse READ canUndoHouse NOTIFY drawingChanged)
    Q_PROPERTY(int drawingCount READ drawingCount NOTIFY drawingChanged)
    Q_PROPERTY(bool showDrawing READ showDrawing WRITE setShowDrawing NOTIFY drawingChanged)
    Q_PROPERTY(QString name READ name NOTIFY loaded)
    Q_PROPERTY(QSize pixels READ pixels NOTIFY loaded)
    Q_PROPERTY(QString crs READ crs NOTIFY loaded)
    Q_PROPERTY(bool metric READ metric NOTIFY loaded)
    Q_PROPERTY(bool referenced READ referenced NOTIFY loaded)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QPointF center READ center NOTIFY moved)
    Q_PROPERTY(double zoom READ zoom NOTIFY moved)
    Q_PROPERTY(double reveal MEMBER reveal NOTIFY revealChanged)
public:
    PhotoRaster();
    QString path() const { return source; }
    QString name() const;
    QSize pixels() const { return size; }
    QString crs() const { return reference; }
    bool metric() const { return metres && referenced(); }
    bool referenced() const { return geo.isInvertible() && !reference.isEmpty(); }
    bool busy() const { return loading; }
    QPointF center() const { return middle; }
    double zoom() const { return scale; }
    int drawingCount() const { return drawing.size(); }
    bool showDrawing() const { return displayDrawing; }
    void setShowDrawing(bool value) { displayDrawing = value; update(); emit drawingChanged(); }
    QString drawingPath() const { return savedDrawing.isEmpty() ? drawingSource : savedDrawing; }
    QJsonObject drawingSnapshot() const;
    void restoreDrawing(const QJsonObject &root, const QString &file);
    void adoptLoaded(const PhotoRaster &other);
    QString selectedHouse() const;
    QVariantList houseVertices() const;
    bool drawingDirty() const { return history.size() != savedDepth; }
    bool canUndoHouse() const { return !history.isEmpty(); }
    Q_INVOKABLE void selectHouse(QPointF pixel);
    Q_INVOKABLE QPointF snapHouse(QPointF pixel) const;
    Q_INVOKABLE bool moveHouseVertex(int index, QPointF pixel);
    Q_INVOKABLE void undoHouse();
    Q_INVOKABLE void markDrawingSaved() { savedDepth = history.size(); emit drawingChanged(); }
    Q_INVOKABLE bool saveDrawing(QString file = {});
    Q_INVOKABLE void openDrawing(QString file = {});
    Q_INVOKABLE void open(QString file = {});
    Q_INVOKABLE void fit();
    Q_INVOKABLE void look(QPointF pixel, double factor);
    Q_INVOKABLE QPointF pixel(QPointF screen) const;
    Q_INVOKABLE QPointF world(QPointF p) const { return geo.map(p); }
    QPointF fromWorld(QPointF p) const { return geo.inverted().map(p); }
    Q_INVOKABLE void compare(PhotoRaster *other, const QTransform &mapping);
    void paint(QPainter *) override;
signals:
    void drawingChanged();
    void loaded();
    void moved();
    void busyChanged();
    void revealChanged();
    void failed(QString message);
private:
    void accept(QString path, QImage image, QSize dimensions, const QVariantMap &info = {});
    void detail();
    struct Shape { QPainterPath path; QColor color; bool point; };
    QList<Shape> drawing;
    // 下标与原始 features、绘制列表一致。环在内部保留闭合点。
    struct House { QJsonObject feature; QList<QPolygonF> rings; };
    struct Edit { int index; House before; };
    QMap<int, House> houses;
    QJsonObject collection;
    QString drawingSource, savedDrawing;
    QList<Edit> history;
    qsizetype savedDepth = 0;
    int selected = -1;
    void clearDrawing();
    bool displayDrawing = true;
    QString source, reference;
    QImage preview, tile;
    QSize size;
    QRect region;
    QTransform geo, overlay;
    QPointer<PhotoRaster> peer;
    QPointF middle;
    double scale = 1, reveal = 0;
    bool metres = false;
    bool loading = false, fetching = false;
    QTimer idle;
    QTemporaryDir cache;
};

