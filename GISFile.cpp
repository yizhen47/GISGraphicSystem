#include "GISDocument.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDataStream>
#include <QIODevice>
#include <QRegularExpression>
#include <QTextStream>
#include <algorithm>
#include <climits>

using FeatureList = GISDocument::FeatureList;

QString readGeoJson(const QByteArray &, GISDocument::FeatureList &);

// TXT 每行记录一个要素，列之间使用制表符，顶点为成对的 X、Y。
QByteArray GISDocument::toText() const
{
    QByteArray data;
    QTextStream out(&data, QIODevice::WriteOnly);
    out.setRealNumberPrecision(17);
    out << "类型\tID\t名称\t颜色\t顶点坐标(m)\n";
    for (const auto &f : features) {
        out << f->type() << '\t' << f->id << '\t' << f->name << '\t' << f->color.name();
        for (GeoCoord p : f->vertices)
            out << '\t' << p.x() << '\t' << p.y();
        out << '\n';
    }
    out.flush();
    return data;
}

static bool readText(const QByteArray &text, FeatureList &loaded)
{
    QTextStream input(text);
    if (input.readLine() != "类型\tID\t名称\t颜色\t顶点坐标(m)")
        return false;
    QSet<int> ids;
    while (!input.atEnd()) {
        QStringList row = input.readLine().split('\t');
        if (row.size() < 6 || row.size() % 2 != 0)
            return false;
        int id = row[1].toInt();
        QColor color(row[3]);
        if (id <= 0 || id >= 2147483647 || ids.contains(id) || !color.isValid())
            return false;
        ids.insert(id);
        QPolygonF points;
        for (int i = 4; i < row.size(); i += 2) {
            bool okX, okY;
            double x = row[i].toDouble(&okX), y = row[i+1].toDouble(&okY);
            if (!okX || !okY || !qIsFinite(x) || !qIsFinite(y))
                return false;
            points.append({x, y});
        }
        if (row[0] == "点" && points.size() == 1)
            loaded.push_back(std::make_unique<GISPoint>(id, row[2], color, points));
        else if (row[0] == "线" && points.size() >= 2)
            loaded.push_back(std::make_unique<GISLine>(id, row[2], color, points));
        else if (row[0] == "面" && points.size() >= 3)
            loaded.push_back(std::make_unique<GISPolygon>(id, row[2], color, points));
        else
            return false;
    }
    return true;
}

bool GISDocument::fromText(const QByteArray &text)
{
    FeatureList loaded;
    if (!readText(text, loaded)) return false;
    replace(std::move(loaded), {});
    return true;
}

void GISDocument::replace(FeatureList loaded, Layers newLayers)
{
    beginResetModel();
    history.clear();
    history.setClean();
    const bool changedTarget = layers.targets != newLayers.targets;
    layers = std::move(newLayers);
    features = std::move(loaded);
    sortFeatures();
    nextId = 1;
    for (const auto &f : features) nextId = std::max(nextId, f->id + 1);
    endResetModel();
    if (changedTarget) emit targetsChanged();
}

// CSV 里名称和 WKT 都可能含逗号。带引号的字段以两个双引号表示一个双引号。
static bool csvFields(const QString &line, QStringList &fields)
{
    QString field;
    bool quoted = false, closed = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        QChar c = line[i];
        if (quoted) {
            if (c != '"') field += c;
            else if (i + 1 < line.size() && line[i + 1] == '"') {
                field += '"';
                ++i;
            } else {
                quoted = false;
                closed = true;
            }
        } else if (c == ',') {
            fields << field;
            field.clear();
            closed = false;
        } else if (closed) {
            if (!c.isSpace()) return false;
        } else if (c == '"') {
            if (!field.trimmed().isEmpty()) return false;
            field.clear();
            quoted = true;
        } else field += c;
    }
    fields << field;
    return !quoted;
}

static bool readXY(const QString &x, const QString &y, QPolygonF &points)
{
    bool okX, okY;
    const QPointF p(x.toDouble(&okX), y.toDouble(&okY));
    if (!okX || !okY || !qIsFinite(p.x()) || !qIsFinite(p.y())) return false;
    points.append(p);
    return true;
}

// 一个要素只有一列顶点，不能把多个部分或内环首尾拼接。
static bool readWkt(const QString &text, QString &type, QPolygonF &points)
{
    static const QRegularExpression wkt(
        R"(^\s*(?:(POINT|LINESTRING)\s*\(([^()]*)\)|POLYGON\s*\(\s*\(([^()]*)\)\s*\))\s*$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto match = wkt.match(text);
    if (!match.hasMatch()) return false;
    type = match.hasCaptured(3) ? "面" : match.captured(1).toUpper() == "POINT" ? "点" : "线";
    for (const auto &pair : match.captured(type == "面" ? 3 : 2).split(',')) {
        const auto xy = pair.simplified().split(' ');
        if (xy.size() != 2 || !readXY(xy[0], xy[1], points)) return false;
    }
    return true;
}

static bool addGeometry(FeatureList &items, const QString &type, const QPolygonF &points,
                        int id = 0, QString name = {}, QColor color = {})
{
    if (type == "点" && points.size() == 1)
        items.push_back(std::make_unique<GISPoint>(id, name, color.isValid() ? color : QColor("#d54a32"), points));
    else if (type == "线" && points.size() >= 2)
        items.push_back(std::make_unique<GISLine>(id, name, color.isValid() ? color : QColor("#13825d"), points));
    else if (type == "面" && points.size() >= 4 && points.isClosed() && GISPolygon::area(points) > 0)
        items.push_back(std::make_unique<GISPolygon>(id, name, color.isValid() ? color : QColor("#2964d9"), points));
    else return false;
    return true;
}

static QString readCsv(const QByteArray &data, FeatureList &items)
{
    if (!data.isValidUtf8()) return "请先把 CSV 另存为 UTF-8 编码。";
    QTextStream input(data);
    QStringList header;
    if (!csvFields(input.readLine(), header)) return "CSV 表头引号不完整。";
    for (auto &field : header) field = field.trimmed().toLower();
    auto column = [&](QString key, QString alternate) {
        return header.contains(key) ? header.indexOf(key) : header.indexOf(alternate);
    };
    const auto wkt = column("wkt", "geometry"), x = header.indexOf("x"), y = header.indexOf("y");
    const auto idCol = column("id", "编号"), nameCol = column("name", "名称"), colorCol = column("color", "颜色");
    if (wkt < 0 && (x < 0 || y < 0)) return "CSV 需要 WKT 列或 X、Y 两列，字段用英文逗号分隔。";
    int lineNumber = 1;
    while (!input.atEnd()) {
        const auto line = input.readLine();
        ++lineNumber;
        if (line.trimmed().isEmpty()) continue;
        const auto error = QString("CSV 第 %1 行").arg(lineNumber);
        QStringList row;
        if (!csvFields(line, row) || row.size() != header.size()) return error + "列数或引号有误。";
        QString type = "点";
        QPolygonF points;
        if (wkt >= 0) {
            if (!readWkt(row[wkt], type, points))
                return error + "的 WKT 无法读取，仅支持二维单点、单线和无孔单面。";
        } else if (!readXY(row[x], row[y], points)) return error + "的 X、Y 不是有效数字。";
        const QString name = row.value(nameCol).trimmed(), hex = row.value(colorCol).trimmed();
        if (name.contains('\t') || name.contains('\r')) return error + "名称包含制表符或回车。";
        QColor color(hex);
        if (!hex.isEmpty() && (!color.isValid() || !hex.startsWith('#') || hex.size() != 7))
            return error + "颜色应为 #RRGGBB。";
        if (!addGeometry(items, type, points, row.value(idCol).toInt(), name, color))
            return error + "顶点数量有误，或多边形未闭合、面积为零。";
    }
    return {};
}

QByteArray GISDocument::toCsv(const QString &type) const
{
    QByteArray data;
    QTextStream out(&data, QIODevice::WriteOnly);
    out.setRealNumberPrecision(17);
    out << "id,name,color,wkt\r\n";
    for (const auto &f : features) {
        if (f->type() != type) continue;
        QString name = f->name;
        name.replace('"', "\"\"");
        out << f->id << ",\"" << name << "\"," << f->color.name() << ",\"";
        out << (type == "点" ? "POINT (" : type == "线" ? "LINESTRING (" : "POLYGON ((");
        for (int i = 0; i < f->vertices.size(); ++i) {
            if (i) out << ", ";
            out << f->vertices[i].x() << ' ' << f->vertices[i].y();
        }
        out << (type == "面" ? "))" : ")") << "\"\r\n";
    }
    out.flush();
    return data;
}

// SHP 文件头和记录头中的长度以 16 位字为单位，记录内容采用小端字节序。
// 这里只读取 .shp 中的二维几何，不解析 .dbf 和 .prj。
static QString readShp(const QByteArray &data, FeatureList &items)
{
    QDataStream in(data);
    qint32 code, words, version, type;
    in >> code;
    in.skipRawData(20);
    in >> words;
    in.setByteOrder(QDataStream::LittleEndian);
    in >> version >> type;
    if (data.size() < 100 || code != 9994 || version != 1000 || qint64(words) * 2 != data.size())
        return "SHP 文件头或文件长度有误。";
    if (type != 1 && type != 3 && type != 5) return "仅支持二维 Point、PolyLine 和 Polygon 的 .shp 文件。";
    in.skipRawData(64);
    while (!in.atEnd()) {
        in.setByteOrder(QDataStream::BigEndian);
        qint32 number, size, shape;
        in >> number >> size;
        const qint64 bytes = qint64(size) * 2;
        if (in.status() != QDataStream::Ok || bytes < 4 || bytes > in.device()->bytesAvailable())
            return "SHP 记录不完整。";
        in.setByteOrder(QDataStream::LittleEndian);
        in >> shape;
        if (shape == 0 && bytes == 4) continue; // Null Shape
        const QString error = QString("SHP 第 %1 条记录").arg(number);
        if (shape != type) return error + "类型与文件头不一致。";
        qint32 count = 1;
        if (type == 1) {
            if (bytes != 20) return error + "点记录长度有误。";
        } else {
            if (bytes < 48) return error + "缺少顶点信息。";
            in.skipRawData(32); // 最小外接矩形
            qint32 parts, first;
            in >> parts >> count >> first;
            if (parts != 1) return error + "包含多部件或内环，请先在 QGIS 中转为无孔单部件。";
            if (first != 0 || count < 2 || 48 + qint64(count) * 16 != bytes)
                return error + "顶点数量有误。";
        }
        QPolygonF points;
        for (int i = 0; i < count; ++i) {
            double x, y;
            in >> x >> y;
            if (in.status() != QDataStream::Ok || !qIsFinite(x) || !qIsFinite(y))
                return error + "坐标无效。";
            points.append({x, y});
        }
        if (!addGeometry(items, type == 1 ? "点" : type == 3 ? "线" : "面", points))
            return error + "几何无效。";
    }
    return {};
}

QString GISDocument::appendData(const QString &format, const QByteArray &data)
{
    FeatureList items;
    QString error;
    if (format == "CSV") error = readCsv(data, items);
    else if (format == "GeoJSON") error = readGeoJson(data, items);
    else if (format == "SHP") error = readShp(data, items);
    else if (format != "TXT" || !readText(data, items)) error = "请使用本程序保存的 TXT 格式。";
    if (!error.isEmpty()) return error;
    if (items.empty()) return "文件中没有可添加的要素。";

    // 先保留能沿用的编号，再给缺失或重复的编号分配空位。整份文件通过才写入工程。
    QSet<int> used;
    for (const auto &f : features) used.insert(f->id);
    for (auto &f : items) {
        if (f->id <= 0 || f->id >= INT_MAX || used.contains(f->id)) f->id = 0;
        else used.insert(f->id);
    }
    int freeId = 1, next = nextId;
    for (auto &f : items) {
        f->ownerLayer = targetLayer(f->layer());
        if (f->id == 0) {
            while (used.contains(freeId)) ++freeId;
            if (freeId == INT_MAX) return "没有可用的要素 ID。";
            f->id = freeId++;
        }
        if (f->name.isEmpty()) f->name = f->type() + QString::number(f->id);
        next = std::max(next, f->id + 1);
    }
    importBatch(std::move(items), next);
    return {};
}

// 工程文件在原有 TXT 要素记录外保存显示状态，数据交换格式保持独立。
QByteArray GISDocument::toProject(const ViewState &state) const
{
    QJsonArray hidden, featureLayers, properties;
    for (const auto &f : features) {
        if (!f->visible) hidden.append(f->id);
        properties.append(QJsonObject::fromVariantMap(f->properties));
        featureLayers.append(f->layerId()); // 与 TXT 数据行一一对应
    }
    QJsonArray definitions, symbols, order, targets;
    for (int id = 0; id < layerCount(); ++id) {
        definitions.append(QJsonObject{{"id", id}, {"name", layerName(id)}, {"geometry", geometry(id)}});
        symbols.append(QJsonObject::fromVariantMap(style(id).values()));
    }
    for (int id : layers.order) order.append(id);
    for (int id : layers.targets) targets.append(id);
    QJsonObject project{{"format", "GISGraphicSystem"}, {"version", 2},
                        {"center", QJsonArray{state.center.x(), state.center.y()}},
                        {"zoom", state.zoom}, {"example", state.example},
                        {"layers", definitions}, {"layerOrder", order}, {"targets", targets},
                        {"properties", properties}, {"featureLayers", featureLayers}, {"styles", symbols},
                        {"hidden", hidden}, {"features", QString::fromUtf8(toText())}};
    return QJsonDocument(project).toJson();
}

bool GISDocument::fromProject(const QByteArray &data, ViewState &state)
{
    const auto project = QJsonDocument::fromJson(data).object();
    const int version = project["version"].toInt();
    const auto center = project["center"].toArray();
    double zoom = project["zoom"].toDouble();
    if (project["format"] != "GISGraphicSystem" || (version != 1 && version != 2)
        || center.size() != 2 || !center[0].isDouble() || !center[1].isDouble()
        || zoom < 0.0000001 || zoom > 100 || !project["example"].isBool()
        || !project["hidden"].isArray()) return false;
    FeatureList loaded;
    if (!readText(project["features"].toString().toUtf8(), loaded)) return false;
    QSet<int> hidden;
    for (const auto &value : project["hidden"].toArray()) {
        const int id = value.toInt();
        if (id <= 0 || hidden.contains(id)) return false;
        hidden.insert(id);
    }
    for (auto &f : loaded) f->visible = !hidden.remove(f->id);
    if (!hidden.isEmpty()) return false;

    Layers parsed;
    if (version == 2) {
        const auto definitions = project["layers"].toArray();
        const auto order = project["layerOrder"].toArray();
        const auto targets = project["targets"].toArray();
        const auto owners = project["featureLayers"].toArray();
        const auto extras = project["properties"].toArray();
        if (project.contains("properties") && (!project["properties"].isArray() || extras.size() != owners.size())) return false;
        if (definitions.size() < 3 || order.size() != definitions.size() || targets.size() != 3
            || !project["featureLayers"].isArray() || size_t(owners.size()) != loaded.size()) return false;
        parsed.byId.clear();
        parsed.order.clear();
        QSet<QString> names;
        QSet<int> seen;
        for (int i = 0; i < definitions.size(); ++i) {
            const auto entry = definitions[i].toObject();
            const int type = entry["geometry"].toInt(-1);
            const QString name = entry["name"].toString().trimmed();
            if (entry["id"].toInt(-1) != i || type < 0 || type > 2 || (i < 3 && type != i)
                || name.isEmpty() || names.contains(name)) return false;
            names.insert(name);
            parsed.byId.append(Layer{name, type, {}});
            const int id = order[i].toInt(-1);
            if (id < 0 || id >= definitions.size() || seen.contains(id)) return false;
            seen.insert(id);
            parsed.order.append(id);
        }
        auto matches = [&](int id, int type) {
            return id >= 0 && id < parsed.byId.size() && parsed.byId[id].geometry == type;
        };
        for (int type = 0; type < 3; ++type) {
            const int id = targets[type].toInt(-1);
            if (!matches(id, type)) return false;
            parsed.targets[type] = id;
        }
        for (int i = 0; i < owners.size(); ++i) {
            const int id = owners[i].toInt(-1);
            if (!matches(id, loaded[i]->layer())) return false;
            loaded[i]->ownerLayer = id;
            if (!extras.isEmpty()) {
                if (!extras[i].isObject()) return false;
                loaded[i]->properties = extras[i].toObject().toVariantMap();
            }
        }
    }
    if (version == 2 || project.contains("styles")) {
        const auto symbols = project["styles"].toArray();
        if (symbols.size() != parsed.byId.size()) return false;
        for (int id = 0; id < symbols.size(); ++id) {
            auto &layer = parsed.byId[id];
            if (!GISLayerStyle::parse(symbols[id].toObject().toVariantMap(), layer.geometry, layer.style)) return false;
        }
    }
    // 校验全部通过后再替换，读错时保留旧文档和视图。
    state = {{center[0].toDouble(), center[1].toDouble()}, zoom, project["example"].toBool()};
    replace(std::move(loaded), std::move(parsed));
    return true;
}
