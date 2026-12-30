#pragma once
#include "GISLayerModel.h"
#include <QQuickPaintedItem>
#include <QSortFilterProxyModel>
#include <optional>

// 全部要素、单图层、识别结果共用一张属性表，保留源文档的行映射。
class GISAttributeFilter : public QSortFilterProxyModel
{
public:
    explicit GISAttributeFilter(GISDocument &source) : document(source) { setSourceModel(&source); }
    void show(int layer, std::optional<QPointF> hit = {});
    void refine(QString search, int visibility, int column, QString minimum, QString maximum);
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;
protected:
    bool filterAcceptsRow(int row, const QModelIndex &) const override;
private:
    GISDocument &document;
    QString search;
    int visibility = 0;
    int field = -1;
    double lower = 0, upper = 0;
    int layer = -1;
    std::optional<QPointF> hit;
};

class GISView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool example READ isExample NOTIFY changed)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(bool empty READ isEmpty NOTIFY layersChanged)
    Q_PROPERTY(QString tool READ tool NOTIFY changed)
    Q_PROPERTY(int vertexCount READ vertexCount NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(double pixelsPerMeter READ pixelsPerMeter NOTIFY viewChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY navigationChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY navigationChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY changed)
    Q_PROPERTY(QVariantMap selection READ attributes NOTIFY changed)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY changed)
    Q_PROPERTY(QList<int> selectedIds READ selectedIds NOTIFY changed)
    Q_PROPERTY(bool snapping READ snapping WRITE setSnapping NOTIFY snappingChanged)
    Q_PROPERTY(QString snapLabel READ snapLabel NOTIFY snapChanged)
    Q_PROPERTY(QPointF snapScreen READ snapScreen NOTIFY snapChanged)
    Q_PROPERTY(bool measuring READ measuring NOTIFY changed)
    Q_PROPERTY(QVariantMap measurement READ measurement NOTIFY statusChanged)
    Q_PROPERTY(QAbstractItemModel *attributeModel READ attributeModel CONSTANT)
    Q_PROPERTY(QAbstractItemModel *layerModel READ layerModel CONSTANT)
    Q_PROPERTY(int selectedRow READ selectedRow NOTIFY changed)
    Q_PROPERTY(QStringList layerTypes READ layerTypes NOTIFY layersChanged)
public:
    GISView();
    bool isExample() const { return demo; }
    bool modified() const { return document.modified(); }
    bool isEmpty() const { return document.items().empty(); }
    QString tool() const { return mode; }
    int vertexCount() const { return draft.size(); }
    double zoom() const { return magnification; }
    Q_INVOKABLE void newProject(bool example);
    Q_INVOKABLE void setTool(QString kind);
    Q_INVOKABLE void addVertex(QPointF screen, bool bypass = false);
    Q_INVOKABLE void preview(QPointF screen, bool bypass = false);
    Q_INVOKABLE void clearSnap();
    bool snapping() const { return snapEnabled; }
    void setSnapping(bool value);
    QString snapLabel() const { return snapText; }
    QPointF snapScreen() const { return snapPosition; }
    bool measuring() const { return mode == "测距" || mode == "测面"; }
    QVariantMap measurement() const;
    Q_INVOKABLE void finish();
    bool canUndo() const;
    bool canRedo() const;
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void undoVertex();
    double pixelsPerMeter() const { return GISFeature::scale * magnification; }
    bool canGoBack() const { return navigation.canUndo(); }
    bool canGoForward() const { return navigation.canRedo(); }
    Q_INVOKABLE void previousExtent() { navigation.undo(); }
    Q_INVOKABLE void nextExtent() { navigation.redo(); }
    Q_INVOKABLE void pan(QPointF delta, bool continuing = false);
    Q_INVOKABLE void zoomAt(double factor, QPointF anchor, bool wheel = false);
    Q_INVOKABLE void zoomBox(QPointF start, QPointF end, bool out);
    Q_PROPERTY(QList<int> layerOrder READ layerOrder NOTIFY layersChanged)
    Q_PROPERTY(QList<int> targets READ targets NOTIFY layersChanged)
    QList<int> layerOrder() const { return document.layerOrder(); }
    QList<int> targets() const { return {document.targetLayer(0),document.targetLayer(1),document.targetLayer(2)}; }
    Q_INVOKABLE QString layerName(int id) const { return id >= 0 && id < document.layerCount() ? document.layerName(id) : QString(); }
    Q_INVOKABLE int layerGeometry(int id) const { return id >= 0 && id < document.layerCount() ? document.geometry(id) : -1; }
    Q_INVOKABLE QString saveLayer(int id, QString name, int geometry);
    Q_INVOKABLE void moveLayer(int id, int toIndex);
    Q_INVOKABLE void targetLayer(int id);
    Q_INVOKABLE QString editField(QString key, int type, QString text);
    Q_INVOKABLE QStringList fieldNames() const;
    Q_INVOKABLE void exportGeoJson(int id);
    Q_INVOKABLE void zoomLayer(int layer);
    Q_INVOKABLE void zoomSelected();
    Q_INVOKABLE QVariantMap layerStyle(int layer) const;
    Q_INVOKABLE bool applyStyle(int layer, const QVariantMap &values);
    Q_INVOKABLE QModelIndex filterTable(int layer);
    Q_INVOKABLE void filterRows(QString search, int visibility, int column, QString minimum, QString maximum);
    Q_INVOKABLE void sortRows(int column, bool descending);
    Q_INVOKABLE void selectResults(int mode = 0);
    Q_INVOKABLE bool identify(QPointF screen);
    Q_INVOKABLE void fullExtent();
    void paint(QPainter *painter) override;
    QString status() const;
    bool hasSelection() const { return !marked.isEmpty(); }
    int selectionCount() const { return marked.size(); }
    QList<int> selectedIds() const;
    Q_INVOKABLE void selectBox(QPointF start, QPointF end, bool toggle);
    Q_INVOKABLE void clearSelection() { select(nullptr); }
    QAbstractItemModel *attributeModel() { return &table; }
    QAbstractItemModel *layerModel() { return &layers; }
    int selectedRow() const { return document.rowOf(selected); }
    QStringList layerTypes() const;
    Q_INVOKABLE QModelIndex selectedLayerIndex() const { return layers.layerIndex(selectedRow()); }
    Q_INVOKABLE QPointF coordinates(QPointF screen) const;
    Q_INVOKABLE void selectAt(QPointF screen, bool rightButton);
    Q_INVOKABLE void dragTo(QPointF screen, bool bypass = false);
    Q_INVOKABLE void endDrag(bool cancel = false);
    Q_INVOKABLE void createSample(QString type);
    Q_INVOKABLE void deleteFeature();
    Q_INVOKABLE QVariantMap attributes() const;
    Q_INVOKABLE QString editFeature(int id, QString name, QString color, double lon, double lat);
    Q_INVOKABLE QVariantList query() const;
    Q_INVOKABLE void locatePair(int first, int second);
    Q_INVOKABLE void selectRow(int id, bool keepTool = false);
    Q_INVOKABLE void saveProject();
    Q_INVOKABLE void openProject();
    Q_INVOKABLE void save();
    Q_INVOKABLE void load();
    Q_INVOKABLE void addData(QString format);
    Q_INVOKABLE void exportCsv(QString type);

signals:
    void changed();
    void modifiedChanged();
    void statusChanged();
    void viewChanged();
    void navigationChanged();
    void layersChanged();
    void snapChanged();
    void snappingChanged();
    void message(QString text);

private:
    GISDocument document;
    GISLayerModel layers{document};
    GISAttributeFilter table{document};
    class ExtentCommand;
    QUndoStack navigation;
    enum Gesture { Single, Pan, Wheel };
    void navigate(QPointF target, double zoom, Gesture gesture = Single, bool continuing = false);
    GISDocument::Selection marked;
    GISFeature *selected = nullptr; // 仅在单选时指向文档要素
    void setSelection(GISDocument::Selection features);
    void beginDrag();
    void replay(bool redo);
    void displayDocument(const GISDocument::ViewState &state);
    void refreshZoom();
    void drawLabels(QPainter *painter) const;
    GISDocument::DragItems dragItems;
    int dragVertex = -1;
    GeoCoord lastGeo;
    int queryFirst = 0, querySecond = 0;
    void fitExtent(const QPolygonF &points);
    bool demo = false;
    QString mode = "选择";
    QPolygonF draft;  // 正在绘制的顶点也保存为地理坐标
    QUndoStack draftHistory;
    QPolygonF measured;
    bool snapEnabled = false;
    QString snapText;
    QPointF snapPosition;
    GeoCoord resolveSnap(GeoCoord target, bool bypass);
    GeoCoord cursorGeo;
    GeoCoord center;
    double magnification = 1.0;
    void insertFeature(const QString &kind, const QPolygonF &points, QColor color);
    QPointF origin() const;
    void select(GISFeature *feature);
};

// 属性预览和图例调用与地图相同的绘制实现。
class GISSymbolPreview : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int geometryType MEMBER layer NOTIFY symbolChanged)
    Q_PROPERTY(QVariantMap symbol MEMBER symbol NOTIFY symbolChanged)
    Q_PROPERTY(QColor sourceColor MEMBER sourceColor NOTIFY symbolChanged)
public:
    GISSymbolPreview() { connect(this, &GISSymbolPreview::symbolChanged, this, [this] { update(); }); }
    void paint(QPainter *painter) override;
signals:
    void symbolChanged();
private:
    int layer = -1;
    QVariantMap symbol;
    QColor sourceColor;
};
