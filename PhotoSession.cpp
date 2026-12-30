#include "PhotoSession.h"
#include "GISFeature.h"
#include <QSaveFile>
#include <algorithm>
#include <limits>
#include <QCoreApplication>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTextStream>

static QString sampleDir() { return QCoreApplication::applicationDirPath()+"/Taibai/"; }

bool PhotoSession::desktop() const
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool PhotoSession::demoAvailable() const { return desktop() && QFile::exists(sampleDir()+"pairs.csv"); }

void PhotoSession::demo()
{
    pending = 2;
    left->open(sampleDir()+"oblique.jpg");
    right->open(sampleDir()+"ortho.tif");
}

void PhotoSession::imageReady()
{
    replace({});
    if (pending && --pending == 0) importCsv(sampleDir()+"pairs.csv");
}

QPointF PhotoSession::project(bool fromLeft, QPointF p) const
{
    if (fit.valid) return (fromLeft ? fit.forward : fit.inverse).map(p);
    const auto src = (fromLeft ? left : right)->pixels();
    const auto dst = (fromLeft ? right : left)->pixels();
    if (src.isEmpty() || dst.isEmpty()) return {};
    return {p.x()*dst.width()/src.width(),p.y()*dst.height()/src.height()};
}

void PhotoSession::replace(QVariantList pairs)
{
    fit = PhotoFit::solve(pairs);
    for (auto &entry : pairs) {
        auto r = entry.toMap();
        r.remove("residual");
        if (fit.valid) {
            const auto delta = fit.forward.map(QPointF(r["ax"].toDouble(),r["ay"].toDouble()))
                             - QPointF(r["bx"].toDouble(),r["by"].toDouble());
            r["residual"] = std::hypot(delta.x(), delta.y());
        }
        entry = r;
    }
    points = pairs;
    right->compare(fit.valid ? left : nullptr,fit.forward);
    emit changed();
}

void PhotoSession::importCsv(QString path)
{
    if (!path.isEmpty()) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) parseCsv(file.readAll());
        else emit notice(file.errorString());
        return;
    }
    QPointer<PhotoSession> self(this);
    QFileDialog::getOpenFileContent("CSV (*.csv)",[self](const QString &path, const QByteArray &data){
        if (self && !path.isEmpty()) self->parseCsv(data);
    });
}

void PhotoSession::parseCsv(const QByteArray &data)
{
    QTextStream stream(data);
    const auto header = stream.readLine().split(',');
    if (header.mid(0,5) != QStringList{"ax","ay","bx","by","check"}) {
        emit notice("首行应为 ax,ay,bx,by,check，检查点填 1，控制点填 0"); return;
    }
    QVariantList pairs;
    const QStringList names{"ax","ay","bx","by"};
    const int bounds[]{left->pixels().width(),left->pixels().height(),right->pixels().width(),right->pixels().height()};
    while (!stream.atEnd()) {
        const auto row = stream.readLine().split(',');
        QVariantMap point;
        bool ok = row.size() >= 5 && (row[4] == "0" || row[4] == "1");
        for (int i=0; ok && i<4; ++i) {
            double x = row[i].toDouble(&ok);
            ok = ok && x >= 0 && x < bounds[i];
            point[names[i]] = x;
        }
        if (!ok) { emit notice(QString("第 %1 行格式或坐标范围有误").arg(pairs.size()+2)); return; }
        point["check"] = row[4]=="1";
        if (header.value(8)=="ecef_x" && !row.value(8).isEmpty()) {
            QVariantMap xyz;
            int index = 8;
            for (const auto key : {"x","y","z","reproj","angle"}) {
                double number = row.value(index++).toDouble(&ok);
                if (!ok || !qIsFinite(number)) { emit notice("交会结果格式有误"); return; }
                xyz[key] = number;
            }
            point["xyz"] = xyz;
        }
        pairs << point;
    }
    if (pairs.isEmpty()) { emit notice("文件中没有点对"); return; }
    replace(pairs);
    emit imported();
}

static void saveCsvFile(PhotoSession *session, const QByteArray &bytes, const QString &name)
{
#ifdef Q_OS_WIN
    const auto path = QFileDialog::getSaveFileName(nullptr,"导出成果",name,"CSV (*.csv)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".csv",Qt::CaseInsensitive)) { emit session->notice("请使用 .csv 后缀"); return; }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        emit session->notice(file.errorString());
    else emit session->notice("已导出 " + path);
#else
    QFileDialog::saveFileContent(bytes,name);
#endif
}

// 用指针最近的线段确定有符号偏移量，相邻偏移线在折点处相交。
QVariantList PhotoSession::parallelEdge(const QVariantList &pixels, QPointF cursor) const
{
    if (!right->metric() || pixels.size()<2) return {};
    const auto target = right->world(cursor);
    QList<QPointF> points, normals;
    double width = 0, nearest = std::numeric_limits<double>::max();
    for (const auto &v : pixels) {
        const auto p = right->world(v.toPointF());
        if (!points.isEmpty()) {
            const QLineF edge(points.last(),p);
            if (edge.length()<1e-5) return {};
            const auto dir = (p-edge.p1())/edge.length();
            normals << QPointF(-dir.y(),dir.x());
            const auto delta = target-edge.p1();
            const auto foot = edge.p1()+dir*std::clamp(QPointF::dotProduct(delta,dir),0.,edge.length());
            const double distance = QLineF(target,foot).length();
            if (distance<nearest) {
                nearest = distance;
                width = QPointF::dotProduct(delta,normals.last());
            }
        }
        points << p;
    }
    if (qAbs(width)<1e-5) return {};
    QVariantList result;
    QPolygonF shifted;
    for (int i=0; i<points.size(); ++i) {
        const auto before = normals[qMax(0,i-1)], after = normals[qMin(i,int(normals.size())-1)];
        const double divisor = 1+QPointF::dotProduct(before,after);
        if (divisor<1e-6) return {};
        const auto p = points[i]+(before+after)*(width/divisor);
        if (i && QPointF::dotProduct(p-shifted.last(),points[i]-points[i-1])<=0) return {};
        const auto pixel = right->fromWorld(p);
        if (!QRectF(QPointF(),right->pixels()).contains(pixel)) return {};
        shifted << p;
        result << pixel;
    }
    return result;
}

// 在投影平面构造直角，第三点只确定对边的位置。
QVariantList PhotoSession::rectangle(const QVariantList &pixels) const
{
    if (!right->metric() || pixels.size()!=3) return {};
    const auto a = right->world(pixels[0].toPointF());
    const auto edge = right->world(pixels[1].toPointF()) - a;
    const auto d = right->world(pixels[2].toPointF()) - a;
    const double len2 = QPointF::dotProduct(edge,edge);
    if (len2 < 1e-10) return {};
    const auto offset = d - edge * (QPointF::dotProduct(d,edge)/len2);
    if (QPointF::dotProduct(offset,offset) < 1e-10) return {};
    return {pixels[0],pixels[1],right->fromWorld(a+edge+offset),right->fromWorld(a+offset)};
}

bool PhotoSession::validBoundary(const QVariantList &pixels) const
{
    QPolygonF path;
    for (const auto &v : pixels) path << v.toPointF();
    if (path.size()<3) return false;
    if (!path.isClosed()) path << path.first();
    return !GISPolygon::selfIntersects(path) && GISPolygon::area(path)>0;
}

static QString wktText(const QPolygonF &path, bool polygon)
{
    QStringList coords;
    for (auto p : path) coords << QString::number(p.x(),'f',5)+' '+QString::number(p.y(),'f',5);
    if (polygon) return "POLYGON ((" + coords.join(',') + "))";
    return (path.size()==1 ? "POINT (" : "LINESTRING (") + coords.join(',') + ")";
}

void PhotoSession::exportFeatures(const QVariantList &features)
{
    if (!right->metric() || features.isEmpty()) return;
    QString csv = "name,code,wkt,crs\n";
    for (const auto &item : features) {
        const auto row = item.toMap();
        QPolygonF path;
        for (const auto &v : row["vertices"].toList()) path << right->world(v.toPointF());
        const bool polygon = row["kind"]=="area";
        if (path.isEmpty()) { emit notice("地物缺少坐标"); return; }
        if (polygon && !path.isClosed()) path << path.first();
        csv += row["name"].toString()+','+row["code"].toString()+",\""+wktText(path,polygon)+"\","+right->crs()+'\n';
    }
    saveCsvFile(this,csv.toUtf8(),"DLG.csv");
}

QString PhotoSession::measure(const QVariantList &pixels, bool polygon, bool save)
{
    if (pixels.isEmpty()) return "在 B 图逐点采集，撤销可回退顶点";
    QPolygonF path;
    for (const auto &value : pixels) {
        const auto p = value.toPointF();
        path << (right->metric() ? right->world(p) : p);
    }
    const QString unit = right->metric() ? " m" : " px";
    if (polygon && path.size()>=3) {
        if (!path.isClosed()) path << path.first();
        if (GISPolygon::selfIntersects(path) || GISPolygon::area(path)<=0) {
            if (save) emit notice("请先修正自交或退化的边界");
            return "无效边界 · 请撤回顶点";
        }
    }
    if (save && right->metric() && path.size()>=(polygon?4:2)) {
        const auto wkt = wktText(path,polygon);
        saveCsvFile(this, ("name,wkt,crs\n"+QString(polygon?"采集面":"采集线")+",\""+wkt+"\","+right->crs()+"\n").toUtf8(),"survey.csv");
    }
    const auto length = QString::number(GISFeature::pathLength(path),'f',2)+unit;
    return polygon && path.size()>=4 ? "周长 "+length+"    面积 "+QString::number(GISPolygon::area(path),'f',2)+unit+"²" : "长度 "+length;
}

void PhotoSession::exportCsv()
{
    QByteArray bytes;
    QTextStream out(&bytes,QIODevice::WriteOnly);
    out.setRealNumberPrecision(17);
    out << "ax,ay,bx,by,check,residual_px,b_world_x,b_world_y,ecef_x,ecef_y,ecef_z,reproj_px,angle_deg\n";
    for (const auto &pair : points) {
        auto r = pair.toMap();
        for (auto key : {"ax","ay","bx","by"}) out << r[key].toDouble() << ',';
        out << int(r["check"].toBool()) << ',' << r["residual"].toString() << ',';
        if (right->referenced()) {
            const auto p = right->world({r["bx"].toDouble(),r["by"].toDouble()});
            out << p.x() << ',' << p.y();
        } else out << ',';
        const auto xyz = r["xyz"].toMap();
        for (auto key : {"x","y","z","reproj","angle"}) out << ',' << xyz.value(key).toString();
        out << '\n';
    }
    out.flush();
    saveCsvFile(this,bytes,"tie-points.csv");
}

void PhotoSession::process(QString action)
{
#ifdef Q_OS_WIN
    if (working || left->busy() || right->busy() || left->path().isEmpty() || right->path().isEmpty()) return;
    QString script = "photo_align.py";
    QStringList args{action,left->path(),right->path()};
    if (action == "warp" && fit.valid) {
        auto file = QFileDialog::getSaveFileName(nullptr,"平面纠正至 B 网格","rectified.tif","GeoTIFF (*.tif)");
        if (file.isEmpty()) return;
        if (!file.endsWith(".tif",Qt::CaseInsensitive)) {
            emit notice("请使用 .tif 后缀，避免覆盖其他文件"); return;
        }
        const auto &h = fit.forward;
        const QJsonArray matrix{h.m11(),h.m21(),h.m31(),h.m12(),h.m22(),h.m32(),h.m13(),h.m23(),h.m33()};
        args << file << QString::fromUtf8(QJsonDocument(matrix).toJson(QJsonDocument::Compact));
    } else if (action == "stereo" && !points.isEmpty()) {
        const auto xml = QFileDialog::getOpenFileName(nullptr,"两张原始航片的空三成果",{},"BlocksExchange (*.xml)");
        if (xml.isEmpty()) return;
        script = "photo_stereo.py";
        QFile file(scratch.filePath("points.json"));
        const auto bytes = QJsonDocument::fromVariant(points).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size()) { emit notice(file.errorString());return; }
        args = {xml,left->path(),right->path(),file.fileName()};
    } else if (action != "match") return;
    working = true; emit busyChanged();
    photoJob(this,script,args,[this,action](auto data,QString error){
        working = false; emit busyChanged();
        if (!error.isEmpty()) { emit notice(error); return; }
        if (action == "warp") { emit notice("平面纠正已写入 GeoTIFF"); return; }
        const auto result = QJsonDocument::fromJson(data).array().toVariantList();
        if (result.isEmpty()) { emit notice("未获得有效结果，请核对输入");return; }
        if (action == "match") {
            replace(result); emit imported(); emit notice("已生成候选同名点，请逐点核对并独立采集检查点");
        } else if (result.size() == points.size()) {
            for (int i=0;i<points.size();++i) {
                auto p = points[i].toMap(); p["xyz"] = result[i]; points[i] = p;
            }
            emit changed(); emit notice("交会完成 · 选点查看地心坐标与重投影误差，CSV 含完整结果");
        }
    });
#else
    Q_UNUSED(action)
#endif
}
