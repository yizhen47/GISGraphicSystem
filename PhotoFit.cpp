#include "PhotoFit.h"
#include <QLineF>
#include <algorithm>
#include <array>
#include <cmath>

namespace {
struct Pair { QPointF a, b; bool check; };
using Row = std::array<double, 9>;

// 两图分别将控制点重心移到原点，平均半径缩放到 √2。
QTransform normalize(const QList<Pair> &points, QPointF Pair::*side, qsizetype count)
{
    QPointF center;
    for (const auto &p : points)
        if (!p.check) center += p.*side;
    center /= count;
    double radius = 0;
    for (const auto &p : points)
        if (!p.check) radius += QLineF(center, p.*side).length();
    const double s = radius > 0 ? std::sqrt(2.0) * count / radius : 0;
    return QTransform(s, 0, 0, s, -s * center.x(), -s * center.y());
}

// 单边 Jacobi SVD：使 DLT 矩阵各列正交，最短列对应最小二乘解。
bool solveDlt(QList<Row> &rows, Row &h)
{
    Row vectors[9]{};
    for (int i = 0; i < 9; ++i) vectors[i][i] = 1;
    for (int sweep = 0; sweep < 50; ++sweep) {
        bool changed = false;
        for (int i = 0; i < 8; ++i) {
            for (int j = i + 1; j < 9; ++j) {
                double a = 0, b = 0, c = 0;
                for (const auto &r : rows) {
                    a += r[i] * r[i];
                    b += r[j] * r[j];
                    c += r[i] * r[j];
                }
                if (std::abs(c) <= 1e-15 * (a + b)) continue;
                const double angle = 0.5 * std::atan2(2 * c, b - a);
                const double cs = std::cos(angle), sn = std::sin(angle);
                auto rotate = [&](Row &r) {
                    const double x = r[i], y = r[j];
                    r[i] = cs * x - sn * y;
                    r[j] = sn * x + cs * y;
                };
                for (auto &r : rows) rotate(r);
                for (auto &r : vectors) rotate(r);
                changed = true;
            }
        }
        if (!changed) break;
    }
    Row norm{};
    for (const auto &r : rows)
        for (int i = 0; i < 9; ++i) norm[i] += r[i] * r[i];
    const int k = int(std::min_element(norm.begin(), norm.end()) - norm.begin());
    std::sort(norm.begin(), norm.end());
    if (!(norm[1] - norm[0] > 1e-20 * norm[8])) return false;
    for (int i = 0; i < 9; ++i) h[i] = vectors[i][k];
    return true;
}
}

PhotoFit PhotoFit::solve(const QVariantList &pairs)
{
    auto fail = [](const QString &message) {
        PhotoFit result;
        result.error = message;
        return result;
    };
    QList<Pair> points;
    qsizetype count = 0;
    for (const auto &item : pairs) {
        const auto m = item.toMap();
        double xy[4];
        int i = 0;
        for (const auto key : {"ax", "ay", "bx", "by"}) {
            bool ok;
            const double value = m.value(key).toDouble(&ok);
            if (!ok || !std::isfinite(value)) return fail(QStringLiteral("点对坐标无效"));
            xy[i++] = value;
        }
        const bool check = m.value("check").toBool();
        points.append(Pair{{xy[0], xy[1]}, {xy[2], xy[3]}, check});
        if (!check) ++count;
    }
    if (count < 4) return fail(QStringLiteral("至少需要 4 对控制点"));

    const auto a = normalize(points, &Pair::a, count);
    const auto b = normalize(points, &Pair::b, count);
    QList<Row> rows;
    rows.reserve(2 * count);
    for (const auto &p : points) {
        if (p.check) continue;
        const QPointF src = a.map(p.a), dst = b.map(p.b);
        const double x = src.x(), y = src.y(), u = dst.x(), v = dst.y();
        rows.append(Row{x, y, 1, 0, 0, 0, -u*x, -u*y, -u});
        rows.append(Row{0, 0, 0, x, y, 1, -v*x, -v*y, -v});
    }
    Row h;
    if (!solveDlt(rows, h)) return fail(QStringLiteral("控制点分布退化，无法确定单应变换"));
    // Qt 用行向量，按 a 归一化、单应变换、b 反归一化的顺序相乘。
    QTransform t(h[0], h[3], h[6], h[1], h[4], h[7], h[2], h[5], h[8]);
    bool ok;
    const auto back = t.inverted(&ok);
    if (!ok || !(a.m11() > 0 && b.m11() > 0)) return fail(QStringLiteral("单应变换不可逆"));
    auto restore = [](QTransform from, QTransform transform, QTransform to) {
        if (std::abs(transform.m33()) > 1e-12) transform /= transform.m33();
        const double s = 1 / to.m11();
        return from * transform * QTransform(s, 0, 0, s, -to.dx() * s, -to.dy() * s);
    };
    PhotoFit fit;
    fit.forward = restore(a, t, b);
    fit.inverse = restore(b, back, a);

    for (const auto &p : points) {
        const QPointF d = fit.forward.map(p.a) - p.b;
        const double error = QPointF::dotProduct(d, d);
        if (!std::isfinite(error)) return fail(QStringLiteral("点对投影无效"));
        (p.check ? fit.checkRms : fit.rms) += error;
    }
    fit.rms = std::sqrt(fit.rms / count);
    if (points.size() > count) fit.checkRms = std::sqrt(fit.checkRms / (points.size() - count));
    fit.valid = true;
    return fit;
}
