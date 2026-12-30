#include <QApplication>
#include <QFontDatabase>
#include <QQuickStyle>
#include <QQmlApplicationEngine>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
#ifdef Q_OS_WASM
    // 浏览器版不能直接使用本机的中文字体。
    QFontDatabase::addApplicationFont(":/NotoSansSC.ttf");
    app.setFont(QFont("Noto Sans SC"));
    QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Han, "Noto Sans SC");
#endif
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
#if defined(Q_OS_WIN) && defined(QT_QML_DEBUG)
    // qmlpreview 监听源码文件，普通启动仍使用编译进程序的模块。
    if (qEnvironmentVariableIsSet("GIS_QML_PREVIEW"))
        engine.load(QUrl::fromLocalFile(qEnvironmentVariable("GIS_QML_PREVIEW")));
    else
#endif
        engine.loadFromModule("GISGraphicSystem", "Main");
    return app.exec();
}
