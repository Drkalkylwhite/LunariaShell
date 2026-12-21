#include "Desktop.h"
#include <QCoreApplication>
#include <QImage>
#include <QDirIterator>
#include <QNetworkInterface>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QDesktopServices>
#include <dwmapi.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;
namespace {
constexpr UINT callback = WM_APP + 93;
ComPtr<IAudioEndpointVolume> speaker() {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> endpoint;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   IID_PPV_ARGS(&enumerator))) &&
        SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)))
        device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                         reinterpret_cast<void **>(endpoint.GetAddressOf()));
    return endpoint;
}

QString caption(HWND w) {
    wchar_t buf[512]{};
    GetWindowTextW(w, buf, 512);
    return QString::fromWCharArray(buf).trimmed();
}

BOOL CALLBACK collect(HWND w, LPARAM context) {
    DWORD pid = 0, cloaked = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() || !IsWindowVisible(w) || GetWindow(w, GW_OWNER)
        || (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
        || w == GetShellWindow() || !GetWindowTextLengthW(w)) return TRUE;
    DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (!cloaked) reinterpret_cast<QList<HWND> *>(context)->append(w);
    return TRUE;
}

quint64 ticks(FILETIME t) {
    return (quint64(t.dwHighDateTime) << 32) | t.dwLowDateTime;
}
}

Desktop::Desktop(bool preview) : tiling(preview || QCoreApplication::arguments().contains("--smoke")), demo(preview) {
    if (!demo) {
        for (const auto &folder : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
            QDirIterator it(folder, {"*.lnk"}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                it.next();
                const auto name = it.fileInfo().completeBaseName();
                if (!name.contains("uninstall", Qt::CaseInsensitive) && !name.startsWith("Удалить"))
                    apps.append({name, it.filePath()});
            }
        }
        std::sort(apps.begin(), apps.end(), [](const App &a, const App &b) {
            return a.name.localeAwareCompare(b.name) < 0;
        });
    } else {
        entries = {"Проводник", "Параметры", "Блокнот"};
        current = 1;
        activeTitle = entries[current].toString();
        for (const auto &entry : entries) apps.append({entry.toString(), {}});
    }
    sample();
    connect(&timer, &QTimer::timeout, this, &Desktop::refresh);
    if (!demo) {
        refresh();
        timer.start(800);
    }
}

Desktop::~Desktop() { release(); }

bool Desktop::attach(QQuickWindow *bar) {
    data.hWnd = reinterpret_cast<HWND>(bar->winId());
    data.uCallbackMessage = callback;
    data.uEdge = ABE_LEFT;
    registered = SHAppBarMessage(ABM_NEW, &data) != 0;
    if (!registered) return false;
    qApp->installNativeEventFilter(this);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Desktop::release);
    if (!RegisterHotKey(data.hWnd, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_SPACE))
        qWarning("Ctrl+Alt+Space unavailable");
    if (!RegisterHotKey(data.hWnd, 2, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'N'))
        qWarning("Ctrl+Alt+N unavailable");
    tray.hWnd = data.hWnd;
    tray.uID = 1;
    tray.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    tray.uCallbackMessage = callback+1;
    tray.hIcon = QImage(":/assets/logo.svg").scaled(32,32,Qt::KeepAspectRatio,Qt::SmoothTransformation).toHICON();
    wcscpy_s(tray.szTip,L"CaelestiaWin");
    Shell_NotifyIconW(NIM_ADD,&tray);
    place();
    return true;
}

void Desktop::release() {
    if (!data.hWnd) return;
    qApp->removeNativeEventFilter(this);
    UnregisterHotKey(data.hWnd, 1);
    UnregisterHotKey(data.hWnd, 2);
    Shell_NotifyIconW(NIM_DELETE,&tray);
    if (tray.hIcon) DestroyIcon(tray.hIcon);
    if (registered) SHAppBarMessage(ABM_REMOVE, &data);
    data.hWnd = nullptr;
    registered = false;
}

void Desktop::place() {
    if (!registered || placing) return;
    QScopedValueRollback<bool> guard(placing, true);
    int width = MulDiv(52, GetDpiForWindow(data.hWnd), 96);
    data.rc = {0, 0, width, GetSystemMetrics(SM_CYSCREEN)};
    SHAppBarMessage(ABM_QUERYPOS, &data);
    data.rc.right = data.rc.left + width;
    SHAppBarMessage(ABM_SETPOS, &data);
    SetWindowPos(data.hWnd, nullptr, data.rc.left, data.rc.top, width,
                 data.rc.bottom - data.rc.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

bool Desktop::nativeEventFilter(const QByteArray &, void *message, qintptr *) {
    const auto m = static_cast<MSG *>(message);
    if (m->hwnd != data.hWnd) return false;
    if (m->message == callback+1) {
        if (m->lParam == WM_LBUTTONUP) emit toggle("dash");
        if (m->lParam == WM_RBUTTONUP) emit toggle("controls");
    } else if (m->message == restart) {
        Shell_NotifyIconW(NIM_ADD,&tray);
        registered = SHAppBarMessage(ABM_NEW, &data) != 0;
        place();
    } else if (m->message == WM_HOTKEY && m->wParam == 1) {
        emit toggle("apps");
    } else if (m->message == WM_HOTKEY && m->wParam == 2) {
        emit toggle("notifications");
    } else if (m->message == WM_DISPLAYCHANGE || m->message == WM_DPICHANGED ||
               (m->message == callback && m->wParam == ABN_POSCHANGED && !placing)) {
        QTimer::singleShot(100, this, &Desktop::place);
    } else if (m->message == callback && m->wParam == ABN_FULLSCREENAPP) {
        full = m->lParam != 0;
        tiling.update(handles,full);
        emit fullscreen(full);
        if (m->lParam) emit dismiss();
        SetWindowPos(data.hWnd, m->lParam ? HWND_BOTTOM : HWND_TOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return false;
}

void Desktop::refresh() {
    QList<HWND> found;
    EnumWindows(collect, reinterpret_cast<LPARAM>(&found));
    // Keep slot order stable when the foreground window changes.

    handles.removeIf([&](HWND w) { return !found.contains(w); });
    for (auto w : found) if (!handles.contains(w)) handles.append(w);
    tiling.update(handles,full);
    HWND fg = GetForegroundWindow();
    int index = int(handles.indexOf(fg));

    QVariantList list;
    for (auto w : handles) list.append(caption(w));
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId()) index = current < list.size() ? current : -1;
    QString title = index >= 0 ? list[index].toString() : QStringLiteral("Рабочий стол");
    if (list != entries || index != current || title != activeTitle) {
        entries = list;
        current = index;
        activeTitle = title;
        emit windowsChanged();
    }
    sample();
}

void Desktop::sample() {
    FILETIME idle{}, kernel{}, user{};
    GetSystemTimes(&idle, &kernel, &user);
    const auto total = ticks(kernel) + ticks(user);
    if (total > prevTotal)
        metrics["cpu"] = qBound(0, qRound(100.0 - 100.0 * (ticks(idle) - prevIdle) / (total - prevTotal)), 100);
    prevTotal = total;
    prevIdle = ticks(idle);
    MEMORYSTATUSEX memory{sizeof(memory)};
    GlobalMemoryStatusEx(&memory);
    metrics["ram"] = int(memory.dwMemoryLoad);
    const auto disk = QStorageInfo::root();
    metrics["disk"] = disk.bytesTotal() > 0 ? qRound(100.0 * (1.0 - double(disk.bytesAvailable()) / disk.bytesTotal())) : 0;
    SYSTEM_POWER_STATUS power{};
    metrics["battery"] = GetSystemPowerStatus(&power) && power.BatteryLifePercent <= 100
                         && !(power.BatteryFlag & 128) ? int(power.BatteryLifePercent) : -1;
    QString network;
    for (const auto &iface : QNetworkInterface::allInterfaces()) {
        if (iface.flags().testFlag(QNetworkInterface::IsRunning) &&
            (iface.type() == QNetworkInterface::Ethernet || iface.type() == QNetworkInterface::Wifi)) {
            network = iface.type() == QNetworkInterface::Wifi ? "wifi" : "lan";
            if (network == "wifi") break;
        }
    }
    metrics["network"] = network;
    float level = 0;
    BOOL muted = false;
    auto audio = speaker();
    metrics["volume"] = audio && SUCCEEDED(audio->GetMasterVolumeLevelScalar(&level)) ? qRound(level * 100) : -1;
    if (audio) audio->GetMute(&muted);
    metrics["muted"] = bool(muted);
    emit statsChanged();
}

void Desktop::volume(int value) {
    if (demo) return;
    if (auto audio = speaker()) {
        value = qBound(0, value, 100);
        audio->SetMasterVolumeLevelScalar(value / 100.f, nullptr);
        metrics["volume"] = value;
        emit statsChanged();
    }
}

void Desktop::mute() {
    if (demo) return;
    if (auto audio = speaker()) audio->SetMute(!metrics["muted"].toBool(), nullptr);
    sample();
}

void Desktop::activate(int index) {
    auto w = handles.value(index);
    if (!w || !IsWindow(w)) return;
    if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE);
    SetForegroundWindow(w);
    refresh();
}

QStringList Desktop::shortcuts() const {
    QStringList paths;
    for (const auto &app : apps) paths.append(QDir::toNativeSeparators(app.path));
    return paths;
}

QVariantList Desktop::search(const QString &query) const {
    QVariantList results;
    for (int i = 0; i < apps.size(); ++i)
        if (apps[i].name.contains(query.trimmed(), Qt::CaseInsensitive))
            results.append(QVariantMap{{"name", apps[i].name}, {"index", i}});
    return results;
}

bool Desktop::launch(int index) {
    return !demo && index >= 0 && index < apps.size() &&
           QDesktopServices::openUrl(QUrl::fromLocalFile(apps[index].path));
}

void Desktop::settings(const QString &page) {
    if (!demo) QDesktopServices::openUrl(QUrl("ms-settings:" + page));
}
void Desktop::lock() { if (!demo) LockWorkStation(); }
void Desktop::tile(bool undo) {
    if (undo) { tiling.setEnabled(false); tiling.restore(); }
    else tiling.once();
}
