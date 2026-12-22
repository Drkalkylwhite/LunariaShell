#pragma once
#include <QObject>
#include "Telemetry.h"
#include "Tiling.h"
#include "AppPaths.h"
#include <memory>
#include <QAbstractNativeEventFilter>
#include <QQuickWindow>
#include <QTimer>
#include <QFutureWatcher>
#include <QVariantList>
#include <QSet>
#include <windows.h>
#include <shellapi.h>

class Desktop final : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
    Q_PROPERTY(QVariantList windows READ windows NOTIFY windowsChanged)
    Q_PROPERTY(QString title READ title NOTIFY windowsChanged)
    Q_PROPERTY(int selected READ selected NOTIFY windowsChanged)
    Q_PROPERTY(QVariantMap stats READ stats NOTIFY statsChanged)
    Q_PROPERTY(QVariantList audioApps READ audioApps NOTIFY audioAppsChanged)
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY audioAppsChanged)
    Q_PROPERTY(QVariantList audioInputs READ audioInputs NOTIFY audioAppsChanged)
    Q_PROPERTY(QVariantList clipboardItems READ clipboardItems NOTIFY clipboardChanged)
    Q_PROPERTY(bool keepAwake READ keepAwake WRITE setKeepAwake NOTIFY statsChanged)
    Q_PROPERTY(bool hasPin READ hasPin NOTIFY pinChanged)
    Q_PROPERTY(QVariantList bindings MEMBER bindings NOTIFY bindingsChanged)
    Q_PROPERTY(bool startup READ startup NOTIFY bindingsChanged)
    Q_PROPERTY(bool preview READ preview CONSTANT)
    Q_PROPERTY(int appsRevision READ appsRevision NOTIFY appsChanged)
public:
    explicit Desktop(bool preview);
    ~Desktop() override;
    bool attach(QQuickWindow *bar);
    bool nativeEventFilter(const QByteArray &, void *, qintptr *) override;
    QVariantList windows() const { return entries; }
    QString title() const { return activeTitle; }
    int selected() const { return current; }
    QVariantMap stats() const { return metrics; }
    QVariantList audioApps() const { return sessions; }
    QVariantList audioDevices() const { return devices; }
    QVariantList audioInputs() const { return inputs; }
    QVariantList clipboardItems() const { return clipHistory; }
    bool keepAwake() const { return telemetry.keepAwake(); }
    void setKeepAwake(bool enabled);
    bool hasPin() const;
    bool startup() const;
    Q_INVOKABLE bool setStartup(bool enabled);
    Q_INVOKABLE void captureShortcut(bool on) { editingShortcut=on; }
    Q_INVOKABLE QString bindKey(int index, int key, int modifiers);
    Q_INVOKABLE quintptr windowId(QQuickWindow *window) const {return window ? window->winId() : 0;}
    Q_INVOKABLE bool ownsPointer(QQuickWindow *window) const;
    Q_INVOKABLE void applyBackdrop(QQuickWindow *window, const QString &mode, bool light) const;
    void setBarPosition(const QString &pos);
    void setGameMode(bool on);
    Q_INVOKABLE void setDetailedTelemetry(bool on);
    void setClipboardConfig(bool enabled, bool persist);
    void addBar(QQuickWindow *window);
    void dropBar(QQuickWindow *window);
    bool preview() const { return demo; }
    Q_INVOKABLE QString icon(int index) const { return QString::number(quintptr(handles.value(index))); }
    Q_INVOKABLE QString windowExe(int index) const;
    Q_INVOKABLE int windowDesktop(int index) const;
    Q_INVOKABLE bool moveWindowToDesktop(int windowIndex, int desktopIndex);
    Tiling tiling;
    Q_INVOKABLE void tile(bool undo);
    Q_INVOKABLE bool floating(int index) const { return tiling.floating(handles.value(index)); }
    Q_INVOKABLE void toggleFloat(int index) { tiling.toggle(handles.value(index)); }
    Q_INVOKABLE void promoteMaster(int index) { tiling.promoteMaster(handles.value(index)); }
    Q_INVOKABLE void moveSlot(int index, int delta) { tiling.moveSlot(handles.value(index), delta); }
    Q_INVOKABLE void activate(int index);
    QStringList shortcuts() const;
    std::shared_ptr<AppPaths> appPaths() const { return pathStore; }
    int appsRevision() const { return appsRev; }
    Q_INVOKABLE void reloadApps(bool force = false);
    // True when a fullscreen / exclusive-mode application owns the foreground (games, video).
    bool foregroundFullscreen() const;
    Q_INVOKABLE QVariantList search(const QString &query) const;
    Q_INVOKABLE QVariantList searchFiles(const QString &query) const;
    Q_INVOKABLE QVariantList searchEmoji(const QString &query) const;
    Q_INVOKABLE bool toggleFavorite(int appIndex);
    Q_INVOKABLE bool isFavorite(int appIndex) const;
    Q_INVOKABLE bool launch(int index);
    Q_INVOKABLE bool openPath(const QString &path) const;
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE void removeClipboardItem(int index);
    Q_INVOKABLE void clearClipboard();
    Q_INVOKABLE void focusPanel(QQuickWindow *window) const;
    Q_INVOKABLE void volume(int value);
    Q_INVOKABLE void mute();
    Q_INVOKABLE void toggleMic();
    Q_INVOKABLE void setMicVolume(int value);
    Q_INVOKABLE bool selectOutput(const QString &id);
    Q_INVOKABLE bool selectInput(const QString &id);
    Q_INVOKABLE void setBrightness(int value, QQuickWindow *window = nullptr);
    Q_INVOKABLE void refreshAudio();
    Q_INVOKABLE void setAppVolume(const QString &id, int value);
    Q_INVOKABLE void toggleAppMute(const QString &id);
    Q_INVOKABLE void sendToBottom(QQuickWindow *window) const;
    Q_INVOKABLE bool verifyUnlock(const QString &secret) const;
    Q_INVOKABLE void setPin(const QString &pin);
    Q_INVOKABLE void settings(const QString &page);
    Q_INVOKABLE bool lock();
    static bool test();
signals:
    void windowsChanged();
    void statsChanged();
    void audioAppsChanged();
    void clipboardChanged();
    void favoritesChanged();
    void appsChanged();
    void pinChanged();
    void explorerRestarted();
    void shortcutConflict();
    void bindingsChanged();
    void brightnessChanged();
    void notice(QString text);
    void toggle(QString page);
    void pointerSample(QPoint position, bool pressed);
    void fullscreen(quintptr handle, bool active);
private:
    void place();
    void updateFullscreen();
    void onClipboardDataChanged();
    void loadClipboard();
    void saveClipboard();
    bool editingShortcut=false;
    QString barEdge = QStringLiteral("left");
    bool gameModeOn = false;
    bool detailedMetrics = false;
    bool clipEnabled = true;
    bool clipPersist = false;
    QVariantList bindings;
    QMap<quintptr,APPBARDATA> extraBars;
    QSet<quintptr> lowered;
    QSet<QString> favoritePaths;
    QVariantList clipHistory;
    void refresh();
    void sample();
    void release();
    bool demo, registered = false, placing = false;
    NOTIFYICONDATAW tray{sizeof(NOTIFYICONDATAW)};
    APPBARDATA data{sizeof(APPBARDATA)};
    UINT restart = RegisterWindowMessageW(L"TaskbarCreated");
    void runBrightness(int target, HMONITOR monitor = nullptr);
    QFutureWatcher<int> brightnessJob;
    int pendingBrightness = -1;
    HMONITOR pendingBrightnessMon = nullptr;
    int confirmedBrightness = -1;
    int requestedBrightness = -1;
    QTimer timer, pointerTimer;
    QList<HWND> handles;
    bool full = false;
    struct App { QString name, path; };
    QList<App> apps;
    static QList<App> scanApps(bool includeAppsFolder);
    void applyApps(QList<App> next);
    std::shared_ptr<AppPaths> pathStore = std::make_shared<AppPaths>();
    QFutureWatcher<QList<App>> appScan;
    qint64 lastAppScan = 0;
    int appsRev = 0;
    QVariantList entries;
    QString activeTitle;
    int current = -1;
    QVariantMap metrics;
    QVariantList sessions, devices, inputs;
    Telemetry telemetry;
    QString cpuBrand;
    int cpuThreads = 0;
    quint64 prevIdle = 0, prevTotal = 0;
};
