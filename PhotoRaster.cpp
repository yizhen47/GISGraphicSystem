#include "PhotoRaster.h"
#include "GISFeature.h"
#include <QSaveFile>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>
#include <QPointer>
#ifdef Q_OS_WIN
#include <QProcess>
#include <QStandardPaths>

void photoJob(QObject *owner, const QString &script, QStringList args,
              std::function<void(QByteArray, QString)> done)
{
    auto *job = new QProcess(owner);
    const auto python = QStandardPaths::findExecutable("python.exe");
    const auto helper = QCoreApplication::applicationDirPath() + '/' + script;
    auto end = [job, done](int code) {
        job->deleteLater();
        QString error;
        if (code) {
            error = QString::fromUtf8(job->readAllStandardError()).trimmed().section('\n', -1);
            if (error.isEmpty()) error = "影像处理失败，请检查 Python 和栅格依赖";
        }
        done(job->readAllStandardOutput(), error);
    };
    QObject::connect(job, &QProcess::finished, owner, end);
    QObject::connect(job, &QProcess::errorOccurred, owner, [end](auto e) {
        if (e == QProcess::FailedToStart) end(-1);
    });
    args.prepend(helper);
    args.prepend("-Xutf8");
    job->start(python, args);
}
#endif

PhotoRaster::PhotoRaster()
{
    idle.setSingleShot(true);
    idle.setInterval(220);
    connect(&idle, &QTimer::timeout, this, &PhotoRaster::detail);
    connect(this, &PhotoRaster::revealChanged, this, [this]{ update(); });
    for (auto signal : {&QQuickItem::widthChanged, &QQuickItem::heightChanged})
        connect(this, signal, this, [this]{ update(); idle.start(); });
}

QString PhotoRaster::name() const { return QFileInfo(source).fileName(); }

void PhotoRaster::open(QString file)
{
    if (loading) return;
#ifdef Q_OS_WIN
    if (file.isEmpty()) file = QFileDialog::getOpenFileName(nullptr, "打开影像", {},
        "航片与栅格 (*.tif *.tiff *.jpg *.jpeg *.png *.bmp *.jp2 *.img *.vrt)");
    if (file.isEmpty()) return;
    loading = true;
    emit busyChanged();
    const auto png = cache.filePath("overview.png");
    photoJob(this, "photo_raster.py", {"info",file,png}, [this,file,png](auto data, QString error){
        loading = false;
        emit busyChanged();
        const auto info = QJsonDocument::fromJson(data).object().toVariantMap();
        const QSize dimensions(info.value("width").toInt(), info.value("height").toInt());
        if (!error.isEmpty() || dimensions.isEmpty()) {
            QImage image(file);
            if (!image.isNull()) accept(file,image,image.size());
            else emit failed(error.isEmpty() ? "无法读取影像" : error);
            return;
        }
        accept(file,QImage(png),dimensions,info);
    });
#else
    Q_UNUSED(file)
    QPointer<PhotoRaster> self(this);
    QFileDialog::getOpenFileContent("Images (*.png *.jpg *.jpeg *.bmp)", [self](const QString &path,const QByteArray &bytes){
        if (!self || path.isEmpty()) return;
        const QImage image = QImage::fromData(bytes);
        self->accept(path,image,image.size());
    });
#endif
}

void PhotoRaster::accept(QString path, QImage image, QSize dimensions, const QVariantMap &info)
{
    if (image.isNull()) { emit failed("影像无法解码或超过内存限制"); return; }
    clearDrawing();
    emit drawingChanged();
    source = path;
    size = dimensions;
    preview = image;
    tile = {};
    region = {};
    const auto t = info.value("transform").toList();
    metres = info.value("metric").toBool();
    reference.clear();
    geo.reset();
    if (t.size() == 6) {
        geo = QTransform(t[0].toDouble(),t[3].toDouble(),t[1].toDouble(),t[4].toDouble(),t[2].toDouble(),t[5].toDouble());
        reference = info.value("crs").toString();
        if (reference.isEmpty()) reference = "本地坐标";
    }
    fit();
    emit loaded();
}

void PhotoRaster::adoptLoaded(const PhotoRaster &other)
{
    source = other.source;
    preview = other.preview;
    size = other.size;
    reference = other.reference;
    metres = other.metres;
    geo = other.geo;
    tile = {};
    region = {};
    clearDrawing();
    collection = other.collection;
    drawingSource = other.drawingSource;
    drawing = other.drawing;
    houses = other.houses;
    setShowDrawing(true);
    fit();
    emit loaded();
}

void PhotoRaster::fit()
{
    if (!size.isEmpty()) look(QPointF(size.width()/2.,size.height()/2.), qMin(width()/size.width(),height()/size.height()));
}

void PhotoRaster::look(QPointF p, double z)
{
    if (size.isEmpty() || !qIsFinite(z) || !qIsFinite(p.x()) || !qIsFinite(p.y())) return;
    middle = p;
    scale = qBound(0.000001,z,64.);
    update(); idle.start(); emit moved();
}

QPointF PhotoRaster::pixel(QPointF screen) const { return middle+(screen-boundingRect().center())/scale; }

void PhotoRaster::detail()
{
#ifdef Q_OS_WIN
    if (fetching || loading || size.isEmpty() || scale*size.width() <= preview.width()) return;
    const QRect box = QRectF(pixel({}),pixel({width(),height()})).toAlignedRect().intersected(QRect({},size));
    if (box.isEmpty()) return;
    QSize output = box.size();
    if (scale < 1) output = box.size()*scale;
    output = output.expandedTo(QSize(1,1));
    if (box == region && output == tile.size()) return;
    fetching = true;
    const auto png = cache.filePath("tile.png");
    QStringList args{"tile",source,png};
    for (int i : {box.x(),box.y(),box.width(),box.height(),output.width(),output.height()}) args << QString::number(i);
    photoJob(this,"photo_raster.py",args,[this,box,png,path=source](auto,QString error){
        fetching = false;
        if (source == path && !loading) {
            if (!error.isEmpty()) { emit failed(error); return; }
            tile.load(png); region = box; update();
        }
        idle.start();
    });
#endif
}

void PhotoRaster::compare(PhotoRaster *other, const QTransform &mapping)
{
    peer = other; overlay = mapping; update();
}

// 工作台的 FeatureCollection 使用投影坐标。保留各内环，线宽按屏幕像素计算。
void PhotoRaster::openDrawing(QString file)
{
    if (!metric() || busy()) return;
    if (file.isEmpty()) file = QFileDialog::getOpenFileName(nullptr,"叠加地物原稿",{},"工作台图稿 (*.json *.geojson)");
    if (file.isEmpty()) return;
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly)) { emit failed(input.errorString()); return; }
    restoreDrawing(QJsonDocument::fromJson(input.readAll()).object(), QFileInfo(file).canonicalFilePath());
}

void PhotoRaster::restoreDrawing(const QJsonObject &root, const QString &file)
{
    if (root["type"] != "FeatureCollection" || root["crs_hint"].toString() != crs()) {
        emit failed("需要与 B 图坐标系一致、含 crs_hint 的工作台图稿"); return;
    }
    QHash<QString,QColor> colors;
    for (auto entry : root["layers"].toArray()) {
        const auto layer = entry.toObject();
        colors.insert(layer["id"].toString(),QColor(layer["color"].toString()));
    }
    QList<Shape> next;
    QMap<int, House> nextHouses;
    bool overlaps = false;
    const QRectF extent{QPointF(),pixels()};
    for (auto item : root["features"].toArray()) {
        const auto feature = item.toObject();
        const auto geometry = feature["geometry"].toObject();
        const auto type = geometry["type"].toString();
        const auto layer = feature["properties"].toObject()["layer_id"].toString();
        const bool house = layer == "house";
        if (house && type != "Polygon") { emit failed("房屋仅支持单个多边形"); return; }
        QList<QPolygonF> outlines;
        auto rings = geometry["coordinates"].toArray();
        if (type == "Point") rings = QJsonArray{QJsonValue(rings)};
        if (type == "Point" || type == "LineString") rings = QJsonArray{QJsonValue(rings)};
        else if (type != "Polygon") { emit failed("图稿包含不支持的几何类型："+type); return; }
        QPainterPath path;
        if (rings.isEmpty()) { emit failed("地物坐标为空"); return; }
        for (auto ring : rings) {
            QPolygonF line;
            for (auto coord : ring.toArray()) {
                const auto xy = coord.toArray();
                if (!xy.at(0).isDouble() || !xy.at(1).isDouble()) { emit failed("图稿坐标无效"); return; }
                if (house && xy.size() != 2) { emit failed("房屋仅支持二维坐标"); return; }
                const auto pixel = fromWorld({xy.at(0).toDouble(),xy.at(1).toDouble()});
                if (!overlaps && !line.isEmpty()) {
                    const QLineF edge(line.last(),pixel);
                    for (auto border : {QLineF(extent.topLeft(),extent.topRight()),QLineF(extent.topRight(),extent.bottomRight()),
                                        QLineF(extent.bottomRight(),extent.bottomLeft()),QLineF(extent.bottomLeft(),extent.topLeft())})
                        overlaps |= edge.intersects(border)==QLineF::BoundedIntersection;
                }
                overlaps |= extent.contains(pixel);
                line << pixel;
            }
            if (line.size() < (type=="Point" ? 1 : type=="LineString" ? 2 : 4) ||
                (type=="Polygon" && !line.isClosed())) { emit failed("图稿顶点不足或面未闭合"); return; }
            if (house) outlines.append(line);
            if (type == "Point") path.moveTo(line.first());
            else path.addPolygon(line);
        }
        if (!overlaps && type=="Polygon") overlaps = path.contains(extent.center());
        if (house) nextHouses.insert(next.size(), House{feature, outlines});
        auto color = colors.value(layer);
        if (!color.isValid()) color = QColor("#f6c357");
        if (layer=="eps_contour" || layer=="eps_index") color.setAlpha(110);
        next.append({path,color,type=="Point"});
    }
    if (!overlaps) { emit failed("图稿与 B 图范围不重叠"); return; }
    clearDrawing();
    collection = root;
    drawingSource = file;
    houses.swap(nextHouses);
    drawing.swap(next);
    setShowDrawing(true);
}

void PhotoRaster::paint(QPainter *p)
{
    if (preview.isNull()) return;
    p->setRenderHint(QPainter::SmoothPixmapTransform,scale < 3);
    QTransform frame;
    frame.translate(width()/2,height()/2).scale(scale,scale).translate(-middle.x(),-middle.y());
    p->setTransform(frame,true);
    p->drawImage(QRect({},size),preview);
    if (!tile.isNull()) p->drawImage(region,tile);
    if (peer && reveal > 0) {
        p->save();
        p->setClipRect(QRectF(pixel({}),pixel({width()*reveal,height()})));
        p->setTransform(overlay,true);
        p->drawImage(QRect({},peer->size),peer->preview);
        p->restore();
    }
    if (!displayDrawing || drawing.isEmpty()) return;
    const QRectF visible(pixel({}),pixel({width(),height()}));
    p->setRenderHint(QPainter::Antialiasing);
    p->setBrush(Qt::NoBrush);
    for (const auto &shape : std::as_const(drawing)) {
        if (!visible.intersects(shape.path.controlPointRect().adjusted(-1,-1,1,1))) continue;
        p->setPen(QPen(shape.color,1.5/scale));
        if (shape.point) p->drawEllipse(shape.path.currentPosition(),2.5/scale,2.5/scale);
        else p->drawPath(shape.path);
    }
}


void PhotoRaster::clearDrawing()
{
    drawing.clear();
    houses.clear();
    collection = QJsonObject();
    drawingSource.clear();
    savedDrawing.clear();
    history.clear();
    savedDepth = 0;
    selected = -1;
}

QString PhotoRaster::selectedHouse() const
{
    if (selected < 0) return {};
    const auto id = houses[selected].feature.value("id").toVariant().toString();
    return id.isEmpty() ? QString::number(selected + 1) : id;
}

QVariantList PhotoRaster::houseVertices() const
{
    QVariantList vertices;
    if (selected >= 0) {
        const auto &ring = houses.constFind(selected)->rings.first();
        for (int i = 0; i + 1 < ring.size(); ++i) vertices.append(ring[i]);
    }
    return vertices;
}

void PhotoRaster::selectHouse(QPointF pixel)
{
    int hit = -1;
    for (auto it = houses.cbegin(); it != houses.cend(); ++it) {
        if (drawing.at(it.key()).path.contains(pixel)) hit = it.key();
    }
    if (hit == selected) return;
    selected = hit;
    emit drawingChanged();
}

QPointF PhotoRaster::snapHouse(QPointF pixel) const
{
    const double radius = 8 / scale;
    // 顶点优先，避免靠近拐角时被相邻边的垂足抢走。
    for (bool vertices : {true, false}) {
        QPointF result = pixel;
        double best = radius;
        bool found = false;
        for (auto it = houses.cbegin(); it != houses.cend(); ++it) {
            if (it.key() == selected) continue;
            const auto box = drawing[it.key()].path.boundingRect();
            if (!box.adjusted(-radius,-radius,radius,radius).contains(pixel)) continue;
            for (const auto &ring : it->rings) {
                for (int i = 1; i < ring.size(); ++i) {
                    const auto target = vertices ? ring[i-1] : GISFeature::nearestOnSegment(pixel,ring[i-1],ring[i]);
                    const double distance = QLineF(pixel,target).length();
                    if (distance <= best) {
                        found = true;
                        best = distance;
                        result = target;
                    }
                }
            }
        }
        if (found) return result;
    }
    return pixel;
}

static QPainterPath housePath(const QList<QPolygonF> &rings)
{
    QPainterPath path;
    for (const auto &ring : rings) path.addPolygon(ring);
    return path;
}

static bool validHouse(const QList<QPolygonF> &rings)
{
    QList<QPainterPath> boundaries;
    for (const auto &ring : rings) {
        for (int i = 1; i < ring.size(); ++i)
            if (ring[i] == ring[i-1]) return false;
        if (GISPolygon::area(ring) < 1e-10 || GISPolygon::selfIntersects(ring)) return false;
        QPainterPath path;
        path.addPolygon(ring);
        if (!boundaries.isEmpty() && !boundaries.first().contains(path)) return false;
        for (int i = 1; i < boundaries.size(); ++i)
            if (boundaries.at(i).intersects(path)) return false;
        boundaries.append(path);
    }
    return true;
}

bool PhotoRaster::moveHouseVertex(int index, QPointF pixel)
{
    if (selected < 0 || index < 0 || !qIsFinite(pixel.x()) || !qIsFinite(pixel.y())) return false;
    if (!QRectF(QPointF(),pixels()).contains(pixel)) {
        emit failed("顶点超出影像范围"); return false;
    }
    auto &house = houses[selected];
    House next = house;
    auto &ring = next.rings.first();
    if (index >= ring.size()-1) return false;
    if (ring[index] == pixel) return true;
    ring[index] = pixel;
    if (!index) ring.last() = pixel;
    if (!validHouse(next.rings)) {
        emit failed("房屋边界自交、退化或内环无效，已保留原位置");
        return false;
    }
    const auto path = housePath(next.rings);
    for (auto it = houses.cbegin(); it != houses.cend(); ++it) {
        const auto &neighbor = drawing.at(it.key()).path;
        if (it.key() == selected || !path.boundingRect().intersects(neighbor.boundingRect())) continue;
        if (!validHouse(it->rings)) { emit failed("邻房边界无效，无法校验重叠"); return false; }
        // 共边、共点都允许，只检查交集的面部分。
        for (const auto &part : path.intersected(neighbor).toSubpathPolygons()) {
            if (GISPolygon::area(part) > 1e-10) {
                emit failed("移动后与邻房面积重叠，已保留原位置");
                return false;
            }
        }
    }

    auto geometry = next.feature.value("geometry").toObject();
    auto coordinates = geometry.value("coordinates").toArray();
    auto outer = coordinates.at(0).toArray();
    const auto point = world(pixel);
    const QJsonArray xy{point.x(), point.y()};
    outer[index] = xy;
    if (!index) outer[outer.size()-1] = xy;
    coordinates[0] = outer;
    geometry["coordinates"] = coordinates;
    next.feature["geometry"] = geometry;
    double area = GISPolygon::area(ring);
    for (int i = 1; i < next.rings.size(); ++i) area -= GISPolygon::area(next.rings.at(i));
    auto properties = next.feature.value("properties").toObject();
    properties["area_m2"] = area * qAbs(geo.determinant());
    properties["review_status"] = QStringLiteral("待复核");
    next.feature["properties"] = properties;

    if (savedDepth > history.size()) savedDepth = -1;
    history.append(Edit{selected, house});
    house = next;
    drawing[selected].path = path;
    update();
    emit drawingChanged();
    return true;
}

void PhotoRaster::undoHouse()
{
    if (history.isEmpty()) return;
    const auto edit = history.takeLast();
    selected = edit.index;
    houses[selected] = edit.before;
    drawing[selected].path = housePath(edit.before.rings);
    update();
    emit drawingChanged();
}

QJsonObject PhotoRaster::drawingSnapshot() const
{
    if (collection.isEmpty()) return {};
    auto root = collection;
    auto features = root.value("features").toArray();
    for (auto it = houses.cbegin(); it != houses.cend(); ++it) features[it.key()] = it->feature;
    root["features"] = features;
    return root;
}

bool PhotoRaster::saveDrawing(QString file)
{
    if (collection.isEmpty()) return false;
    if (file.isEmpty()) file = QFileDialog::getSaveFileName(nullptr,"另存图稿",{},"工作台图稿 (*.json *.geojson)");
    if (file.isEmpty() || collection.isEmpty()) return false;
    const QFileInfo target(file);
    if (!(file.endsWith(".json",Qt::CaseInsensitive) || file.endsWith(".geojson",Qt::CaseInsensitive)) || file.endsWith(".photo.json",Qt::CaseInsensitive)) {
        emit failed("请使用 .json 或 .geojson 图稿后缀"); return false;
    }
    if (target.exists() && QFileInfo(target.canonicalFilePath()) == QFileInfo(drawingSource)) {
        emit failed("请选择其他文件，不能覆盖来源图稿");
        return false;
    }
    const auto bytes = QJsonDocument(drawingSnapshot()).toJson(QJsonDocument::Compact);
    QSaveFile output(file);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
        emit failed(output.errorString());
        return false;
    }
    savedDrawing = QFileInfo(file).canonicalFilePath();
    markDrawingSaved();
    return true;
}
