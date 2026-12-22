#pragma once
#include "Spectrum.h"
#include "MediaTimeline.h"
#include <QElapsedTimer>
#include "AppPaths.h"
#include "WorkspaceTransition.h"
#include <memory>
#include <QObject>
#include <QVariantMap>
#include <QNetworkAccessManager>
#include <QSettings>
#include <QTimer>
#include <QFutureWatcher>
#include <QQuickImageProvider>

class Icons : public QQuickImageProvider {
public:
    explicit Icons(std::shared_ptr<AppPaths> paths) : QQuickImageProvider(QQuickImageProvider::Image), paths(std::move(paths)) {}
    QImage requestImage(const QString &, QSize *, const QSize &) override;
private:
    const std::shared_ptr<AppPaths> paths;
};

struct MediaMonitor;

class Services final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap state MEMBER state NOTIFY changed)
    Q_PROPERTY(QVariantMap media MEMBER media NOTIFY mediaChanged)
    Q_PROPERTY(double mediaPosition READ mediaPosition NOTIFY mediaPositionChanged)
    Q_PROPERTY(QVariantMap lyrics MEMBER lyrics NOTIFY lyricsChanged)
    Q_PROPERTY(QVariantMap weather MEMBER weather NOTIFY weatherChanged)
    Q_PROPERTY(QVariantList schemes READ schemes CONSTANT)
    Q_PROPERTY(QVariantList wallpapers READ wallpapers NOTIFY wallpapersChanged)
    Q_PROPERTY(QVariantList spectrum READ spectrum NOTIFY spectrumChanged)
    Q_PROPERTY(double peak MEMBER peak NOTIFY peakChanged)
    Q_PROPERTY(QString pinnedDockScreen READ pinnedDockScreen NOTIFY pinnedDockChanged)
public:
    explicit Services(bool preview);
    ~Services() override;
    double mediaPosition() const { return timeline.position(mediaClock.elapsed()); }
    QString pinnedDockScreen() const { return dockScreen; }
    Q_INVOKABLE void togglePinnedDock(const QString &screen) {
        dockScreen=dockScreen.isEmpty() ? screen : QString();
        emit pinnedDockChanged();
    }
    int desktopCount() const { return state.value("count").toInt(); }
    int currentDesktop() const { return state.value("current").toInt(); }
    QVariantList schemes() const;
    QVariantList wallpapers() const { return wallList; }
    QVariantList spectrum() const { return specBands; }
    Q_INVOKABLE void option(QString key, QVariant value);
    Q_INVOKABLE void setScheme(QString id);
    Q_INVOKABLE bool exportTheme(const QString &filePath);
    Q_INVOKABLE bool importTheme(const QString &filePath);
    Q_INVOKABLE void exportThemeDialog();
    Q_INVOKABLE void importThemeDialog();
    Q_INVOKABLE void refreshWallpapers();
    Q_INVOKABLE void setWallpaper(QString path);
    Q_INVOKABLE void chooseWallpaper();
    Q_INVOKABLE void chooseAvatar();
    Q_INVOKABLE void workspace(int index);
    Q_INVOKABLE void workspaceStep(int delta);
    Q_INVOKABLE void shortcut(QString name);
    Q_INVOKABLE void play(QString command);
    Q_INVOKABLE void seekMedia(double seconds);
    Q_INVOKABLE void selectPlayer(QString id);
    Q_INVOKABLE void listen(bool enabled);
    Q_INVOKABLE void requestLyrics();
    Q_INVOKABLE void forecast(QString city);
    Q_INVOKABLE void session(QString command);
    static bool test();
    static int liveMediaTest();
    static int liveWorkspaceTest();
    static int nativeWorkspaceSwitchTest();
    int completedWorkspaceTransitions() const { return workspaceTransition.completed(); }
    bool workspaceTransitionActive() const { return workspaceTransition.active(); }
signals:
    void changed();
    void pinnedDockChanged();
    void mediaChanged();
    void mediaPositionChanged();
    void lyricsChanged();
    void weatherChanged();
    void wallpapersChanged();
    void spectrumChanged();
    void peakChanged();
    void notice(QString text);
private:
    void syncMediaTimeline(const QVariantMap &next);
    void palette();
    void update();
    void pollDesktops();
    void pollWorkspaceRequest();
    void request(QUrl url, bool geocode, int token);
    bool loadLocalLyrics(const QString &title, const QString &artist);
    QSettings prefs;
    QNetworkAccessManager network;
    QTimer poll, desktopPoll, workspacePoll, meter, forecastTimer;
    QFutureWatcher<QVariantMap> track;
    QTimer mediaEvents, mediaTicks;
    QElapsedTimer mediaClock;
    MediaTimeline timeline;
    std::shared_ptr<MediaMonitor> mediaMonitor;
    bool mediaBusy=false, mediaPending=false;
    QVariantMap state, media, lyrics, weather;
    QVariantMap customColors;
    QVariantList wallList, specBands;
    int listeners=0;
    Spectrum fft;
    QString activePlayerId, lastLyricsKey;
    double peak = 0;
    bool demo;
    WorkspaceTransition workspaceTransition;
    qint64 settleUntil = 0;
    int workspaceTarget = -1;
    int queuedWorkspace = -1;
    int generation = 0, lyricsGen = 0;
    QString lastWallpaper;
    QString dockScreen;
    qint64 modified = -1;
};
