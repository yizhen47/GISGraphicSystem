#include "GISDocument.h"
#include <algorithm>
#include <climits>
#include <QJsonDocument>
#include <QJsonObject>

GISDocument::GISDocument()
{
    connect(&history, &QUndoStack::cleanChanged, this, &GISDocument::modifiedChanged);
}

int GISDocument::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(features.size());
}

int GISDocument::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : 10;
}

QVariant GISDocument::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || role != Qt::DisplayRole) return {};
    const auto &f = features[index.row()];
    switch (index.column()) {
    case 0: return f->id;
    case 1: return f->name;
    case 2: return f->type();
    case 3: return f->color.name();
    case 4: return int(f->vertices.size()) - (f->type() == "面" ? 1 : 0);
    case 5: return f->type() == "点" ? "—" : QString::number(f->length(), 'f', 2);
    case 6: return f->type() == "面" ? QString::number(GISPolygon::area(f->vertices), 'f', 2) : "—";
    case 7: return f->visible ? "显示" : "隐藏";
    case 8: return layerName(f->layerId());
    case 9: return f->properties.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(f->properties)).toJson(QJsonDocument::Compact));
    default: return {};
    }
}

int GISDocument::rowOf(const GISFeature *feature) const
{
    if (!feature) return -1;
    for (int i = 0; i < rowCount(); ++i)
        if (features[i].get() == feature) return i;
    return -1;
}

void GISDocument::setVisibility(int first, int last, bool visible)
{
    if (first < 0 || last < first || last >= rowCount()) return;
    bool changed = false;
    for (int row = first; row <= last; ++row) {
        if (features[row]->isVisible() == visible) continue;
        features[row]->setVisible(visible);
        changed = true;
    }
    if (!changed) return;
    // 显隐随工程保存，但不在编辑历史中，撤回几何编辑也不能回到保存点。
    history.resetClean();
    emit dataChanged(index(first, 7), index(last, 7));
}

// QUndoStack 在 push 时立即调用 redo。删除和撤销新增时，命令接管被移出的要素。
class GISDocument::Command : public QUndoCommand
{
public:
    enum Kind { Add, Remove, Modify, Import, Style, CreateLayer, RenameLayer, MoveLayer };
    Command(GISDocument &doc, Kind kind, int row, int next, std::unique_ptr<GISFeature> item = {})
        : doc(doc), kind(kind), row(row), next(next), item(std::move(item)) {}
    void undo() override { apply(false); }
    void redo() override { apply(true); }

    GISDocument &doc;
    const Kind kind;
    const int row;
    int next;
    std::unique_ptr<GISFeature> item;
    FeatureList batch;
    QSet<int> importedIds;
    Layer layer;
    int position = -1;
    int target = -1;

    bool isLayerCommand() const {
        return kind == CreateLayer || kind == RenameLayer || kind == MoveLayer;
    }

private:
    void apply(bool forward)
    {
        if (kind == Style) {
            std::swap(doc.layers.byId[row].style, layer.style);
            emit doc.styleChanged(row);
            return;
        }
        if (isLayerCommand()) {
            auto &layers = doc.layers;
            const int id = row;
            doc.beginResetModel();
            bool changedTarget = false;
            if (kind == CreateLayer) {
                if (forward) {
                    layers.byId.append(layer);
                    layers.order.insert(position, id);
                } else {
                    layers.order.removeAt(position);
                    layers.byId.removeLast();
                }
                int &current = layers.targets[layer.geometry];
                // 手动切换目标不进历史，撤销时只替换即将移除的目标。
                if (forward || current == id) {
                    changedTarget = current != target;
                    std::swap(current, target);
                } else {
                    target = current;
                }
            } else if (kind == RenameLayer) {
                layers.byId[id].name.swap(layer.name);
            } else {
                int from = int(layers.order.indexOf(id));
                layers.order.move(from, position);
                position = from;
                doc.sortFeatures();
            }
            doc.endResetModel();
            if (changedTarget) emit doc.targetsChanged();
            return;
        }
        auto &items = doc.features;
        std::swap(doc.nextId, next);
        if (kind == Import) {
            // 批量追加可能同时改变三个图层，整批共享一条历史。
            doc.beginResetModel();
            if (forward) {
                std::move(batch.begin(), batch.end(), std::back_inserter(items));
                batch.clear();
                doc.sortFeatures();
            } else {
                auto first = std::stable_partition(items.begin(), items.end(), [&](const auto &f) {
                    return !importedIds.contains(f->featureId());
                });
                std::move(first, items.end(), std::back_inserter(batch));
                items.erase(first, items.end());
            }
            doc.endResetModel();
        } else if (kind == Modify) {
            // 保持对象地址、缩放、选中与显隐不变，只交换可编辑字段。
            auto &f = *items[row];
            std::swap(f.id, item->id);
            std::swap(f.name, item->name);
            std::swap(f.color, item->color);
            f.vertices.swap(item->vertices);
            f.properties.swap(item->properties);
            emit doc.dataChanged(doc.index(row, 0), doc.index(row, 9));
        } else if ((kind == Add) == forward) {
            doc.beginInsertRows({}, row, row);
            items.insert(items.begin() + row, std::move(item));
            doc.endInsertRows();
        } else {
            doc.beginRemoveRows({}, row, row);
            item = std::move(items[row]);
            item->setSelected(false);
            items.erase(items.begin() + row);
            doc.endRemoveRows();
        }
    }
};

void GISDocument::setTargetLayer(int id)
{
    const int type = geometry(id);
    if (type < 0 || layers.targets[type] == id) return;
    layers.targets[type] = id;
    history.resetClean();
    emit targetsChanged();
}

QString GISDocument::checkLayerName(const QString &name, int exceptId) const
{
    if (name.isEmpty()) return "请输入图层名称。";
    for (int id = 0; id < layerCount(); ++id)
        if (id != exceptId && layerName(id) == name) return "图层名称已被使用。";
    return {};
}

QString GISDocument::createLayer(QString name, int type)
{
    if (type < 0 || type > 2) return "无效的几何类型。";
    name = name.trimmed();
    const auto error = checkLayerName(name, -1);
    if (!error.isEmpty()) return error;
    const int id = layerCount();
    auto *command = new Command(*this, Command::CreateLayer, id, nextId);
    command->layer = {name, type, {}};
    command->target = id;
    int pos = layerCount();
    while (pos > 0 && geometry(layers.order[pos - 1]) != type) --pos;
    command->position = pos;
    history.push(command);
    return {};
}

QString GISDocument::renameLayer(int id, QString name)
{
    if (geometry(id) < 0) return "无效的图层编号。";
    name = name.trimmed();
    if (name == layerName(id)) return {};
    const auto error = checkLayerName(name, id);
    if (!error.isEmpty()) return error;
    auto *command = new Command(*this, Command::RenameLayer, id, nextId);
    command->layer.name = name;
    history.push(command);
    return {};
}

void GISDocument::moveLayer(int id, int toIndex)
{
    if (geometry(id) < 0 || toIndex < 0 || toIndex >= layerCount() || layers.order[toIndex] == id) return;
    auto *command = new Command(*this, Command::MoveLayer, id, nextId);
    command->position = toIndex;
    history.push(command);
}

void GISDocument::changeStyle(int layer, const GISLayerStyle &style)
{
    if (geometry(layer) < 0 || this->style(layer).values() == style.values()) return;
    auto *command = new Command(*this, Command::Style, layer, nextId);
    command->layer.style = style;
    history.push(command);
}

void GISDocument::reset(bool example)
{
    FeatureList initial;
    if (example) {
        // 指导书第 4 步的初始数据，普通工程不预置要素。
        initial.push_back(std::make_unique<GISPolygon>(3, "地块", Qt::blue,
                           QPolygonF{{25, 5}, {30, 10}, {25, 15}, {20, 10}}));
        initial.push_back(std::make_unique<GISLine>(2, "道路", Qt::green,
                           QPolygonF{{10, 5}, {15, 10}, {20, 5}}));
        initial.push_back(std::make_unique<GISPoint>(1, "测量点", Qt::red, QPolygonF{{5, 5}}));
    }
    replace(std::move(initial), {});
}

QList<int> GISDocument::layerRanks() const
{
    QList<int> rank(layerCount());
    for (int i = 0; i < layerCount(); ++i) rank[layers.order[i]] = i;
    return rank;
}

void GISDocument::sortFeatures()
{
    const auto rank = layerRanks();
    std::stable_sort(features.begin(), features.end(), [&](const auto &a, const auto &b) {
        return rank[a->layerId()] < rank[b->layerId()];
    });
}

bool GISDocument::insert(const QString &kind, const QPolygonF &points, QColor color)
{
    int id = nextId;
    // 已导入最大合法编号时从空缺中取号，不让后续绘图失效。
    if (id == INT_MAX) {
        QSet<int> used;
        for (const auto &f : features) used.insert(f->featureId());
        id = 1;
        while (id < INT_MAX && used.contains(id)) ++id;
        if (id == INT_MAX) return false;
    }
    QString name = kind + QString::number(id);
    std::unique_ptr<GISFeature> item;
    if (kind == "点") item = std::make_unique<GISPoint>(id, name, color, points);
    else if (kind == "线") item = std::make_unique<GISLine>(id, name, color, points);
    else if (kind == "面") item = std::make_unique<GISPolygon>(id, name, color, points);
    else return false;
    item->ownerLayer = targetLayer(item->layer());
    const auto rank = layerRanks();
    auto pos = std::upper_bound(features.begin(), features.end(), rank[item->layerId()],
                                [&](int value, const auto &f) { return value < rank[f->layerId()]; });
    history.push(new Command(*this, Command::Add, int(pos - features.begin()), std::max(nextId, id + 1), std::move(item)));
    return true;
}

void GISDocument::remove(const Selection &selection)
{
    // 从后向前删除，撤销按相反顺序插回，原行号和绘制顺序保持不变。
    if (selection.size() > 1) history.beginMacro("批量删除");
    for (int row = rowCount() - 1; row >= 0; --row)
        if (selection.contains(features[row].get()))
            history.push(new Command(*this, Command::Remove, row, nextId));
    if (selection.size() > 1) history.endMacro();
}

void GISDocument::setField(const Selection &selection, const QString &key, const QVariant &value)
{
    bool started = false;
    for (int row = 0; row < rowCount(); ++row) {
        const auto &f = features[row];
        if (!selection.contains(f.get())) continue;
        const auto old = f->properties.value(key);
        if (old.metaType() == value.metaType() && old == value && (value.isValid() || !f->properties.contains(key))) continue;
        auto after = f->clone();
        if (value.isValid()) after->properties.insert(key, value);
        else after->properties.remove(key);
        if (!started) { history.beginMacro("修改自定义属性"); started = true; }
        history.push(new Command(*this, Command::Modify, row, nextId, std::move(after)));
    }
    if (started) history.endMacro();
}

void GISDocument::commitDrag(DragItems &drag)
{
    if (drag.size() > 1) history.beginMacro("批量移动");
    for (auto &item : drag) {
        // 撤回鼠标预览，交给命令正式提交新位置。
        item.feature->vertices.swap(item.original->vertices);
        history.push(new Command(*this, Command::Modify, rowOf(item.feature), nextId, std::move(item.original)));
    }
    if (drag.size() > 1) history.endMacro();
}

void GISDocument::importBatch(FeatureList items, int next)
{
    auto command = new Command(*this, Command::Import, -1, next);
    for (const auto &f : items) command->importedIds.insert(f->id);
    command->batch = std::move(items);
    history.push(command);
}

QString GISDocument::edit(GISFeature *selected, int id, QString name, QString color, double lon, double lat)
{
    if (!selected || id <= 0 || id >= 2147483647)
        return "请输入有效的正整数 ID";
    for (const auto &item : features)
        if (item.get() != selected && item->id == id)
            return "这个 ID 已被使用";
    if (name.trimmed().isEmpty() || name.contains('\t'))
        return "请填写名称，不要使用制表符";
    if (!QColor::isValidColorName(color) || color.size() != 7 || !color.startsWith('#'))
        return "颜色格式示例：#0088ff";
    if (!qIsFinite(lon) || !qIsFinite(lat) || qAbs(lon) > 180 || qAbs(lat) > 90)
        return "请检查经纬度";
    GeoCoord target((lon - 116) * 100000, (lat - 39) * 100000);
    // 对话框只显示九位小数，单改名称或颜色时保留原来的精确坐标。
    if (QLineF(target, selected->vertices.first()).length() < 0.000071)
        target = selected->vertices.first();
    if (selected->id == id && selected->name == name.trimmed() && selected->color == QColor(color)
        && target == selected->vertices.first()) return {};
    auto after = selected->clone();
    after->Move(target - selected->vertices.first());
    after->id = id;
    after->name = name.trimmed();
    after->color = QColor(color);
    history.push(new Command(*this, Command::Modify, rowOf(selected), std::max(nextId, id + 1), std::move(after)));
    return {};
}

GISDocument::Selection GISDocument::replay(bool redo, bool &refit)
{
    refit = false;
    if (redo ? !canRedo() : !canUndo()) return {};
    const auto *step = history.command(history.index() - (redo ? 0 : 1));
    if (redo) history.redo();
    else history.undo();
    Selection restored;
    // Qt 的宏命令本身不是 Command。重放完毕后再按子命令取回可见要素。
    for (int i = 0; i < qMax(1, step->childCount()); ++i) {
        const auto *command = static_cast<const Command *>(step->childCount() ? step->child(i) : step);
        if (command->kind == Command::Style || command->isLayerCommand()) continue;
        if (command->kind == Command::Import) { refit = true; continue; }
        if (command->kind == (redo ? Command::Remove : Command::Add)) continue;
        auto *f = features[command->row].get();
        if (f->isVisible()) restored.insert(f);
    }
    return restored;
}

QVariantList GISDocument::query() const
{
    QVariantList result;
    for (const auto &a : features) {
        if (!a->visible) continue;
        for (const auto &b : features) {
            if (!b->visible) continue;
            QString label;
            if (a->type() == "点") {
                auto polygon = dynamic_cast<const GISPolygon *>(b.get());
                if (polygon && polygon->contains(a->vertices.first()))
                    label = QString("点 #%1 在面 #%2 内").arg(a->id).arg(b->id);
            } else if (a->id < b->id) {
                auto line = dynamic_cast<const GISLine *>(a.get());
                auto other = dynamic_cast<const GISLine *>(b.get());
                if (line && other && line->intersects(*other))
                    label = QString("线 #%1 与线 #%2 相交").arg(a->id).arg(b->id);
            }
            if (!label.isEmpty())
                result.append(QVariantMap{{"label", label}, {"first", a->id}, {"second", b->id}});
        }
    }
    return result;
}
