#pragma once
#include "PhotoFit.h"
#include "PhotoRaster.h"

// 点对是唯一的作业记录。剔除或修改检查点时重新平差，不累积矩阵误差。
class PhotoSession : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PhotoRaster* left MEMBER left)
    Q_PROPERTY(PhotoRaster* right MEMBER right)
    Q_PROPERTY(QVariantList pairs READ rows NOTIFY changed)
    Q_PROPERTY(bool valid READ valid NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(double rms READ rms NOTIFY changed)
    Q_PROPERTY(double checkRms READ checkRms NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool desktop READ desktop CONSTANT)
    Q_PROPERTY(bool demoAvailable READ demoAvailable CONSTANT)
public:
    QVariantList rows() const { return points; }
    bool valid() const { return fit.valid; }
    QString error() const { return fit.error; }
    double rms() const { return fit.rms; }
    double checkRms() const { return fit.checkRms; }
    bool busy() const { return working; }
    bool desktop() const;
    bool demoAvailable() const;
    Q_INVOKABLE QPointF project(bool fromLeft, QPointF p) const;
    Q_INVOKABLE void replace(QVariantList pairs);
    Q_INVOKABLE void importCsv(QString path = {});
    Q_INVOKABLE void exportCsv();
    Q_INVOKABLE bool saveProject(const QVariantMap &state, QString file = {});
    Q_INVOKABLE void openProject(QString file = {});
    Q_INVOKABLE void openScene();
    Q_INVOKABLE void process(QString action);
    Q_INVOKABLE void demo();
    Q_INVOKABLE void imageReady();
    Q_INVOKABLE void cancelDemo() { pending = 0; }
    Q_INVOKABLE bool validBoundary(const QVariantList &pixels) const;
    Q_INVOKABLE QVariantList parallelEdge(const QVariantList &pixels, QPointF cursor) const;
    Q_INVOKABLE QVariantList rectangle(const QVariantList &pixels) const;
    Q_INVOKABLE void exportFeatures(const QVariantList &features);
    Q_INVOKABLE QString measure(const QVariantList &pixels, bool polygon, bool save = false);
signals:
    void changed();
    void busyChanged();
    void notice(QString message);
    void imported();
    void projectRestored(QVariantMap state);
private:
    void parseCsv(const QByteArray &data);
    PhotoFit fit;
    QVariantList points;
    PhotoRaster *left = nullptr, *right = nullptr;
    bool working = false;
    int pending = 0;
    QTemporaryDir scratch;
};

