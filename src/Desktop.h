#pragma once
#include <QObject>
#include "Telemetry.h"
#include "Tiling.h"
#include <QAbstractNativeEventFilter>
#include <QQuickWindow>
#include <QTimer>
#include <QFutureWatcher>
#include <QVariantList>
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
    Q_PROPERTY(bool keepAwake READ keepAwake WRITE setKeepAwake NOTIFY statsChanged)
    Q_PROPERTY(bool hasPin READ hasPin NOTIFY pinChanged)
    Q_PROPERTY(QVariantList bindings MEMBER bindings NOTIFY bindingsChanged)
    Q_PROPERTY(bool startup READ startup NOTIFY bindingsChanged)
    Q_PROPERTY(bool preview READ preview CONSTANT)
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
    bool keepAwake() const { return telemetry.keepAwake(); }
    void setKeepAwake(bool enabled);
    bool hasPin() const;
    bool startup() const;
    Q_INVOKABLE bool setStartup(bool enabled);
    Q_INVOKABLE void captureShortcut(bool on) { editingShortcut=on; }
    Q_INVOKABLE QString bindKey(int index, int key, int modifiers);
    Q_INVOKABLE quintptr windowId(QQuickWindow *window) const {return window ? window->winId() : 0;}
    Q_INVOKABLE bool ownsPointer(QQuickWindow *window) const;
    void addBar(QQuickWindow *window);
    void dropBar(QQuickWindow *window);
    bool preview() const { return demo; }
    Q_INVOKABLE QString icon(int index) const { return QString::number(quintptr(handles.value(index))); }
    Tiling tiling;
    Q_INVOKABLE void tile(bool undo);
    Q_INVOKABLE bool floating(int index) const { return tiling.floating(handles.value(index)); }
    Q_INVOKABLE void toggleFloat(int index) { tiling.toggle(handles.value(index)); }
    Q_INVOKABLE void activate(int index);
    QStringList shortcuts() const;
    Q_INVOKABLE QVariantList search(const QString &query) const;
    Q_INVOKABLE bool launch(int index);
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE void focusPanel(QQuickWindow *window) const;
    Q_INVOKABLE void volume(int value);
    Q_INVOKABLE void mute();
    Q_INVOKABLE void toggleMic();
    Q_INVOKABLE bool selectOutput(const QString &id);
    Q_INVOKABLE void setBrightness(int value);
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
    bool editingShortcut=false;
    QVariantList bindings;
    QMap<quintptr,APPBARDATA> extraBars;
    QSet<quintptr> lowered;
    void refresh();
    void sample();
    void release();
    bool demo, registered = false, placing = false;
    NOTIFYICONDATAW tray{sizeof(NOTIFYICONDATAW)};
    APPBARDATA data{sizeof(APPBARDATA)};
    UINT restart = RegisterWindowMessageW(L"TaskbarCreated");
    void runBrightness(int target);
    QFutureWatcher<int> brightnessJob;
    int pendingBrightness = -1;
    int confirmedBrightness = -1;
    int requestedBrightness = -1;
    QTimer timer, pointerTimer;
    QList<HWND> handles;
    bool full = false;
    struct App { QString name, path; };
    QList<App> apps;
    QVariantList entries;
    QString activeTitle;
    int current = -1;
    QVariantMap metrics;
    QVariantList sessions, devices;
    Telemetry telemetry;
    QString cpuBrand;
    int cpuThreads = 0;
    quint64 prevIdle = 0, prevTotal = 0;
};
