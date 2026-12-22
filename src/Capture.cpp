#include "Capture.h"
#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QScreen>
#include <QStandardPaths>
#include <windows.h>
#include <cmath>

namespace {
QImage grabActiveScreen(QRect &physRect) {
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    if (mon && GetMonitorInfoW(mon, &mi)) {
        physRect = QRect(mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top);
    } else {
        physRect = QRect(0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    }
    const int w = physRect.width();
    const int h = physRect.height();
    if (w <= 0 || h <= 0) return {};
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    auto old = SelectObject(mem, bmp);
    const bool ok = BitBlt(mem, 0, 0, w, h, screen, physRect.x(), physRect.y(), SRCCOPY | CAPTUREBLT) != 0;
    SelectObject(mem, old);
    QImage img = ok ? QImage::fromHBITMAP(bmp).convertToFormat(QImage::Format_ARGB32) : QImage();
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return img;
}

void drawAnnotations(QPainter &paint, const QVariantList &strokes, qreal ox, qreal oy, qreal dpr) {
    paint.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    for (const auto &item : strokes) {
        const auto m = item.toMap();
        const auto tool = m["tool"].toString();
        QColor col(m["color"].toString());
        if (!col.isValid()) col = QColor("#ffb4ab");
        const qreal width = qMax(2.0, m["width"].toDouble()) * dpr;
        if (tool == "pen" || tool == "highlighter") {
            const auto pts = m["points"].toList();
            if (pts.size() < 2) continue;
            if (tool == "highlighter") col.setAlphaF(0.36f);
            QPen pen(col, tool == "highlighter" ? width * 3.5 : width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            paint.setPen(pen);
            QPainterPath path;
            for (int i = 0; i < pts.size(); ++i) {
                const auto p = pts[i].toMap();
                const QPointF pt((p["x"].toDouble() - ox) * dpr, (p["y"].toDouble() - oy) * dpr);
                if (i == 0) path.moveTo(pt); else path.lineTo(pt);
            }
            paint.drawPath(path);
        } else {
            const QPointF a((m["x1"].toDouble() - ox) * dpr, (m["y1"].toDouble() - oy) * dpr);
            const QPointF b((m["x2"].toDouble() - ox) * dpr, (m["y2"].toDouble() - oy) * dpr);
            QPen pen(col, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            paint.setPen(pen);
            paint.setBrush(Qt::NoBrush);
            if (tool == "rect") {
                paint.drawRoundedRect(QRectF(a, b).normalized(), 6 * dpr, 6 * dpr);
            } else if (tool == "arrow") {
                paint.drawLine(a, b);
                const double angle = std::atan2(b.y() - a.y(), b.x() - a.x());
                const double head = 14.0 * dpr;
                const QPointF p1(b.x() - head * std::cos(angle - 0.45), b.y() - head * std::sin(angle - 0.45));
                const QPointF p2(b.x() - head * std::cos(angle + 0.45), b.y() - head * std::sin(angle + 0.45));
                paint.drawLine(b, p1);
                paint.drawLine(b, p2);
            }
        }
    }
}
}

Capture::Capture(bool preview) : demo(preview) {}

QString Capture::source() const {
    return open ? QStringLiteral("image://capture/screen?") + QString::number(rev) : QString();
}

QImage Capture::snapshot() const {
    std::lock_guard lock(mutex);
    return screenImage;
}

void Capture::begin() {
    QRect phys;
    QImage img = demo ? QImage(1280, 720, QImage::Format_ARGB32) : grabActiveScreen(phys);
    if (demo) img.fill(QColor("#141724"));
    if (img.isNull()) { emit notice("Не удалось захватить экран"); return; }
    {
        std::lock_guard lock(mutex);
        screenImage = std::move(img);
    }
    ++rev;
    open = true;
    emit changed();
}

void Capture::cancel() {
    if (!open) return;
    open = false;
    {
        std::lock_guard lock(mutex);
        screenImage = {};
    }
    emit changed();
}

QImage Capture::composite(int x, int y, int w, int h, const QVariantList &strokes) const {
    QImage src = snapshot();
    if (src.isNull() || w < 4 || h < 4) return {};
    auto *scr = qGuiApp ? QGuiApplication::screenAt(QCursor::pos()) : nullptr;
    if (!scr && qGuiApp) scr = qGuiApp->primaryScreen();
    const qreal dpr = scr ? scr->devicePixelRatio() : 1.0;
    const QRect crop = QRect(qRound(x * dpr), qRound(y * dpr), qRound(w * dpr), qRound(h * dpr)).intersected(src.rect());
    if (crop.isEmpty()) return {};
    QImage out = src.copy(crop);
    if (!strokes.isEmpty()) {
        QPainter paint(&out);
        drawAnnotations(paint, strokes, x, y, dpr);
        paint.end();
    }
    return out;
}

bool Capture::finish(int x, int y, int w, int h, const QVariantList &strokes, bool saveFile) {
    QImage out = composite(x, y, w, h, strokes);
    cancel();
    if (out.isNull()) return false;
    if (saveFile && !demo) {
        auto dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        if (dir.isEmpty()) dir = QDir::homePath();
        dir += "/Screenshots";
        QDir().mkpath(dir);
        const auto file = dir + "/Lunaria_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".png";
        if (out.save(file, "PNG")) {
            if (auto clip = QGuiApplication::clipboard()) clip->setImage(out);
            emit notice("Снимок сохранён · " + QFileInfo(file).fileName());
            return true;
        }
        emit notice("Не удалось сохранить снимок");
        return false;
    }
    if (auto clip = QGuiApplication::clipboard()) clip->setImage(out);
    emit notice("Снимок скопирован в буфер");
    return true;
}

bool Capture::test() {
    Capture cap(true);
    cap.begin();
    if (!cap.active() || cap.snapshot().isNull()) return false;
    QVariantList strokes{
        QVariantMap{{"tool", "rect"}, {"color", "#ff5555"}, {"width", 3}, {"x1", 20}, {"y1", 20}, {"x2", 80}, {"y2", 70}},
        QVariantMap{{"tool", "arrow"}, {"color", "#55ff55"}, {"width", 3}, {"x1", 25}, {"y1", 25}, {"x2", 75}, {"y2", 65}},
    };
    QImage out = cap.composite(10, 10, 100, 90, strokes);
    cap.cancel();
    return !cap.active() && !out.isNull() && out.width() >= 90 && out.height() >= 80;
}

QImage CaptureProvider::requestImage(const QString &, QSize *size, const QSize &) {
    QImage img = capture ? capture->snapshot() : QImage();
    if (img.isNull()) { img = QImage(16, 16, QImage::Format_ARGB32); img.fill(Qt::black); }
    if (size) *size = img.size();
    return img;
}
