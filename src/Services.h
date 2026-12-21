#pragma once
#include <QObject>
#include <QVariantMap>
#include <QNetworkAccessManager>
#include <QSettings>
#include <QTimer>
#include <QFutureWatcher>
#include <QQuickImageProvider>

class Icons : public QQuickImageProvider {
public:
    explicit Icons(QStringList paths) : QQuickImageProvider(QQuickImageProvider::Image), paths(std::move(paths)) {}
    QImage requestImage(const QString &, QSize *, const QSize &) override;
private:
    const QStringList paths;
};

class Services final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap state MEMBER state NOTIFY changed)
    Q_PROPERTY(QVariantMap media MEMBER media NOTIFY mediaChanged)
    Q_PROPERTY(QVariantMap weather MEMBER weather NOTIFY weatherChanged)
    Q_PROPERTY(double peak MEMBER peak NOTIFY peakChanged)
public:
    explicit Services(bool preview);
    int desktopCount() const { return state.value("count").toInt(); }
    int currentDesktop() const { return state.value("current").toInt(); }
    Q_INVOKABLE void option(QString key, QVariant value);
    Q_INVOKABLE void chooseWallpaper();
    Q_INVOKABLE void chooseAvatar();
    Q_INVOKABLE void workspace(int index);
    Q_INVOKABLE void shortcut(QString name);
    Q_INVOKABLE void play(QString command);
    Q_INVOKABLE void listen(bool enabled);
    Q_INVOKABLE void forecast(QString city);
    Q_INVOKABLE void session(QString command);
    static bool test();
signals:
    void changed();
    void mediaChanged();
    void weatherChanged();
    void peakChanged();
    void notice(QString text);
private:
    void palette();
    void update();
    void pollDesktops();
    void request(QUrl url, bool geocode, int token);
    QSettings prefs;
    QNetworkAccessManager network;
    QTimer poll, desktopPoll, meter, forecastTimer;
    QFutureWatcher<QVariantMap> track;
    QVariantMap state, media, weather;
    double peak = 0;
    bool demo, mediaInitialized = false;
    qint64 settleUntil = 0;
    int generation = 0;
    QString lastWallpaper;
    qint64 modified = -1;
};
