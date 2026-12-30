#include "GISLayerModel.h"

GISLayerModel::GISLayerModel(GISDocument &doc) : document(doc)
{
    connect(&doc, &GISDocument::modelAboutToBeReset, this, &GISLayerModel::beginResetModel);
    connect(&doc, &GISDocument::rowsAboutToBeInserted, this, &GISLayerModel::beginResetModel);
    connect(&doc, &GISDocument::rowsAboutToBeRemoved, this, &GISLayerModel::beginResetModel);
    connect(&doc, &GISDocument::modelReset, this, &GISLayerModel::rebuild);
    connect(&doc, &GISDocument::rowsInserted, this, &GISLayerModel::rebuild);
    connect(&doc, &GISDocument::rowsRemoved, this, &GISLayerModel::rebuild);
    connect(&doc, &GISDocument::dataChanged, this, &GISLayerModel::refresh);
    connect(&doc, &GISDocument::targetsChanged, this, [this] {
        if (!groups.isEmpty()) emit dataChanged(index(0, 0), index(groups.size()-1, 0));
    });
    connect(&doc, &GISDocument::styleChanged, this, [this](int layer) {
        for (int i = 0; i < groups.size(); ++i) {
            if (groups[i].layer != layer) continue;
            auto group = index(i, 0);
            emit dataChanged(group, group);
            if (groups[i].count) emit dataChanged(index(0, 0, group), index(groups[i].count - 1, 0, group));
        }
    });
    beginResetModel();
    rebuild();
}

void GISLayerModel::rebuild()
{
    groups.clear();
    const auto &items = document.items();
    int first = 0;
    for (int layer : document.layerOrder()) {
        int end = first;
        while (end < document.rowCount() && items[end]->layerId() == layer) ++end;
        groups.prepend({layer, first, end - first});
        first = end;
    }
    endResetModel();
}

void GISLayerModel::refresh(const QModelIndex &first, const QModelIndex &last)
{
    for (int i = 0; i < groups.size(); ++i) {
        const auto &g = groups[i];
        const int start = qMax(0, first.row() - g.first);
        const int end = qMin(g.count - 1, last.row() - g.first);
        if (start > end) continue;
        const auto group = index(i, 0);
        emit dataChanged(index(start, 0, group), index(end, 0, group));
        if (last.column() == 7) emit dataChanged(group, group, {Qt::CheckStateRole});
    }
}

QModelIndex GISLayerModel::layerIndex(int documentRow) const
{
    for (int i = 0; i < groups.size(); ++i) {
        int child = documentRow - groups[i].first;
        if (child >= 0 && child < groups[i].count) return index(child, 0, index(i, 0));
    }
    return {};
}

bool GISLayerModel::hasType(const QString &type) const
{
    for (const auto &g : groups)
        if (g.count && document.items()[g.first]->type() == type) return true;
    return false;
}

// internalId 为 0 表示图层，子项用父行号加 1 标识所属图层。
QModelIndex GISLayerModel::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent)) return {};
    return createIndex(row, column, quintptr(parent.row() + 1));
}

QModelIndex GISLayerModel::parent(const QModelIndex &idx) const
{
    return idx.internalId() ? index(int(idx.internalId()) - 1, 0) : QModelIndex();
}

int GISLayerModel::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid()) return groups.size();
    return parent.internalId() ? 0 : groups[parent.row()].count;
}

QHash<int, QByteArray> GISLayerModel::roleNames() const
{
    return {{Qt::DisplayRole, "display"}, {Qt::CheckStateRole, "visibilityState"},
            {Qt::UserRole, "featureId"}, {Qt::UserRole + 1, "layerNumber"},
            {Qt::UserRole + 2, "symbolStyle"}, {Qt::UserRole + 3, "sourceColor"}};
}

QVariant GISLayerModel::data(const QModelIndex &idx, int role) const
{
    if (!idx.isValid()) return {};
    const bool child = idx.internalId() != 0;
    const Group &g = groups[child ? int(idx.internalId()) - 1 : idx.row()];
    const auto &items = document.items();
    const auto *f = g.count ? items[g.first + (child ? idx.row() : 0)].get() : nullptr;
    if (role == Qt::UserRole + 2) return document.style(g.layer).values();
    if (role == Qt::UserRole + 3) return f ? f->symbolColor() : QColor("#2964d9");
    if (role == Qt::UserRole + 1) return g.layer;
    if (role == Qt::UserRole) return child ? f->featureId() : 0;
    if (role == Qt::CheckStateRole) {
        if (!f) return -1;
        if (!child)
            for (int i = 1; i < g.count; ++i)
                if (items[g.first + i]->isVisible() != f->isVisible()) return int(Qt::PartiallyChecked);
        return int(f->isVisible() ? Qt::Checked : Qt::Unchecked);
    }
    if (role != Qt::DisplayRole) return {};
    if (!child) return QString("%1  (%2)%3").arg(document.layerName(g.layer)).arg(g.count)
        .arg(document.style(g.layer).labels ? "  ·  标注" : "");
    return QString("%1 · %2").arg(f->featureId()).arg(f->featureName());
}

Qt::ItemFlags GISLayerModel::flags(const QModelIndex &idx) const
{
    return idx.isValid() ? QAbstractItemModel::flags(idx) | Qt::ItemIsUserCheckable : Qt::NoItemFlags;
}

bool GISLayerModel::setData(const QModelIndex &idx, const QVariant &value, int role)
{
    if (!idx.isValid() || role != Qt::CheckStateRole) return false;
    const bool child = idx.internalId() != 0;
    const Group &g = groups[child ? int(idx.internalId()) - 1 : idx.row()];
    if (!g.count) return false;
    int first = g.first + (child ? idx.row() : 0);
    document.setVisibility(first, child ? first : first + g.count - 1, value.toInt() == Qt::Checked);
    return true;
}
