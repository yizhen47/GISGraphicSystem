#pragma once
#include "GISDocument.h"

// 树的第一层是独立图层，第二层直接引用文档的连续行。
class GISLayerModel : public QAbstractItemModel
{
    Q_OBJECT
public:
    explicit GISLayerModel(GISDocument &document);
    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex & = {}) const override { return 1; }
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QModelIndex layerIndex(int documentRow) const;
    bool hasType(const QString &type) const;

private:
    struct Group { int layer, first, count; };
    GISDocument &document;
    QList<Group> groups;
    void rebuild();
    void refresh(const QModelIndex &first, const QModelIndex &last);
};
