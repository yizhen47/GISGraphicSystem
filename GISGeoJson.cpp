#include "GISDocument.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <utility>

namespace {
bool validLonLat(double lon, double lat)
{
    return qIsFinite(lon) && qIsFinite(lat) && qAbs(lon) <= 180 && qAbs(lat) <= 90;
}

bool validGeometry(const QString &type, const QPolygonF &points)
{
    if (type == "Point") return points.size() == 1;
    if (type == "LineString") return points.size() >= 2 && GISFeature::pathLength(points) > 0;
    if (type != "Polygon" || points.size() < 4 || !points.isClosed()) return false;
    for (qsizetype i = 1; i < points.size(); ++i)
        if (points[i] == points[i - 1]) return false;
    return GISPolygon::area(points) > 0 && !GISPolygon::selfIntersects(points);
}

QString readFeature(const QJsonObject &feature, GISDocument::FeatureList &batch)
{
    if (feature.value("type") != "Feature" || feature.contains("coordinates") || feature.contains("features"))
        return "需要有效的 Feature。";
    const auto geometry = feature.value("geometry").toObject();
    if (feature.contains("crs") || geometry.contains("crs"))
        return "仅支持 RFC 7946 的 WGS84 经纬度，请先移除旧版坐标系声明并确认坐标系。";
    const QString type = geometry.value("type").toString();
    if ((type != "Point" && type != "LineString" && type != "Polygon")
        || geometry.contains("geometries") || geometry.contains("geometry") || geometry.contains("features"))
        return "仅支持二维 Point、LineString 和简单单环 Polygon。";

    QJsonArray positions = geometry.value("coordinates").toArray();
    if (type == "Point") positions = QJsonArray{QJsonValue(positions)};
    if (type == "Polygon") {
        if (positions.size() != 1) return "多边形必须只有一个外环，不能包含内环。";
        positions = positions.first().toArray();
        if (positions.size() < 4 || positions.at(0) != positions.at(positions.size() - 1))
            return "多边形需要至少四个位置，首尾坐标必须相同。";
    }
    QPolygonF points;
    for (const auto &position : std::as_const(positions)) {
        const auto xy = position.toArray();
        if (xy.size() != 2 || !xy[0].isDouble() || !xy[1].isDouble())
            return "每个位置必须恰好包含经度和纬度两个数字。";
        const double lon = xy[0].toDouble(), lat = xy[1].toDouble();
        if (!validLonLat(lon, lat)) return "经纬度超出 WGS84 范围。";
        points.append({(lon - 116) * 100000, (lat - 39) * 100000});
    }
    if (!validGeometry(type, points)) return "顶点数量不足、几何退化或多边形自交。";

    const auto properties = feature.value("properties");
    if (!properties.isObject() && !properties.isNull()) return "properties 必须是对象或 null。";
    auto extra = properties.toObject();
    const auto idValue = extra.contains("id") ? extra.take("id") : feature.value("id");
    const int id = idValue.isString() ? idValue.toString().toInt() : idValue.toInt();
    const auto nameValue = extra.take("name");
    const QString name = nameValue.toString();
    if ((!nameValue.isUndefined() && !nameValue.isString()) || name.contains('\t')
        || name.contains('\r') || name.contains('\n')) return "名称应为不含制表符和换行的字符串。";
    const auto colorValue = extra.take("color");
    const QString hex = colorValue.toString(type == "Point" ? "#d54a32" : type == "LineString" ? "#13825d" : "#2964d9");
    const QColor color(hex);
    if ((!colorValue.isUndefined() && !colorValue.isString()) || !color.isValid()
        || hex.size() != 7 || !hex.startsWith('#')) return "颜色应为 #RRGGBB。";

    if (type == "Point") batch.push_back(std::make_unique<GISPoint>(id, name, color, points));
    else if (type == "LineString") batch.push_back(std::make_unique<GISLine>(id, name, color, points));
    else batch.push_back(std::make_unique<GISPolygon>(id, name, color, points));
    batch.back()->properties = extra.toVariantMap();
    return {};
}
} // namespace

QString readGeoJson(const QByteArray &data, GISDocument::FeatureList &items)
{
    QJsonParseError parseError;
    const auto root = QJsonDocument::fromJson(data, &parseError).object();
    if (parseError.error != QJsonParseError::NoError)
        return QString("GeoJSON 解析失败（字节 %1）：%2").arg(parseError.offset).arg(parseError.errorString());
    if (root.contains("crs")) return "仅支持 RFC 7946 的 WGS84 经纬度，不支持 crs 声明。";
    QJsonArray features;
    if (root.value("type") == "FeatureCollection") {
        if (!root.value("features").isArray() || root.contains("geometry") || root.contains("coordinates"))
            return "GeoJSON 的 FeatureCollection 结构有误。";
        features = root.value("features").toArray();
    } else if (root.value("type") == "Feature") {
        features.append(root);
    } else {
        features.append(QJsonObject{{"type", "Feature"}, {"geometry", root}, {"properties", QJsonObject{}}});
    }
    if (features.isEmpty()) return "GeoJSON 中没有可添加的要素。";
    GISDocument::FeatureList batch;
    for (qsizetype i = 0; i < features.size(); ++i) {
        const QString error = readFeature(features.at(i).toObject(), batch);
        if (!error.isEmpty()) return QString("GeoJSON 第 %1 个要素：").arg(i + 1) + error;
    }
    for (auto &feature : batch) items.push_back(std::move(feature));
    return {};
}

QByteArray writeGeoJson(const GISDocument &document, int layerId, QString &error)
{
    error.clear();
    QJsonArray features;
    for (const auto &f : document.items()) {
        if (f->layerId() != layerId) continue;
        const QString type = f->type() == "点" ? "Point" : f->type() == "线" ? "LineString"
                           : f->type() == "面" ? "Polygon" : "";
        auto points = f->points();
        if (!validGeometry(type, points)) {
            error = QString("要素 %1 的几何无效或不支持，无法导出。").arg(f->featureId());
            return {};
        }
        // RFC 7946 要求外环逆时针，只调整导出副本。
        if (type == "Polygon") {
            double twiceArea = 0;
            for (qsizetype i = 2; i < points.size(); ++i) {
                const auto a = points.at(i - 1) - points.first(), b = points.at(i) - points.first();
                twiceArea += a.x() * b.y() - a.y() * b.x();
            }
            if (twiceArea < 0) std::reverse(points.begin(), points.end());
        }
        QJsonArray positions;
        for (const auto &point : std::as_const(points)) {
            const double lon = 116 + point.x() / 100000, lat = 39 + point.y() / 100000;
            if (!validLonLat(lon, lat)) {
                error = QString("要素 %1 的经纬度超出 WGS84 范围。").arg(f->featureId());
                return {};
            }
            positions.append(QJsonArray{lon, lat});
        }
        QJsonValue coordinates = positions;
        if (type == "Point") coordinates = positions.at(0);
        if (type == "Polygon") coordinates = QJsonArray{QJsonValue(positions)};
        auto properties = QJsonObject::fromVariantMap(f->properties);
        properties.insert("id", f->featureId());
        properties.insert("name", f->featureName());
        properties.insert("color", f->symbolColor().name());
        const QJsonObject geometry{{"type", type}, {"coordinates", coordinates}};
        features.append(QJsonObject{{"type", "Feature"}, {"geometry", geometry}, {"properties", properties}});
    }
    if (features.isEmpty()) {
        error = "该图层没有可导出的要素。";
        return {};
    }
    return QJsonDocument(QJsonObject{{"type", "FeatureCollection"}, {"features", features}}).toJson();
}
