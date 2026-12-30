#include "PhotoSession.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>

#ifdef Q_OS_WIN
void openPhotoScene(QObject *owner, const QStringList &args, std::function<void(QByteArray, QString)> done);
namespace {
const QString filter = "摄影作业 (*.photo.json)";
const QString format = "GISGraphicSystem.Photo/1";

QString localPath(const QString &path)
{
    const QUrl url(path);
    return url.isLocalFile() ? url.toLocalFile() : path;
}

// 只转换带类型标记的点，保留普通的 {x,y} 属性表。
QVariant convertPoints(QVariant value, bool saving, bool &ok)
{
    switch (value.typeId()) {
    case QMetaType::QPointF: {
        const auto p = value.toPointF();
        if (!qIsFinite(p.x()) || !qIsFinite(p.y())) ok = false;
        return QVariantMap{{"$QPointF", QVariantList{p.x(),p.y()}}};
    }
    case QMetaType::QVariantMap: {
        auto map = value.toMap();
        if (map.size() == 1 && map.contains("$QPointF")) {
            const auto xy = QJsonArray::fromVariantList(map.value("$QPointF").toList());
            if (saving || xy.size()!=2 || !xy[0].isDouble() || !xy[1].isDouble()) ok = false;
            else return QPointF(xy[0].toDouble(),xy[1].toDouble());
            return {};
        }
        for (auto &item : map) item = convertPoints(item,saving,ok);
        return map;
    }
    case QMetaType::QVariantList: {
        auto list = value.toList();
        for (auto &item : list) item = convertPoints(item,saving,ok);
        return list;
    }
    default: return value;
    }
}

QJsonValue imageInfo(const PhotoRaster *image)
{
    if (image->path().isEmpty()) return QJsonValue::Null;
    return QJsonObject{{"path",QFileInfo(image->path()).absoluteFilePath()},
                       {"width",image->pixels().width()},{"height",image->pixels().height()}};
}

QSize dimensions(const QJsonValue &image)
{
    return {image["width"].toInt(),image["height"].toInt()};
}

bool validProject(const QJsonObject &doc)
{
    const auto a = doc["left"], b = doc["right"];
    if (doc["format"] != format || !doc["state"].isObject() || !doc["pairs"].isArray()
        || (a.isNull() && b.isNull())) return false;
    for (const auto &image : {a,b}) {
        if (image.isNull()) continue;
        const QFileInfo path(image["path"].toString());
        if (!path.isAbsolute() || !path.isFile() || dimensions(image).isEmpty()) return false;
    }
    const auto pairs = doc["pairs"].toArray();
    for (const auto entry : pairs) {
        const auto pair = entry.toObject();
        if (!pair["check"].isBool()) return false;
        for (const auto key : {"ax","ay","bx","by"}) {
            const auto size = dimensions(key[0]=='a' ? a : b);
            const double v = pair[key].toDouble(-1);
            if (v<0 || v >= (key[1]=='x' ? size.width() : size.height())) return false;
        }
        const auto xyz = pair["xyz"];
        if (!xyz.isUndefined()) {
            for (const auto key : {"x","y","z","reproj","angle"})
                if (!xyz[key].isDouble()) return false;
        }
    }
    return true;
}
}
#endif

void PhotoSession::openScene()
{
#ifdef Q_OS_WIN
    if (!right || right->crs() != "EPSG:32648") return;
    const QPointF p = right->world(right->center());
    openPhotoScene(this,{QString::number(p.x(),'f',3),QString::number(p.y(),'f',3)},
             [this](QByteArray,QString error) { if (!error.isEmpty()) emit notice(error); });
#endif
}

bool PhotoSession::saveProject(const QVariantMap &state, QString file)
{
#ifdef Q_OS_WIN
    if (working || !left || !right || left->busy() || right->busy()) return false;
    bool ok = true;
    const QJsonObject doc{{"format",format},{"left",imageInfo(left)},{"right",imageInfo(right)},
                          {"pairs",QJsonArray::fromVariantList(points)},
                          {"drawing",right->drawingSnapshot()},
                          {"state",QJsonValue::fromVariant(convertPoints(state,true,ok))}};
    if (!ok || !validProject(doc)) { emit notice("请检查影像、点对和作业状态"); return false; }
    if (file.isEmpty()) file = QFileDialog::getSaveFileName(nullptr,"保存摄影作业","作业.photo.json",filter);
    if (file.isEmpty()) return false;
    file = localPath(file);
    const QFileInfo target(file);
    for (const auto &path : {left->path(),right->path(),localPath(state.value("drawingPath").toString())}) {
        if (!path.isEmpty() && target == QFileInfo(path)) {
            emit notice("作业文件不能覆盖输入影像或图稿"); return false;
        }
    }
    if (target.exists()) {
        QFile previous(file);
        if (!previous.open(QIODevice::ReadOnly) || QJsonDocument::fromJson(previous.readAll()).object().value("format") != format) {
            emit notice("请选择新文件或已有摄影作业"); return false;
        }
    }
    const auto data = QJsonDocument(doc).toJson(QJsonDocument::Compact);
    QSaveFile output(file);
    if (!output.open(QIODevice::WriteOnly) || output.write(data)!=data.size() || !output.commit()) {
        emit notice(output.errorString()); return false;
    }
    return true;
#else
    Q_UNUSED(state)
    Q_UNUSED(file)
    return false;
#endif
}

void PhotoSession::openProject(QString file)
{
#ifdef Q_OS_WIN
    if (working || !left || !right || left->busy() || right->busy()) return;
    if (file.isEmpty()) file = QFileDialog::getOpenFileName(nullptr,"打开摄影作业",{},filter);
    if (file.isEmpty()) return;
    QFile input(localPath(file));
    if (!input.open(QIODevice::ReadOnly)) { emit notice(input.errorString()); return; }
    const auto doc = QJsonDocument::fromJson(input.readAll()).object();
    if (!validProject(doc)) { emit notice("作业格式有误或源影像缺失"); return; }
    bool ok = true;
    const auto state = convertPoints(doc.value("state").toVariant(),false,ok).toMap();
    const int side = state.value("pendingSide").toInt();
    if (side) {
        const auto point = state.value("pending");
        const auto size = dimensions(doc[side == 1 ? "left" : "right"]);
        const auto pos = point.toPointF();
        if ((side != 1 && side != 2) || point.typeId() != QMetaType::QPointF ||
            pos.x()<0 || pos.y()<0 || pos.x()>=size.width() || pos.y()>=size.height()) ok = false;
    }
    if (!ok) { emit notice("作业中的点坐标有误"); return; }

    // 临时影像不触发页面的 loaded 处理，全部就绪后再一次提交。
    auto *stage = new QObject(this);
    auto *a = new PhotoRaster, *b = new PhotoRaster;
    a->setParent(stage);
    b->setParent(stage);
    working = true;
    emit busyChanged();
    const auto finish = [this,stage,a,b,doc,state](QString error) {
        if (!stage->parent()) return;
        stage->setParent(nullptr);
        stage->deleteLater();
        const auto drawing = state.value("drawingPath").toString();
        const auto snapshot = doc["drawing"].toObject();
        if (error.isEmpty() && (!drawing.isEmpty() || !snapshot.isEmpty())) {
            b->restoreDrawing(snapshot,drawing);
            if (!b->drawingCount()) error = "无法恢复图稿，请核对原文件与坐标系";
        }
        if (error.isEmpty()) {
            pending = 0;
            left->adoptLoaded(*a);
            right->adoptLoaded(*b);
            replace(doc.value("pairs").toArray().toVariantList());
        }
        working = false;
        emit busyChanged();
        if (error.isEmpty()) emit projectRestored(state);
        else emit notice(error);
    };
    const auto load = [stage,finish](PhotoRaster *image, QJsonValue info, auto next) {
        if (info.isNull()) { next(); return; }
        connect(image,&PhotoRaster::failed,stage,finish);
        connect(image,&PhotoRaster::loaded,stage,[image,info,next,finish]{
            if (image->pixels()!=dimensions(info)) finish("源影像尺寸与作业记录不符");
            else next();
        });
        image->open(info["path"].toString());
    };
    load(a,doc.value("left"),[=]{ load(b,doc.value("right"),[finish]{ finish({}); }); });
#else
    Q_UNUSED(file)
#endif
}

