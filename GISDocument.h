#pragma once
#include "GISFeature.h"
#include <QAbstractTableModel>
#include <QList>
#include <QSet>
#include <QUndoStack>
#include <array>
#include <vector>

// 文档拥有所有要素。属性表按绘制顺序读取，每个要素占一行。
class GISDocument : public QAbstractTableModel
{
    Q_OBJECT
public:
    using FeatureList = std::vector<std::unique_ptr<GISFeature>>;
    const FeatureList &items() const { return features; }
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    int rowOf(const GISFeature *feature) const;
    void setVisibility(int first, int last, bool visible);
    int layerCount() const { return int(layers.byId.size()); }
    int geometry(int id) const { return id >= 0 && id < layerCount() ? layers.byId[id].geometry : -1; }
    QString layerName(int id) const { return id >= 0 && id < layerCount() ? layers.byId[id].name : QString{}; }
    QList<int> layerOrder() const { return layers.order; } // 底到顶
    int targetLayer(int geometry) const { return geometry >= 0 && geometry < 3 ? layers.targets[geometry] : -1; }
    void setTargetLayer(int id);
    QString createLayer(QString name, int geometry);
    QString renameLayer(int id, QString name);
    void moveLayer(int id, int toIndex);
    const GISLayerStyle &style(int id) const { return layers.byId.at(id).style; }
    void changeStyle(int layer, const GISLayerStyle &style);
    void reset(bool example);
    bool insert(const QString &type, const QPolygonF &points, QColor color);
    using Selection = QSet<GISFeature *>;
    struct DragItem { GISFeature *feature; std::unique_ptr<GISFeature> original; };
    using DragItems = std::vector<DragItem>;
    void remove(const Selection &selection);
    void setField(const Selection &selection, const QString &key, const QVariant &value);
    void commitDrag(DragItems &drag);
    QString edit(GISFeature *feature, int id, QString name, QString color, double lon, double lat);
    QVariantList query() const;
    GISDocument();
    bool modified() const { return !history.isClean(); }
    void markSaved() { history.setClean(); }
    bool canUndo() const { return history.canUndo(); }
    bool canRedo() const { return history.canRedo(); }
    Selection replay(bool redo, bool &refit);

    struct ViewState {
        QPointF center;
        double zoom = 1;
        bool example = false;
    };
    QByteArray toProject(const ViewState &state) const;
    bool fromProject(const QByteArray &data, ViewState &state);
    QByteArray toText() const;
    bool fromText(const QByteArray &text);
    QByteArray toCsv(const QString &type) const;
    QString appendData(const QString &format, const QByteArray &data);

signals:
    void styleChanged(int layer);
    void targetsChanged();
    void modifiedChanged();

private:
    struct Layer {
        QString name;
        int geometry;
        GISLayerStyle style;
    };
    struct Layers {
        QList<Layer> byId{{"面图层", 0, {}}, {"线图层", 1, {}}, {"点图层", 2, {}}};
        QList<int> order{0, 1, 2};
        std::array<int, 3> targets{0, 1, 2};
    } layers;
    QString checkLayerName(const QString &name, int exceptId) const;
    QList<int> layerRanks() const;
    class Command;
    FeatureList features;
    int nextId = 1;
    QUndoStack history;
    void importBatch(FeatureList items, int next);
    void sortFeatures();
    void replace(FeatureList loaded, Layers newLayers);
};
