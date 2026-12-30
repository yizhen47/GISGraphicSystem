#include "GISView.h"
#include <QRandomGenerator>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QPointer>
#include <QElapsedTimer>
#include <algorithm>
#include <limits>

// 临时顶点和已完成要素使用独立的 Qt 撤销栈，完成或取消草稿时清空前者。
class AddVertexCommand : public QUndoCommand
{
public:
    AddVertexCommand(QPolygonF &draft, QPointF point) : draft(draft), point(point) {}
    void undo() override { draft.removeLast(); }
    void redo() override { draft.append(point); }
private:
    QPolygonF &draft;
    QPointF point;
};

// 记录地图中心和缩放。范围导航不修改文档，也不消耗编辑撤销记录。
class GISView::ExtentCommand : public QUndoCommand
{
public:
    ExtentCommand(GISView &view, QPointF center, double zoom, Gesture gesture, bool continuing)
        : view(view), center(center), zoom(zoom), gesture(gesture), continuing(continuing) { timer.start(); }
    int id() const override { return gesture == Single ? -1 : int(gesture); }
    bool mergeWith(const QUndoCommand *other) override
    {
        // Qt 在合并前已经应用新范围。一次拖动或连续滚轮只保留最初的范围。
        const auto *next = static_cast<const ExtentCommand *>(other);
        if (gesture == Wheel) return timer.restart() < 300;
        return next->continuing;
    }
    void redo() override
    {
        std::swap(view.center, center);
        std::swap(view.magnification, zoom);
        if (view.magnification != zoom) view.refreshZoom();
        else {
            view.update();
            emit view.viewChanged();
        }
    }
    void undo() override { redo(); }
private:
    GISView &view;
    QPointF center;
    double zoom;
    Gesture gesture;
    bool continuing;
    QElapsedTimer timer;
};

void GISAttributeFilter::show(int layerNumber, std::optional<QPointF> localPoint)
{
    layer = layerNumber;
    hit = localPoint;
    sort(-1);
    refine({}, 0, -1, {}, {});
}

void GISAttributeFilter::refine(QString text, int state, int column, QString minimum, QString maximum)
{
    search = text.trimmed();
    visibility = state;
    field = column;
    lower = minimum.isEmpty() ? 0 : minimum.toDouble();
    upper = maximum.isEmpty() ? std::numeric_limits<double>::max() : maximum.toDouble();
    invalidateFilter();
}

// 面积和长度按原始数值筛选排序，空值不是零，升降序均置于末尾。
static std::optional<double> metric(const GISFeature &f, int column)
{
    if (column == 5 && f.layer() != 2) return f.length();
    if (column == 6 && f.layer() == 0) return GISPolygon::area(f.points());
    return {};
}

bool GISAttributeFilter::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    const int col = left.column();
    if (col != 5 && col != 6) return QSortFilterProxyModel::lessThan(left, right);
    const auto a = metric(*document.items()[left.row()], col);
    const auto b = metric(*document.items()[right.row()], col);
    if (a && b) return *a < *b;
    if (!a && !b) return false;
    return sortOrder() == Qt::AscendingOrder ? a.has_value() : b.has_value();
}

bool GISAttributeFilter::filterAcceptsRow(int row, const QModelIndex &) const
{
    const auto &f = document.items()[row];
    if (layer == -2 && !f->isSelected()) return false;
    if (layer >= 0 && layer != f->layerId()) return false;
    if (visibility && f->isVisible() != (visibility == 1)) return false;
    if (!search.isEmpty() && !QString::number(f->featureId()).contains(search)
        && !f->featureName().contains(search, Qt::CaseInsensitive)
        && !document.layerName(f->layerId()).contains(search, Qt::CaseInsensitive)
        && !document.data(document.index(row, 9)).toString().contains(search, Qt::CaseInsensitive)) return false;
    if (field >= 0) {
        const auto value = metric(*f, field);
        if (!value || *value < lower || *value > upper) return false;
    }
    return !hit || (f->isVisible() && f->IsClicked(*hit, document.style(f->layerId())));
}

void GISView::filterRows(QString search, int visibility, int column, QString minimum, QString maximum)
{
    table.refine(search, visibility, column, minimum, maximum);
}

void GISView::sortRows(int column, bool descending)
{
    table.sort(column, descending ? Qt::DescendingOrder : Qt::AscendingOrder);
}

void GISView::selectResults(int mode)
{
    // 先固定代理行对应的对象，再改变显隐；否则「仅隐藏」会在遍历中缩短。
    GISDocument::Selection results;
    for (int i = 0; i < table.rowCount(); ++i) {
        const int row = table.mapToSource(table.index(i, 0)).row();
        results.insert(document.items()[row].get());
    }
    if (results.isEmpty() && mode != 3) return;
    // 切换到选择工具会清空 marked，先合并选择集。
    switch (mode) {
    case 0: break;
    case 1: results.unite(marked); break;
    case 2: results = marked - results; break;
    case 3: results.intersect(marked); break;
    default: return;
    }
    setTool("选择");
    if (mode == 0 || mode == 1) {
        for (int row = 0; row < document.rowCount(); ++row) {
            auto *f = document.items()[row].get();
            if (results.contains(f) && !f->isVisible()) document.setVisibility(row, row, true);
        }
    }
    setSelection(std::move(results));
    zoomSelected();
}

GISView::GISView()
{
    navigation.setUndoLimit(50);
    connect(&document, &GISDocument::targetsChanged, this, &GISView::layersChanged);
    connect(&document, &GISDocument::modifiedChanged, this, &GISView::modifiedChanged);
    connect(&document, &GISDocument::styleChanged, this, [this] { update(); emit changed(); });
    connect(this, &GISView::viewChanged, this, &GISView::clearSnap);
    connect(&navigation, &QUndoStack::canUndoChanged, this, &GISView::navigationChanged);
    connect(&navigation, &QUndoStack::canRedoChanged, this, &GISView::navigationChanged);
    connect(this, &GISView::changed, this, &GISView::statusChanged);
    connect(&layers, &GISLayerModel::modelReset, this, &GISView::layersChanged);
    connect(&document, &GISDocument::dataChanged, this, [this](const QModelIndex &first) {
        if (first.column() != 7) return;
        clearSnap();
        auto visible = marked;
        visible.removeIf([](auto *f) { return !f->isVisible(); });
        if (visible.size() != marked.size()) setSelection(std::move(visible));
        if (queryFirst) {
            for (const auto &f : document.items())
                if (!f->isVisible() && (f->featureId() == queryFirst || f->featureId() == querySecond)) {
                    select(nullptr);
                    break;
                }
        }
        update();
    });
}

void GISView::newProject(bool example)
{
    document.reset(example);
    displayDocument({example ? QPointF(17.5, 10) : QPointF(), 1, example});
}

void GISView::displayDocument(const GISDocument::ViewState &state)
{
    selected = nullptr;
    marked.clear();
    measured.clear();
    dragItems.clear();
    dragVertex = -1;
    queryFirst = querySecond = 0;
    draft.clear();
    draftHistory.clear();
    mode = "选择";
    navigation.clear();
    table.show(-1);
    center = state.center;
    magnification = state.zoom;
    demo = state.example;
    refreshZoom();
    emit changed();
}

QPointF GISView::origin() const
{
    return QPointF(width() / 2, height() / 2) - QPointF(center.x(), -center.y()) * (GISFeature::scale * magnification);
}

void GISView::navigate(QPointF target, double zoom, Gesture gesture, bool continuing)
{
    zoom = std::clamp(zoom, 0.0000001, 100.0);
    if (center == target && qFuzzyCompare(magnification, zoom)) return;
    navigation.push(new ExtentCommand(*this, target, zoom, gesture, continuing));
}

void GISView::pan(QPointF delta, bool continuing)
{
    navigate(center - QPointF(delta.x(), -delta.y()) / pixelsPerMeter(), magnification, Pan, continuing);
}

void GISView::zoomAt(double factor, QPointF anchor, bool wheel)
{
    // 以鼠标位置为锚点，缩放前后该点对应同一地理坐标。
    const double zoom = std::clamp(magnification * factor, 0.0000001, 100.0);
    if (zoom == magnification) return;
    const QPointF fixed = coordinates(anchor);
    navigate(fixed + (center - fixed) * (magnification / zoom), zoom, wheel ? Wheel : Single);
}

void GISView::zoomBox(QPointF start, QPointF end, bool out)
{
    if (width() <= 0 || height() <= 0) return;
    const QRectF box = QRectF(start, end).normalized().intersected(boundingRect());
    if (box.width() < 4 || box.height() < 4) {
        zoomAt(out ? 0.5 : 2.0, end);
        return;
    }
    // 保持地图纵横比。缩小时把原视图按框中心和长边比例定位。
    const double ratio = std::max(box.width() / width(), box.height() / height());
    const QPointF target = coordinates(box.center());
    if (out) {
        const double zoom = std::max(0.0000001, magnification * ratio);
        navigate(center + (center - target) * (magnification / zoom), zoom);
    } else {
        navigate(target, magnification / ratio);
    }
}

void GISView::refreshZoom()
{
    for (const auto &f : document.items()) f->setZoom(magnification);
    update();
    emit viewChanged();
}

void GISView::fullExtent()
{
    zoomLayer(-1);
}

QString GISView::saveLayer(int id, QString name, int geometry)
{
    if (!draft.isEmpty()) return "请先结束绘制。";
    const auto error = id < 0 ? document.createLayer(name, geometry) : document.renameLayer(id, name);
    if (error.isEmpty()) { update(); emit changed(); }
    return error;
}

void GISView::moveLayer(int id, int toIndex)
{
    if (!draft.isEmpty() || id < 0 || id >= document.layerCount() || toIndex < 0 || toIndex >= document.layerCount()) return;
    document.moveLayer(id, toIndex);
    update();
    emit changed();
}

void GISView::targetLayer(int id)
{
    if (!draft.isEmpty() || id < 0 || id >= document.layerCount()) return;
    document.setTargetLayer(id);
    emit changed();
}

void GISView::zoomLayer(int layer)
{
    QPolygonF points;
    for (const auto &f : document.items())
        if (layer < 0 ? f->isVisible() : layer == f->layerId()) points += f->points();
    if (points.isEmpty()) {
        if (layer >= 0) emit message("该图层没有要素。");
        return;
    }
    fitExtent(points);
}

void GISView::zoomSelected()
{
    QPolygonF points;
    for (const auto *f : marked) points += f->points();
    if (!points.isEmpty()) fitExtent(points);
}

QModelIndex GISView::filterTable(int layer)
{
    table.show(layer);
    return table.mapFromSource(document.index(selectedRow(), 0));
}

bool GISView::identify(QPointF screen)
{
    table.show(-1, screen - origin());
    return table.rowCount() > 0;
}

void GISView::fitExtent(const QPolygonF &points)
{
    const QRectF bounds = points.boundingRect();
    if (points.isEmpty()) return;
    double factor = magnification; // 单点只居中，避免缩放到极限。
    if (bounds.width() > 0 || bounds.height() > 0) {
        double sx = (width() - 60) / std::max(0.001, bounds.width());
        double sy = (height() - 60) / std::max(0.001, bounds.height());
        factor = std::min(sx, sy) / GISFeature::scale;
    }
    navigate(bounds.center(), factor);
}

void GISView::paint(QPainter *painter)
{
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(origin());
    for (const auto &feature : document.items())
        if (feature->isVisible())
            feature->Draw(painter, document.style(feature->layerId()));
    drawLabels(painter);

    // 先画完所有要素，再画选中要素的顶点，避免被上层要素遮挡。
    if (mode == "顶点" && selected && selected->type() != "点") {
        painter->setPen(QPen(QColor("#165dff"), 2));
        painter->setBrush(Qt::white);
        const auto pixels = selected->screenVertices();
        int count = pixels.size() - (selected->type() == "面" ? 1 : 0);
        for (int i = 0; i < count; ++i)
            painter->drawEllipse(pixels[i], 5, 5);
    }
    if (queryFirst) {
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(QColor("#ff7d00"), 4, Qt::DashLine));
        for (const auto &f : document.items()) {
            if (!f->isVisible() || (f->featureId() != queryFirst && f->featureId() != querySecond)) continue;
            const auto pixels = f->screenVertices();
            if (f->type() == "点") painter->drawEllipse(pixels.first(), qMax(14, document.style(f->layerId()).size + 6), qMax(14, document.style(f->layerId()).size + 6));
            else painter->drawPolyline(pixels);
        }
    }
    const auto &path = measured.isEmpty() ? draft : measured;
    if (path.isEmpty()) return;
    QPolygonF pixels;
    for (auto p : path) pixels.append(QPointF(p.x(), -p.y()) * pixelsPerMeter());
    if (measured.isEmpty()) pixels.append(QPointF(cursorGeo.x(), -cursorGeo.y()) * pixelsPerMeter());
    const bool polygon = (mode == "面" || mode == "测面") && pixels.size() >= 3;
    const QColor ink = measuring() ? QColor("#00796b") : QColor("#165dff");
    if (measuring()) {
        painter->setPen(QPen(Qt::white, 5));
        painter->setBrush(Qt::NoBrush);
        if (polygon) painter->drawPolygon(pixels);
        else painter->drawPolyline(pixels);
    }
    painter->setPen(QPen(ink, 2, measured.isEmpty() ? Qt::DashLine : Qt::SolidLine));
    if (polygon) {
        painter->setBrush(QColor(ink.red(), ink.green(), ink.blue(), 40));
        painter->drawPolygon(pixels);
    } else painter->drawPolyline(pixels);
    painter->setPen(QPen(ink, 2));
    painter->setBrush(Qt::white);
    for (int i = 0; i < path.size(); ++i) painter->drawEllipse(pixels[i], 4, 4);
}

QStringList GISView::layerTypes() const
{
    QStringList result;
    for (const auto &type : QStringList{"点", "线", "面"})
        if (layers.hasType(type)) result.append(type);
    return result;
}

QPointF GISView::coordinates(QPointF screen) const
{
    QPointF p = (screen - origin()) / (GISFeature::scale * magnification);
    return {p.x(), -p.y()};
}

QString GISView::status() const
{
    if (measuring()) {
        if (!measured.isEmpty()) return mode + "完成    单击开始下一次，Esc 退出";
        return mode + "    逐点单击，双击或右键完成，Backspace 退回";
    }
    if (mode == "拉框放大" || mode == "拉框缩小") return mode + "    单击或拖框缩放，右键或 Esc 返回选择";
    if (mode == "框选") return QString("框选    已选 %1 个    拖框选取相交要素，Shift 切换选中").arg(selectionCount());
    if (selectionCount() > 1 && mode == "顶点") return "编辑顶点    请单击选择一条线或一个面";
    if (marked.size() > 1) return QString("已选 %1 个要素    使用移动工具整体拖动，Esc 清除选择").arg(selectionCount());
    if (mode == "识别") return "识别    单击查看此处所有可见要素，右键或 Esc 退出";
    if (mode == "点") return "连续绘点    单击放置，右键或 Esc 退出";
    if (mode == "线段" || mode == "线" || mode == "面") {
        if (draft.isEmpty()) {
            if (mode == "线段") return "线段    依次单击起点和终点，或按住拖出线段";
            return mode == "线" ? "折线    逐点单击，双击或右键完成" : "面    逐点单击，双击或右键闭合";
        }
        // 预览的末点只参与量算，不写入文档。面按闭合路径计算周长。
        QPolygonF path = draft;
        path.append(cursorGeo);
        if (mode == "面") {
            path.append(path.first());
            return QString("面  %1 个顶点    周长 %2 m    面积 %3 m²")
                .arg(draft.size()).arg(GISFeature::pathLength(path), 0, 'f', 2)
                .arg(GISPolygon::area(path), 0, 'f', 2);
        }
        const double segment = QLineF(draft.last(), cursorGeo).length();
        if (mode == "线段") return QString("线段  %1 m    单击终点，右键取消起点").arg(segment, 0, 'f', 2);
        return QString("折线  %1 个顶点    当前段 %2 m    总长 %3 m")
            .arg(draft.size()).arg(segment, 0, 'f', 2).arg(GISFeature::pathLength(path), 0, 'f', 2);
    }
    if (mode == "顶点" && (!selected || selected->type() == "点")) return "编辑顶点    请先选中线或面";
    if (mode == "移动" && !selected) return "移动    选择要素后拖动，Esc 退出";
    if (mode == "平移") return "拖动画布平移，滚轮缩放";
    if (queryFirst) return QString("已定位 #%1 和 #%2，按 Esc 清除高亮").arg(queryFirst).arg(querySecond);
    if (document.items().empty()) return "选择点、线或面开始绘制，或从文件菜单添加数据";
    QString text = QString("共 %1 个要素").arg(document.items().size());
    if (!selected)
        return text + "    未选中要素";
    if (selected->type() != "点") {
        QString info = selected->type() == "线"
            ? QString("长度 %1 m").arg(selected->length(), 0, 'f', 2)
            : QString("面积 %1 m²    周长 %2 m").arg(GISPolygon::area(selected->points()), 0, 'f', 2)
                .arg(selected->length(), 0, 'f', 2);
        return info + (mode == "顶点" ? "    拖动圆点调整顶点" : "    拖动整体移动，V 编辑顶点");
    }
    GeoCoord p = selected->points().first();
    return text + QString("    %1 #%2  %3    X %4 m    Y %5 m")
        .arg(selected->type()).arg(selected->featureId()).arg(selected->featureName())
        .arg(p.x(), 0, 'f', 2).arg(p.y(), 0, 'f', 2);
}

void GISView::selectAt(QPointF screen, bool rightButton)
{
    endDrag(true);
    QPointF local = screen - origin();
    lastGeo = coordinates(screen);
    // 已选中时才优先命中顶点。面末尾的闭合点与首点共用一个手柄。
    if (!rightButton && mode == "顶点" && selected && selected->type() != "点") {
        const auto pixels = selected->screenVertices();
        double best = 10;
        int count = pixels.size() - (selected->type() == "面" ? 1 : 0);
        for (int i = 0; i < count; ++i) {
            double distance = QLineF(local, pixels[i]).length();
            if (distance < best) {
                best = distance;
                dragVertex = i;
            }
        }
        if (dragVertex >= 0) {
            beginDrag();
            return;
        }
    }

    // 移动工具锁定已选对象，即使多个要素重叠也不切换目标。
    if (!rightButton && mode == "移动" && hasSelection()) {
        beginDrag();
        return;
    }
    // 后绘制的要素位于上方，先判断它是否被点中。
    for (auto it = document.items().rbegin(); it != document.items().rend(); ++it) {
        if ((*it)->isVisible() && (*it)->IsClicked(local, document.style((*it)->layerId()))) {
            if (!marked.contains(it->get()) || mode == "顶点") select(it->get());
            if (!rightButton && mode != "顶点") beginDrag();
            return;
        }
    }
    // 选中后在旁边右击，也能从菜单删除当前要素。
    if (!rightButton)
        select(nullptr);
}

void GISView::dragTo(QPointF screen, bool bypass)
{
    if (dragItems.empty()) return;
    const QPointF delta = coordinates(screen) - lastGeo;
    for (auto &item : dragItems) {
        const auto &base = *item.original;
        const QPointF target = dragVertex < 0 ? delta : resolveSnap(base.points()[dragVertex] + delta, bypass);
        item.feature->dragFrom(base, dragVertex, target);
    }
    update();
    emit changed();
}

void GISView::endDrag(bool cancel)
{
    if (dragItems.empty()) return;
    clearSnap();
    const auto &points = dragItems.front().feature->points();
    bool moved = points != dragItems.front().original->points();
    bool invalid = false;
    if (dragVertex >= 0 && !cancel && moved) {
        for (int i = 1; i < points.size(); ++i)
            if (points[i] == points[i - 1]) invalid = true;
        if (selected->type() == "面" &&
            (GISPolygon::area(points) < 5e-11 || GISPolygon::selfIntersects(points))) invalid = true;
    }
    if (cancel || invalid) {
        for (auto &item : dragItems) item.feature->dragFrom(*item.original, -1, {});
    } else if (moved) document.commitDrag(dragItems);
    dragItems.clear();
    dragVertex = -1;
    update();
    emit changed();
    if (invalid) emit message("相邻顶点不能重合，面不能自交且需要有效面积。已恢复原位置。");
}

bool GISView::canUndo() const
{
    if (measuring() || !draft.isEmpty()) return draftHistory.canUndo();
    return dragItems.empty() && document.canUndo();
}

bool GISView::canRedo() const
{
    if (measuring() || draftHistory.count()) return draftHistory.canRedo();
    return dragItems.empty() && document.canRedo();
}

void GISView::undo()
{
    if (!canUndo()) return;
    if (!draft.isEmpty()) undoVertex();
    else {
        // 跨到文档栈后，重做应先恢复文档，丢弃已撤空的草稿历史。
        draftHistory.clear();
        replay(false);
    }
}

void GISView::redo()
{
    if (!canRedo()) return;
    if (draftHistory.canRedo()) {
        draftHistory.redo();
        update();
        emit changed();
    } else replay(true);
}

void GISView::replay(bool redo)
{
    select(nullptr);
    clearSnap();
    bool refit;
    auto restored = document.replay(redo, refit);
    if (refit) fullExtent();
    else refreshZoom();
    if (mode == "选择" || mode == "顶点" || mode == "移动" || mode == "框选") setSelection(std::move(restored));
    else emit changed();
}

void GISView::setTool(QString kind)
{
    clearSnap();
    draft.clear();
    measured.clear();
    draftHistory.clear();
    const bool zooming = kind == "拉框放大" || kind == "拉框缩小";
    const bool leavingZoom = (mode == "拉框放大" || mode == "拉框缩小") && kind == "选择";
    mode = kind;
    if (zooming || leavingZoom || kind == "移动" || kind == "框选" || (kind == "顶点" && selected)) setSelection(marked);
    else select(nullptr);
}

void GISView::preview(QPointF screen, bool bypass)
{
    if (draft.isEmpty() && !snapEnabled) return;
    cursorGeo = resolveSnap(coordinates(screen), bypass);
    if (draft.isEmpty()) return;
    update();
    emit statusChanged();
}

void GISView::addVertex(QPointF screen, bool bypass)
{
    cursorGeo = resolveSnap(coordinates(screen), bypass);
    if (mode == "点") {
        insertFeature(mode, {cursorGeo}, QColor("#d54a32"));
        return;
    }
    if (mode != "线段" && mode != "线" && mode != "面" && !measuring()) return;
    if (!draft.isEmpty() && QLineF(cursorGeo, draft.last()).length() * pixelsPerMeter() < 2) return;
    if (mode == "线段" && !draft.isEmpty()) {
        insertFeature("线", {draft.first(), cursorGeo}, QColor("#13825d"));
        return;
    }
    measured.clear();
    draftHistory.push(new AddVertexCommand(draft, cursorGeo));
    update();
    emit changed();
}

void GISView::undoVertex()
{
    if (draft.isEmpty()) return;
    draftHistory.undo();
    update();
    emit changed();
}

void GISView::finish()
{
    if (mode != "线" && mode != "面" && !measuring()) return;
    const bool area = mode == "面" || mode == "测面";
    if (draft.size() < (area ? 3 : 2)) {
        emit message(area ? "面至少需要三个顶点。" : "线至少需要两个顶点。");
        return;
    }
    if (area && GISPolygon::selfIntersects(draft)) {
        emit message("面边界自交，请退回顶点后重画。");
        return;
    }
    if (area && GISPolygon::area(draft) < 5e-11) {
        emit message("面没有有效面积，请退回上一个顶点后重画。");
        return;
    }
    clearSnap();
    if (measuring()) {
        measured = draft;
        draft.clear();
        draftHistory.clear();
        update();
        emit changed();
        return;
    }
    insertFeature(mode, draft, mode == "线" ? QColor("#13825d") : QColor("#2964d9"));
}

void GISView::insertFeature(const QString &kind, const QPolygonF &points, QColor color)
{
    if (!document.insert(kind, points, color)) {
        emit message("无法添加要素，请检查类型和编号上限。");
        return;
    }
    refreshZoom();
    // 只清空本次图形，继续使用当前工具，直到用户切换或按 Esc。
    draftHistory.clear();
    draft.clear();
    if (demo) mode = "选择";
    select(nullptr);
}

void GISView::createSample(QString kind)
{
    // 只有指导书演示工程使用随机生成，其余工程都由用户指定顶点。
    auto random = QRandomGenerator::global();
    auto color = QColor::fromHsv(random->bounded(360), 195, 195);
    double x = width() * (0.2 + random->generateDouble() * 0.6);
    double y = height() * (0.2 + random->generateDouble() * 0.6);
    QPolygonF points;
    if (kind == "点") points = {coordinates({x, y})};
    if (kind == "线") points = {coordinates({x-40,y+20}),coordinates({x,y-30}),coordinates({x+40,y+10})};
    if (kind == "面") points = {coordinates({x-40,y}),coordinates({x,y-30}),coordinates({x+40,y}),coordinates({x,y+30})};
    insertFeature(kind, points, color);
}

void GISView::deleteFeature()
{
    if (marked.isEmpty()) return;
    const auto removed = marked;
    select(nullptr);
    document.remove(removed);
    update();
    emit changed();
}

QVariantMap GISView::attributes() const
{
    if (!selected)
        return {};
    GeoCoord p = selected->points().first();
    // 按指导书 5.1 的示例公式演示换算，不用于实际测量。
    QVariantMap values = {{"layerName", document.layerName(selected->layerId())}, {"id", selected->featureId()}, {"name", selected->featureName()}, {"color", selected->symbolColor().name()},
            {"type", selected->type()}, {"x", p.x()}, {"y", p.y()},
            {"lon", 116 + p.x() / 100000}, {"lat", 39 + p.y() / 100000}};
    values["fields"] = document.data(document.index(selectedRow(), 9));
    if (selected->type() != "点") values["length"] = selected->length();
    if (selected->type() == "面") values["area"] = GISPolygon::area(selected->points());
    return values;
}

QString GISView::editFeature(int id, QString name, QString color, double lon, double lat)
{
    endDrag(true);
    const auto error = document.edit(selected, id, name, color, lon, lat);
    if (error.isEmpty()) {
        update();
        emit changed();
    }
    return error;
}

QStringList GISView::fieldNames() const
{
    QSet<QString> keys;
    for (const auto *f : marked)
        for (auto it = f->properties.cbegin(); it != f->properties.cend(); ++it) keys.insert(it.key());
    auto names = keys.values();
    names.sort();
    return names;
}

QString GISView::editField(QString key, int type, QString text)
{
    // GeoJSON 字段名按原文匹配，首尾空格也可能用于区分字段。
    if (marked.isEmpty()) return "请先选择要素。";
    if (key.trimmed().isEmpty() || key == "id" || key == "name" || key == "color") return "请填写字段名，id、name、color 为保留字段。";
    QVariant value;
    if (type == 0) value = text;
    else if (type == 1) {
        bool ok = false;
        const double number = text.toDouble(&ok);
        if (!ok || !qIsFinite(number)) return "请输入有效数值。";
        value = number;
    } else if (type == 2 || type == 3) value = type == 2;
    else if (type != 4) return "无效字段类型。";
    endDrag(true);
    document.setField(marked, key, value);
    emit changed();
    return {};
}

QVariantList GISView::query() const
{
    return document.query();
}

void GISView::locatePair(int first, int second)
{
    setTool("选择");
    queryFirst = first;
    querySecond = second;
    QPolygonF points;
    for (const auto &f : document.items())
        if (f->featureId() == first || f->featureId() == second) points += f->points();
    fitExtent(points);
    emit changed();
}


void GISView::selectRow(int id, bool keepTool)
{
    if (!keepTool) setTool("选择");
    for (int row = 0; row < document.rowCount(); ++row) {
        const auto &f = document.items()[row];
        if (f->featureId() != id) continue;
        if (!f->isVisible()) document.setVisibility(row, row, true);
        select(f.get());
        return;
    }
}

// 文件对话框由窗口侧调用；文档只处理数据和校验，不持有界面对象。
static bool saveContent(GISView &view, const QByteArray &data, const QString &name)
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_WASM)
    QFileDialog::saveFileContent(data, name);
    return false; // 平台保存接口不回报写入结果。
#else
    const QString suffix = QFileInfo(name).suffix();
    QFileDialog dialog;
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(suffix);
    dialog.setNameFilter(QString("%1 (*.%2)").arg(suffix.toUpper(), suffix));
    dialog.selectFile(name);
    if (dialog.exec() != QDialog::Accepted) return false;
    const QString path = dialog.selectedFiles().value(0);
    if (path.isEmpty()) return false;
    if (QFileInfo(path).suffix().compare(suffix, Qt::CaseInsensitive) != 0) {
        emit view.message(QString("请使用 .%1 后缀保存文件。").arg(suffix));
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        emit view.message(QString("保存失败：%1\n%2").arg(path, file.errorString()));
        return false;
    }
    return true;
#endif
}

void GISView::saveProject()
{
    if (!dragItems.empty()) {
        emit message("请先松开鼠标，完成拖动后再保存工程。");
        return;
    }
    if (!draft.isEmpty() && !measuring()) {
        emit message("请先完成或取消正在绘制的图形，再保存工程。");
        return;
    }
    if (saveContent(*this, document.toProject({center, magnification, demo}), "GISGraphicSystem.gis"))
        document.markSaved();
}

void GISView::openProject()
{
    QPointer<GISView> view(this);
    QFileDialog::getOpenFileContent("GIS (*.gis)", [view](const QString &file, const QByteArray &data) {
        if (!view || file.isEmpty()) return;
        GISDocument::ViewState state;
        if (view->document.fromProject(data, state)) view->displayDocument(state);
        else emit view->message("工程格式无效，已保留当前工程。");
    });
}

void GISView::save()
{
    saveContent(*this, document.toText(), "GISGraphicSystem.txt");
}

void GISView::load()
{
    QPointer<GISView> view(this);
    QFileDialog::getOpenFileContent("TXT (*.txt)", [view](const QString &file, const QByteArray &data) {
        if (!view || file.isEmpty()) return;
        if (!view->document.fromText(data)) {
            emit view->message("文件格式有误，请打开本程序保存的 TXT 文件。");
            return;
        }
        view->displayDocument({});
        view->fullExtent();
        view->navigation.clear();
    });
}

void GISView::exportCsv(QString type)
{
    const auto &items = document.items();
    if (std::none_of(items.begin(), items.end(), [&](const auto &f) { return f->type() == type; })) {
        emit message("没有可导出的" + type + "要素。");
        return;
    }
    saveContent(*this, document.toCsv(type), type + "图层.csv");
}

QByteArray writeGeoJson(const GISDocument &, int layerId, QString &error);

void GISView::exportGeoJson(int id)
{
    if (id < 0 || id >= document.layerCount()) return;
    QString error;
    const auto data = writeGeoJson(document, id, error);
    if (!error.isEmpty()) { emit message(error); return; }
    saveContent(*this, data, "Layer-" + QString::number(id) + ".geojson");
}

void GISView::addData(QString format)
{
    const QString filter = format == "GeoJSON" ? "GeoJSON (*.geojson *.json)" : format + " (*." + format.toLower() + ")";
    QPointer<GISView> view(this);
    QFileDialog::getOpenFileContent(filter, [view, format](const QString &file, const QByteArray &data) {
        if (!view || file.isEmpty()) return;
        if (!view->draft.isEmpty()) {
            emit view->message("请先完成或取消正在绘制的图形。");
            return;
        }
        const auto error = view->document.appendData(format, data);
        if (!error.isEmpty()) {
            emit view->message(error + " 未添加任何要素。");
            return;
        }
        view->setTool("选择");
        view->fullExtent();
    });
}
