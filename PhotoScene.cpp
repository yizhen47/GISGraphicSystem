#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <optional>

namespace {
// A short-lived, loopback-only origin for the browser's ES modules and selected tiles.
class SceneServer : public QTcpServer {
public:
    using QTcpServer::QTcpServer;
    QByteArray page;
    QHash<QByteArray, QString> files;

    void incomingConnection(qintptr descriptor) override
    {
        auto *client = new QTcpSocket(this);
        if (!client->setSocketDescriptor(descriptor)) { client->deleteLater(); return; }
        client->setReadBufferSize(16384);
        connect(client, &QTcpSocket::disconnected, client, &QObject::deleteLater);
        connect(client, &QTcpSocket::readyRead, client, [this, client] {
            if (!client->canReadLine()) return;
            const auto request = client->readLine().trimmed().split(' ');
            client->disconnect(SIGNAL(readyRead()), client, nullptr);
            if (request.size() != 3 || request[0] != "GET") { client->abort(); return; }
            const auto path = request[1];
            QByteArray type = "text/html; charset=utf-8", body;
            if (path == "/") body = page;
            else if (path == "/done") QTimer::singleShot(500, this, &QObject::deleteLater);
            else {
                QFile file(files.value(path));
                if (!files.contains(path) || !file.open(QIODevice::ReadOnly)) {
                    client->write("HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n");
                    client->disconnectFromHost();
                    return;
                }
                type = path.endsWith(".js") ? "text/javascript" : "model/gltf-binary";
                body = file.readAll();
            }
            client->write("HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\nContent-Type: " + type
                          + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n");
            client->write(body);
            client->disconnectFromHost();
        });
    }
};
}

void openPhotoScene(QObject *owner, const QStringList &args, std::function<void(QByteArray, QString)> done)
{
    auto *server = new SceneServer(owner);
    auto fail = [&](QString error) { server->deleteLater(); done({}, error); };
    const auto app = QCoreApplication::applicationDirPath();
    QString location = qEnvironmentVariable("GIS_SCENE_ROOT");
    QFile settings(app + "/photo/scene-root.txt");
    if (location.isEmpty() && settings.open(QIODevice::ReadOnly))
        location = QString::fromUtf8(settings.readLine()).trimmed();
    const QDir root(location.isEmpty() ? app : location);
    QFile manifestFile(root.filePath("model_cache/manifest.json"));
    if (!manifestFile.open(QIODevice::ReadOnly)) return fail("找不到模型清单，请设置 GIS_SCENE_ROOT。");
    const auto manifest = QJsonDocument::fromJson(manifestFile.readAll()).object();
    const auto origin = manifest["origin"].toArray();
    if (manifest["crs"] != "EPSG:32648" || origin.size() < 2) return fail("模型需使用 EPSG:32648 并提供局部原点。");
    const double east = args.at(0).toDouble(), north = args.at(1).toDouble();
    const double x = east-origin[0].toDouble(), y = north-origin[1].toDouble();
    std::optional<double> top;
    QJsonArray urls;
    for (auto item : manifest["tiles"].toArray()) {
        const auto tile = item.toObject();
        if (!tile["detail"].toBool()) continue;
        const auto bounds = tile["bounds_local_enh"].toArray();
        const auto lo = bounds.at(0).toArray(), hi = bounds.at(1).toArray();
        if (lo.size() < 3 || hi.size() < 3) continue;
        auto contains = [&](double pad) {
            return x >= lo[0].toDouble()-pad && x <= hi[0].toDouble()+pad
                && y >= lo[1].toDouble()-pad && y <= hi[1].toDouble()+pad;
        };
        if (!contains(30)) continue;
        if (contains(0)) top = qMax(top.value_or(hi[2].toDouble()), hi[2].toDouble());
        const auto name = QFileInfo(tile["url"].toString()).fileName();
        if (!name.endsWith(".glb", Qt::CaseInsensitive) || name.contains(':')) return fail("模型瓦片名称无效。");
        const auto url = "/model/" + QByteArray::number(urls.size()) + ".glb";
        urls.append(QString::fromLatin1(url));
        server->files.insert(url, root.filePath("model_cache/"+name));
    }
    if (!top) return fail("坐标超出本地细节模型范围");
    for (const auto *module : {"build/three.module.js", "build/three.core.js", "examples/jsm/controls/OrbitControls.js",
                               "examples/jsm/loaders/GLTFLoader.js", "examples/jsm/utils/BufferGeometryUtils.js"})
        server->files.insert(QByteArray("/vendor/")+module, root.filePath(QStringLiteral("static/vendor/")+module));
    for (const auto &file : std::as_const(server->files))
        if (!QFileInfo(file).isFile()) return fail("缺少三维资源：" + QFileInfo(file).fileName());
    QFile html(":/PhotoScene.html");
    if (!html.open(QIODevice::ReadOnly)) return fail(html.errorString());
    const QJsonArray data{east, north, x, -y, *top, urls};
    server->page = html.readAll().replace("__DATA__", QJsonDocument(data).toJson(QJsonDocument::Compact));
    if (!server->listen(QHostAddress::LocalHost)) return fail(server->errorString());
    QTimer::singleShot(90000, server, &QObject::deleteLater);
    const auto url = QUrl(QString("http://127.0.0.1:%1/").arg(server->serverPort()));
    if (!QDesktopServices::openUrl(url)) return fail("无法打开默认浏览器");
    done({}, {});
}
