#pragma once
#include <QString>
#include <QTransform>
#include <QVariantList>

// 图像像素坐标向右为 x 正方向，向下为 y 正方向。forward 从 a 映射到 b，inverse 从 b 映射到 a。
struct PhotoFit {
    QTransform forward, inverse;
    bool valid = false;
    QString error;
    double rms = 0, checkRms = 0; // 控制点、检查点在 b 图上的均方根误差（像素）
    static PhotoFit solve(const QVariantList &pairs);
};
