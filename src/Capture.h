#pragma once
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QVariantList>
#include <mutex>

class Capture final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)
public:
    explicit Capture(bool preview);
    bool active() const { return open; }
    int revision() const { return rev; }
    QString source() const;
    QImage snapshot() const;

    Q_INVOKABLE void begin();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool finish(int x, int y, int w, int h, const QVariantList &strokes, bool saveFile);
    static bool test();

signals:
    void changed();
    void notice(QString text);

private:
    QImage composite(int x, int y, int w, int h, const QVariantList &strokes) const;
    bool demo, open = false;
    int rev = 0;
    mutable std::mutex mutex;
    QImage screenImage;
};

class CaptureProvider final : public QQuickImageProvider {
public:
    explicit CaptureProvider(Capture *source) : QQuickImageProvider(QQuickImageProvider::Image), capture(source) {}
    QImage requestImage(const QString &, QSize *size, const QSize &) override;
private:
    Capture *capture;
};
