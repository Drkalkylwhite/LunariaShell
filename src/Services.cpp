#include "Services.h"
#include "cpp/cam/hct.h"
#include <QDateTime>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QtConcurrentRun>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>
#include <servprov.h>
#include <objectarray.h>
#include <QRegularExpression>
#include <array>
#include <cmath>

std::shared_ptr<MediaMonitor> createMediaMonitor();
bool consumeMediaEvent(const std::shared_ptr<MediaMonitor> &);
QVariantMap readTrack(const QString &,const QVariantMap &,const QString &,const std::shared_ptr<MediaMonitor> &);

namespace {
struct KeyStep { WORD vk; bool up; };

bool sendKey(WORD vk, bool up) {
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    input.ki.wScan = WORD(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    const bool extended = (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_LWIN);
    input.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (extended ? KEYEVENTF_EXTENDEDKEY : 0);
    return SendInput(1, &input, sizeof(INPUT)) == 1;
}

bool sendSequence(const QList<KeyStep> &steps) {
    if (steps.isEmpty()) return false;
    bool ok = true;
    for (const auto &s : steps) {
        if (!sendKey(s.vk, s.up)) { ok = false; break; }
    }
    sendKey(VK_CONTROL, true);
    sendKey(VK_LWIN, true);
    return ok;
}

QList<KeyStep> planWorkspaceSwitch(int current, int target, int count) {
    QList<KeyStep> out;
    if (count < 2 || current < 0 || current >= count) return out;
    target = qBound(0, target, count - 1);
    const int delta = target - current;
    if (delta == 0) return out;
    const WORD arrow = delta > 0 ? VK_RIGHT : VK_LEFT;
    out.append({VK_LWIN, false});
    out.append({VK_CONTROL, false});
    for (int i = 0; i < std::abs(delta); ++i) {
        out.append({arrow, false});
        out.append({arrow, true});
    }
    out.append({VK_CONTROL, true});
    out.append({VK_LWIN, true});
    return out;
}

int relativeWorkspace(int count, int actual, int inFlight, int queued, int delta) {
    if (count < 1 || delta == 0) return -1;
    const int base = queued >= 0 ? queued : inFlight >= 0 ? inFlight : actual;
    if (base < 0 || base >= count) return -1;
    return int(qBound(qint64(0), qint64(base) + delta, qint64(count - 1)));
}

void chord(WORD key, bool ctrl = false, bool shift = false, bool alt = false) {
    QList<KeyStep> steps;
    steps.append({VK_LWIN, false});
    if (ctrl) steps.append({VK_CONTROL, false});
    if (shift) steps.append({VK_SHIFT, false});
    if (alt) steps.append({VK_MENU, false});
    steps.append({key, false});
    steps.append({key, true});
    if (alt) steps.append({VK_MENU, true});
    if (shift) steps.append({VK_SHIFT, true});
    if (ctrl) steps.append({VK_CONTROL, true});
    steps.append({VK_LWIN, true});
    sendSequence(steps);
    if (shift) sendKey(VK_SHIFT, true);
    if (alt) sendKey(VK_MENU, true);
}

struct SchemePreset {
    const char *id;
    const char *name;
    double hue;
    double chroma;
    const char *swatch;
};
constexpr SchemePreset kSchemes[] = {
    {"dynamic", "Динамическая (из обоев)", 274, 48, "#b8c4ff"},
    {"caelestia", "Caelestia", 274, 48, "#b8c4ff"},
    {"catppuccin", "Catppuccin Mocha", 292, 46, "#cba6f7"},
    {"rosepine", "Rosé Pine", 352, 44, "#ebbcba"},
    {"gruvbox", "Gruvbox", 68, 46, "#fabd2f"},
    {"nord", "Nord Frost", 214, 38, "#88c0d0"},
    {"tokyo", "Tokyo Night", 252, 52, "#7aa2f7"},
    {"emerald", "Emerald", 156, 44, "#74d6a8"},
};

QPair<int,int> desktops() {
    auto binary = [](const QString &subkey, const wchar_t *name) {
        DWORD size = 0;
        const auto wide = reinterpret_cast<LPCWSTR>(subkey.utf16());
        if (RegGetValueW(HKEY_CURRENT_USER,wide,name,RRF_RT_REG_BINARY,nullptr,nullptr,&size) != ERROR_SUCCESS
            || size == 0 || size > 65536) return QByteArray{};
        QByteArray bytes(size, Qt::Uninitialized);
        if (RegGetValueW(HKEY_CURRENT_USER,wide,name,RRF_RT_REG_BINARY,nullptr,bytes.data(),&size) != ERROR_SUCCESS)
            return QByteArray{};
        bytes.resize(size);
        return bytes;
    };
    const QString general = QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops");
    auto ids = binary(general, L"VirtualDesktopIDs");
    DWORD sessionId = 0;
    QByteArray active;
    if (ProcessIdToSessionId(GetCurrentProcessId(), &sessionId)) {
        const QString sessKey = QStringLiteral("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\SessionInfo\\%1\\VirtualDesktops").arg(sessionId);
        active = binary(sessKey, L"CurrentVirtualDesktop");
    }
    if (active.size() != 16) active = binary(general, L"CurrentVirtualDesktop");
    int count = int(ids.size()/16);
    for (int i=0; i<count; ++i)
        if (ids.mid(16*i,16) == active) return {count,i};
    return {qMax(1,count), count <= 1 ? 0 : -1};
}

// The internal interface is version-specific. Do not use it unless the
// exact service IID, OS build, desktop GUIDs and count all agree with Explorer.
// The first seven methods are the Win11 24H2/25H2 interface layout documented
// by the open-source VirtualDesktop and virtual-desktop-helper implementations.
// Only GetCurrentDesktop/GetDesktops/SwitchDesktop are called.
struct NativeVirtualDesktop : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE IsViewVisible(IUnknown*,BOOL*)=0;
    virtual HRESULT STDMETHODCALLTYPE GetId(GUID*)=0;
};
struct NativeVirtualDesktopManager : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetCount(UINT*)=0;
    virtual HRESULT STDMETHODCALLTYPE MoveViewToDesktop(IUnknown*,NativeVirtualDesktop*)=0;
    virtual HRESULT STDMETHODCALLTYPE CanViewMoveDesktops(IUnknown*,BOOL*)=0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentDesktop(NativeVirtualDesktop**)=0;
    virtual HRESULT STDMETHODCALLTYPE GetDesktops(IObjectArray**)=0;
    virtual HRESULT STDMETHODCALLTYPE GetAdjacentDesktop(NativeVirtualDesktop*,int,NativeVirtualDesktop**)=0;
    virtual HRESULT STDMETHODCALLTYPE SwitchDesktop(NativeVirtualDesktop*)=0;
};
constexpr GUID immersiveShell{0xC2F03A33,0x21F5,0x47FA,{0xB4,0xBB,0x15,0x63,0x62,0xA2,0xF2,0x39}};
constexpr GUID desktopService{0xC5E0CDCA,0x7B6E,0x41B2,{0x9F,0xC4,0xD9,0x39,0x75,0xCC,0x46,0x7B}};
constexpr GUID desktopManagerIid{0x53F5CA0B,0x158F,0x4124,{0x90,0x0C,0x05,0x71,0x58,0x06,0x0B,0x27}};
constexpr GUID desktopIid{0x3F07F4BE,0xB107,0x441A,{0xAF,0x0F,0x39,0xD8,0x25,0x29,0x07,0x2C}};

std::function<bool()> nativeWorkspaceSwitch(int current,int target,int count) {
    using Microsoft::WRL::ComPtr;
    wchar_t buildString[24]{}; DWORD size=sizeof(buildString);
    if (RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                    L"CurrentBuildNumber",RRF_RT_REG_SZ,nullptr,buildString,&size)!=ERROR_SUCCESS) return {};
    const int build=QString::fromWCharArray(buildString).toInt();
    // Allow known interface generations only; anything else keeps Windows'
    // normal keyboard switching rather than attempting an unverified vtable.
    if (build!=26100 && build!=26200 && build!=26300) return {};
    if (count<2 || current<0 || current>=count || target<0 || target>=count) return {};
    const wchar_t *key=L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops";
    DWORD bytes=0;
    if (RegGetValueW(HKEY_CURRENT_USER,key,L"VirtualDesktopIDs",RRF_RT_REG_BINARY,nullptr,nullptr,&bytes)!=ERROR_SUCCESS ||
        bytes!=DWORD(count*sizeof(GUID))) return {};
    QByteArray ids(int(bytes),Qt::Uninitialized);
    if (RegGetValueW(HKEY_CURRENT_USER,key,L"VirtualDesktopIDs",RRF_RT_REG_BINARY,nullptr,ids.data(),&bytes)!=ERROR_SUCCESS) return {};
    auto matches=[&](NativeVirtualDesktop *desk,int i) {
        GUID expected{},actual{};
        memcpy(&expected,ids.constData()+i*sizeof(GUID),sizeof(GUID));
        return desk && SUCCEEDED(desk->GetId(&actual)) && IsEqualGUID(expected,actual);
    };
    ComPtr<IServiceProvider> shell;
    if (FAILED(CoCreateInstance(immersiveShell,nullptr,CLSCTX_LOCAL_SERVER,
                                IID_PPV_ARGS(shell.GetAddressOf())))) return {};
    ComPtr<NativeVirtualDesktopManager> manager;
    if (FAILED(shell->QueryService(desktopService,desktopManagerIid,
            reinterpret_cast<void**>(manager.GetAddressOf()))) || !manager) return {};
    ComPtr<IObjectArray> list;
    if (FAILED(manager->GetDesktops(list.GetAddressOf())) || !list) return {};
    UINT actualCount=0;
    if (FAILED(list->GetCount(&actualCount)) || actualCount!=UINT(count)) return {};
    ComPtr<NativeVirtualDesktop> active,chosen;
    if (FAILED(manager->GetCurrentDesktop(active.GetAddressOf())) || !matches(active.Get(),current)) return {};
    for(int i=0;i<count;++i) {
        ComPtr<NativeVirtualDesktop> desktop;
        if (FAILED(list->GetAt(UINT(i),desktopIid,reinterpret_cast<void**>(desktop.GetAddressOf()))) ||
            !matches(desktop.Get(),i)) return {};
        if (i==target) chosen=desktop;
    }
    if (!chosen) return {};
    return [manager,chosen,current,target,count] {
        if (desktops()!=QPair<int,int>{count,current}) return false;
        QElapsedTimer clock; clock.start();
        const HRESULT result=manager->SwitchDesktop(chosen.Get());
        qInfo() << "Workspace native no-animation switch" << SUCCEEDED(result)
                << "target" << target << "ms" << clock.elapsed();
        return SUCCEEDED(result);
    };
}

double soundLevel() {
    using Microsoft::WRL::ComPtr;
    static ComPtr<IAudioMeterInformation> meter;
    static int age = 0;
    if (!meter || ++age > 80) {
        age = 0;
        meter.Reset();
        ComPtr<IMMDeviceEnumerator> enumerator;
        ComPtr<IMMDevice> device;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                       IID_PPV_ARGS(&enumerator))) &&
            SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)))
            device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr,
                             reinterpret_cast<void **>(meter.GetAddressOf()));
    }
    float level = 0;
    if (meter) meter->GetPeakValue(&level);
    return level;
}

QImage captureWindowThumbnail(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return {};
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return {};
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w < 16 || h < 16 || w > 8192 || h > 8192) return {};
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    auto old = SelectObject(mem, bmp);
    const BOOL ok = PrintWindow(hwnd, mem, PW_RENDERFULLCONTENT);
    SelectObject(mem, old);
    QImage img = ok ? QImage::fromHBITMAP(bmp) : QImage();
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    if (img.isNull()) return {};
    return img.scaled(280, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

QVariantList parseLrcText(const QString &raw, bool &syncedOut) {
    QVariantList lines;
    static const QRegularExpression rx(R"(\[(\d+):(\d+(?:\.\d+)?)\]\s*(.*))");
    bool hasTimed = false;
    for (const auto &rawLine : raw.split('\n')) {
        auto m = rx.match(rawLine);
        if (m.hasMatch()) {
            hasTimed = true;
            const double sec = m.captured(1).toInt() * 60.0 + m.captured(2).toDouble();
            const auto text = m.captured(3).trimmed();
            if (!text.isEmpty()) lines << QVariantMap{{"time", sec}, {"text", text}};
        }
    }
    if (hasTimed) {
        syncedOut = true;
        return lines;
    }
    syncedOut = false;
    for (const auto &rawLine : raw.split('\n')) {
        const auto text = rawLine.trimmed();
        if (!text.isEmpty()) lines << QVariantMap{{"time", -1.0}, {"text", text}};
    }
    return lines;
}
QImage imageFromAlphaBitmap(HBITMAP bmp) {
    BITMAP bm{};
    if (!GetObjectW(bmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return {};
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = bm.bmWidth;
    info.bmiHeader.biHeight = -bm.bmHeight;          // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    QImage img(bm.bmWidth, bm.bmHeight, QImage::Format_ARGB32_Premultiplied);
    HDC dc = GetDC(nullptr);
    const int rows = GetDIBits(dc, bmp, 0, UINT(bm.bmHeight), img.bits(), &info, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    return rows == bm.bmHeight ? img : QImage();
}
}

QImage Icons::requestImage(const QString &id, QSize *size, const QSize &) {
    QImage image;
    if (id.startsWith("thumb/")) {
        const auto clean = id.mid(6).section('?', 0, 0);
        auto hwnd = reinterpret_cast<HWND>(clean.toULongLong());
        image = captureWindowThumbnail(hwnd);
        if (image.isNull() && IsWindow(hwnd)) {
            auto icon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICON));
            if (icon) image = QImage::fromHICON(icon);
        }
    } else if (id.startsWith("app/")) {
        const auto path = paths ? paths->at(id.mid(4).toInt()) : QString();
        if (path.startsWith("shell:", Qt::CaseInsensitive)) {
            // Store / UWP apps and other shell:AppsFolder entries have no file to extract an icon from.
            const HRESULT com = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
            IShellItem *item = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(reinterpret_cast<LPCWSTR>(path.utf16()),nullptr,IID_PPV_ARGS(&item))) && item) {
                IShellItemImageFactory *factory = nullptr;
                if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&factory))) && factory) {
                    HBITMAP bmp = nullptr;
                    if (SUCCEEDED(factory->GetImage(SIZE{64,64},SIIGBF_ICONONLY|SIIGBF_BIGGERSIZEOK,&bmp)) && bmp) {
                        image = imageFromAlphaBitmap(bmp);
                        DeleteObject(bmp);
                    }
                    factory->Release();
                }
                item->Release();
            }
            if (SUCCEEDED(com)) CoUninitialize();
        } else if (!path.isEmpty()) {
            const HRESULT com = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            SHFILEINFOW info{};
            if (SHGetFileInfoW(reinterpret_cast<LPCWSTR>(path.utf16()),0,&info,sizeof(info),
                               SHGFI_ICON | SHGFI_LARGEICON) && info.hIcon) {
                image = QImage::fromHICON(info.hIcon);
                DestroyIcon(info.hIcon);
            }
            if (SUCCEEDED(com)) CoUninitialize();
        }
    } else {
        auto hwnd = reinterpret_cast<HWND>(id.toULongLong());
        if (IsWindow(hwnd)) {
            auto icon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICON));
            if (icon) image = QImage::fromHICON(icon);
            if (image.isNull()) {
                DWORD pid = 0;
                GetWindowThreadProcessId(hwnd, &pid);
                auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (process) {
                    wchar_t path[4096]; DWORD n = 4096;
                    if (QueryFullProcessImageNameW(process,0,path,&n) && ExtractIconExW(path,0,&icon,nullptr,1) == 1 && icon) {
                        image = QImage::fromHICON(icon);
                        DestroyIcon(icon);
                    }
                    CloseHandle(process);
                }
            }
        }
    }
    if (image.isNull()) image = QImage(":/assets/logo.svg");
    if (size) *size = image.size();
    return image;
}

Services::Services(bool preview)
    : prefs(QSettings::IniFormat,QSettings::UserScope,"CaelestiaWin","Shell"), demo(preview) {
    for (const auto key : {"frame","dock","dynamic","motion","osd","banners","desktopClock","autoGameMode","clipboardHistory"})
        state[key] = preview || prefs.value(key,true).toBool();
    state["gameMode"] = false;
    state["clipboardPersist"] = !preview && prefs.value("clipboardPersist", false).toBool();
    state["barPosition"] = preview ? QStringLiteral("left") : prefs.value("barPosition", "left").toString();
    state["backdrop"] = preview ? QStringLiteral("solid") : prefs.value("backdrop", "solid").toString();
    state["pins"]=preview ? QStringList{} : prefs.value("pins").toStringList();
    state["traySort"]=preview ? false : prefs.value("traySort",false).toBool();
    specBands.reserve(Spectrum::kBands);
    for (int i = 0; i < Spectrum::kBands; ++i)
        specBands << (preview ? (0.18 + 0.35 * std::abs(std::sin(i * 0.42))) : 0.0);
    state["user"] = preview ? QStringLiteral("Caelestia") : qEnvironmentVariable("USERNAME","Windows");
    state["light"] = !preview && prefs.value("light",false).toBool();
    state["scheme"] = preview ? QStringLiteral("dynamic") : prefs.value("scheme","dynamic").toString();
    state["city"] = preview ? QStringLiteral("Кавасаки") : prefs.value("city","").toString();
    if (!preview) customColors = prefs.value("customColors").toMap();
    const auto avatarFile = QFileInfo(prefs.fileName()).dir().filePath("avatar.png");
    state["avatar"] = !preview && QFileInfo::exists(avatarFile)
        ? QUrl::fromLocalFile(avatarFile).toString() + "?" + QString::number(QFileInfo(avatarFile).lastModified().toMSecsSinceEpoch())
        : QString();
    if (preview) {
        weather["name"] = QStringLiteral("Кавасаки, Япония");
        weather["temperature_2m"] = 12.4;
        weather["apparent_temperature"] = 10.2;
        weather["relative_humidity_2m"] = 62;
        weather["wind_speed_10m"] = 11.4;
        weather["weather_code"] = 2;
        weather["sunrise"] = QStringLiteral("06:48");
        weather["sunset"] = QStringLiteral("16:32");
        QVariantList days;
        const auto today = QDate::currentDate();
        const int codes[7] = {2, 0, 1, 61, 3, 0, 2};
        const int mins[7] = {6, 5, 7, 8, 6, 4, 5};
        const int maxs[7] = {13, 15, 14, 11, 12, 14, 15};
        for (int i = 0; i < 7; ++i)
            days << QVariantMap{{"date", today.addDays(i).toString(Qt::ISODate)},
                                {"code", codes[i]}, {"min", mins[i]}, {"max", maxs[i]}};
        weather["forecast"] = days;
        media = QVariantMap{
            {"sessionId", "demo-spotify"},
            {"playerLabel", "Spotify"},
            {"title", "Midnight City"},
            {"album", "Hurry Up, We're Dreaming"},
            {"artist", "M83"},
            {"playing", true},
            {"canSeek", true},
            {"position", 94},
            {"duration", 243},
            {"players", QVariantList{
                QVariantMap{{"id", "demo-spotify"}, {"label", "Spotify"}, {"playing", true}},
                QVariantMap{{"id", "demo-ytm"}, {"label", "YT Music"}, {"playing", false}}
            }}
        };
    }
    mediaClock.start();
    timeline.sync({},media,0,QDateTime::currentMSecsSinceEpoch());
    connect(&mediaTicks,&QTimer::timeout,this,[this] {
        emit mediaPositionChanged();
        if (!timeline.advancing(mediaClock.elapsed())) mediaTicks.stop();
    });
    if (!demo) mediaMonitor=createMediaMonitor();
    connect(&track,&QFutureWatcher<QVariantMap>::finished,this,[this] {
        auto latest = track.result();
        // Keep the last valid metadata on transient WinRT errors. A genuinely
        // closed media session returns an empty map and clears the card.
        if (!latest.contains("error") && latest != media) {
            syncMediaTimeline(latest);
            latest.remove("confirmedSeek");
            media = latest;
            emit mediaChanged();
            emit mediaPositionChanged();
        }
        mediaBusy=false;
        if (std::exchange(mediaPending,false) || consumeMediaEvent(mediaMonitor)) play({});
    });
    connect(&mediaEvents,&QTimer::timeout,this,[this] {
        if (consumeMediaEvent(mediaMonitor)) play({});
    });
    if (!demo) mediaEvents.start(100);
    connect(&meter,&QTimer::timeout,this,[this] {
        const auto nextBands = fft.bands();
        if (nextBands != specBands) {
            specBands = nextBands;
            emit spectrumChanged();
        }
        const auto nextPeak = soundLevel();
        if (nextPeak != peak) {
            peak = nextPeak;
            emit peakChanged();
        }
    });
    connect(&poll,&QTimer::timeout,this,&Services::update);
    connect(&desktopPoll,&QTimer::timeout,this,&Services::pollDesktops);
    connect(&workspacePoll,&QTimer::timeout,this,&Services::pollWorkspaceRequest);
    workspacePoll.setInterval(35);
    connect(&forecastTimer,&QTimer::timeout,this,[this]{ forecast(state["city"].toString()); });
    pollDesktops();
    update();
    if (!demo) {
        poll.start(1400);
        desktopPoll.start(260);
        forecastTimer.start(1800000);
        if (!state["city"].toString().isEmpty()) forecast(state["city"].toString());
    }
}

Services::~Services() {
    mediaEvents.stop();
    mediaTicks.stop();
    if (mediaBusy) track.waitForFinished();
}

void Services::syncMediaTimeline(const QVariantMap &next) {
    const auto now=mediaClock.elapsed();
    timeline.sync(media,next,now,QDateTime::currentMSecsSinceEpoch());
    if (!demo && timeline.advancing(now)) {
        if (!mediaTicks.isActive()) mediaTicks.start(200);
    } else mediaTicks.stop();
}

void Services::pollDesktops() {
    if (!demo && workspaceTarget >= 0) return;
    const auto [count,current] = demo ? QPair<int,int>{3,1} : desktops();
    if (state["count"] != count || state["current"] != current) {
        state["count"] = count;
        state["current"] = current;
        emit changed();
    }
}

void Services::update() {
    // Workspace state has its own 260 ms timer. Avoid doing the same
    // registry/desktop enumeration again on each wallpaper/media tick.
    wchar_t file[4096]{};
    SystemParametersInfoW(SPI_GETDESKWALLPAPER,4096,file,0);
    auto path = QString::fromWCharArray(file);
    if (path.isEmpty()) {
        auto cached = qEnvironmentVariable("APPDATA") + "/Microsoft/Windows/Themes/TranscodedWallpaper";
        if (QFileInfo::exists(cached)) path = cached;
    }
    auto stamp = QFileInfo(path).lastModified().toMSecsSinceEpoch();
    if (path != lastWallpaper || stamp != modified) {
        modified = stamp;
        lastWallpaper = path;
        state["wallpaperUrl"] = !path.isEmpty() && QFileInfo::exists(path)
            ? QUrl::fromLocalFile(path).toString() + "?" + QString::number(stamp)
            : QString();
        palette();
    }
    if (!demo && !mediaBusy) play({});
}

void Services::palette() {
    using material_color_utilities::Hct;
    double hue = 274;
    double primaryChroma = 48;
    double wallLum = 0.25;
    const auto schemeId = state.value("scheme", "dynamic").toString();
    bool useWallpaper = state["dynamic"].toBool() && schemeId == "dynamic";
    if (!useWallpaper) {
        for (const auto &p : kSchemes) {
            if (schemeId == QLatin1String(p.id)) {
                hue = p.hue;
                primaryChroma = p.chroma;
                break;
            }
        }
    }
    if (useWallpaper && !lastWallpaper.isEmpty()) {
        QImageReader reader(lastWallpaper);
        reader.setScaledSize({96, 96});
        auto image = reader.read();
        if (!image.isNull()) {
            image = image.scaled(96, 96, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            std::array<double, 72> votes{};
            double lumSum = 0.0;
            for (int y = 0; y < 96; ++y) {
                for (int x = 0; x < 96; ++x) {
                    const auto p = image.pixelColor(x, y);
                    const double r = p.redF(), g = p.greenF(), b = p.blueF();
                    lumSum += std::sqrt(0.299 * r * r + 0.587 * g * g + 0.114 * b * b);
                    if (p.hslSaturation() < 28 || p.lightness() < 20 || p.lightness() > 235) continue;
                    const int bin = qBound(0, p.hslHue() / 5, 71);
                    const double weight = std::pow(p.hslSaturationF(), 1.35) * (1.0 - std::abs(p.lightnessF() - 0.52));
                    votes[bin] += weight;
                }
            }
            wallLum = lumSum / (96.0 * 96.0);
            auto best = std::max_element(votes.begin(), votes.end());
            if (*best > 0) {
                const int bestHue = int(best - votes.begin()) * 5 + 2;
                const Hct hct(QColor::fromHsl(bestHue, 185, 138).rgb());
                hue = hct.get_hue();
                primaryChroma = qBound(36.0, hct.get_chroma(), 58.0);
            }
        }
    }
    const bool light = state["light"].toBool();
    auto tone = [&](double offset, double chroma, int dark, int bright) {
        return QColor::fromRgb(Hct(std::fmod(hue + offset + 360.0, 360.0), chroma, light ? bright : dark).ToInt()).name();
    };
    state["wallLum"] = std::round(wallLum * 100.0) / 100.0;
    state["bg"] = tone(0, 8, 7, 98);
    state["surfaceLow"] = tone(0, 9, 10, 95);
    state["card"] = tone(0, 11, 13, 92);
    state["surfaceHigh"] = tone(0, 13, 17, 88);
    state["hover"] = tone(0, 16, 22, 84);
    state["primary"] = tone(0, primaryChroma, 81, 38);
    state["onPrimary"] = tone(0, primaryChroma, 20, 98);
    state["primaryContainer"] = tone(0, primaryChroma * 0.72, 28, 90);
    state["onPrimaryContainer"] = tone(0, primaryChroma * 0.65, 90, 15);
    state["secondary"] = tone(-65, 31, 82, 35);
    state["secondaryContainer"] = tone(-65, 24, 28, 88);
    state["tertiary"] = tone(60, 35, 81, 38);
    state["tertiaryContainer"] = tone(60, 26, 28, 88);
    state["outline"] = tone(0, 10, 58, 48);
    state["outlineVariant"] = tone(0, 10, 28, 78);
    state["text"] = tone(0, 5, 92, 12);
    state["dim"] = tone(0, 10, 72, 41);
    state["danger"] = light ? "#af2420" : "#ffb4ab";

    if (schemeId == "custom" && !customColors.isEmpty()) {
        for (auto it = customColors.cbegin(); it != customColors.cend(); ++it) {
            if (QColor::isValidColorName(it.value().toString()))
                state[it.key()] = it.value().toString();
        }
    }
    emit changed();
}

QVariantList Services::schemes() const {
    QVariantList out;
    for (const auto &p : kSchemes)
        out << QVariantMap{{"id", QString::fromLatin1(p.id)}, {"name", QString::fromUtf8(p.name)},
                           {"swatch", QString::fromLatin1(p.swatch)}};
    return out;
}

void Services::setScheme(QString id) {
    bool valid = (id == "custom");
    for (const auto &p : kSchemes) if (id == QLatin1String(p.id)) valid = true;
    if (!valid) return;
    state["scheme"] = id;
    if (!demo) prefs.setValue("scheme", id);
    if (id == "dynamic") {
        state["dynamic"] = true;
        if (!demo) prefs.setValue("dynamic", true);
    }
    palette();
}

bool Services::exportTheme(const QString &filePath) {
    if (filePath.isEmpty()) return false;
    QJsonObject colors;
    for (const auto key : {"bg","surfaceLow","card","surfaceHigh","hover","primary","onPrimary",
                           "primaryContainer","secondary","tertiary","outline","outlineVariant","text","dim","danger"})
        colors[key] = state.value(key).toString();
    QJsonObject root{
        {"name", "LunariaShell Theme"},
        {"version", "0.7.0"},
        {"scheme", state.value("scheme").toString()},
        {"light", state.value("light").toBool()},
        {"dynamic", state.value("dynamic").toBool()},
        {"backdrop", state.value("backdrop").toString()},
        {"barPosition", state.value("barPosition").toString()},
        {"frame", state.value("frame").toBool()},
        {"colors", colors}
    };
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

bool Services::importTheme(const QString &filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return false;
    const auto root = doc.object();
    if (root.contains("light")) option("light", root["light"].toBool());
    if (root.contains("dynamic")) option("dynamic", root["dynamic"].toBool());
    if (root.contains("backdrop")) option("backdrop", root["backdrop"].toString());
    if (root.contains("barPosition")) option("barPosition", root["barPosition"].toString());
    if (root.contains("frame")) option("frame", root["frame"].toBool());
    if (root.contains("colors") && root["colors"].isObject()) {
        QVariantMap map;
        const auto obj = root["colors"].toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (QColor::isValidColorName(it.value().toString()))
                map[it.key()] = it.value().toString();
        }
        if (!map.isEmpty()) {
            customColors = map;
            if (!demo) prefs.setValue("customColors", customColors);
            state["scheme"] = "custom";
            if (!demo) prefs.setValue("scheme", "custom");
            palette();
            return true;
        }
    }
    if (root.contains("scheme")) setScheme(root["scheme"].toString());
    return true;
}

void Services::exportThemeDialog() {
    if (demo) return;
    wchar_t path[4096] = L"lunaria-theme.json";
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.lpstrFile = path;
    dialog.nMaxFile = 4096;
    dialog.lpstrFilter = L"Тема LunariaShell (*.json)\0*.json\0";
    dialog.lpstrDefExt = L"json";
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&dialog)) {
        const bool ok = exportTheme(QString::fromWCharArray(path));
        emit notice(ok ? "Тема экспортирована" : "Не удалось сохранить тему");
    }
}

void Services::importThemeDialog() {
    if (demo) return;
    wchar_t path[4096]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.lpstrFile = path;
    dialog.nMaxFile = 4096;
    dialog.lpstrFilter = L"Тема LunariaShell (*.json)\0*.json\0";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog)) {
        const bool ok = importTheme(QString::fromWCharArray(path));
        emit notice(ok ? "Тема импортирована" : "Неверный файл темы");
    }
}

void Services::refreshWallpapers() {
    QVariantList next;
    QStringList dirs;
    if (!lastWallpaper.isEmpty()) {
        const auto d = QFileInfo(lastWallpaper).absolutePath();
        if (!d.isEmpty() && !d.contains("Microsoft/Windows/Themes", Qt::CaseInsensitive)) dirs << d;
    }
    for (const auto &pic : QStandardPaths::standardLocations(QStandardPaths::PicturesLocation))
        if (!pic.isEmpty() && !dirs.contains(pic)) dirs << pic;
    const QStringList filters{"*.jpg", "*.jpeg", "*.png", "*.webp", "*.bmp"};
    QSet<QString> seen;
    for (const auto &dirPath : dirs) {
        QDir dir(dirPath);
        if (!dir.exists()) continue;
        const auto entries = dir.entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Time);
        for (const auto &fi : entries) {
            const auto p = fi.absoluteFilePath();
            if (seen.contains(p)) continue;
            seen.insert(p);
            next << QVariantMap{{"name", fi.completeBaseName()}, {"path", QDir::toNativeSeparators(p)},
                                {"url", QUrl::fromLocalFile(p).toString()},
                                {"active", QFileInfo(lastWallpaper) == fi}};
            if (next.size() >= 24) break;
        }
        if (next.size() >= 24) break;
    }
    if (next != wallList) {
        wallList = next;
        emit wallpapersChanged();
    }
}

void Services::setWallpaper(QString path) {
    if (demo || path.isEmpty() || !QFileInfo::exists(path)) return;
    auto native = QDir::toNativeSeparators(path);
    bool ok = SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0,
                                    reinterpret_cast<void *>(const_cast<ushort *>(native.utf16())),
                                    SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    emit notice(ok ? "Обои обновлены" : "Windows не приняла файл обоев");
    update();
    refreshWallpapers();
}

void Services::option(QString key, QVariant value) {
    if (key=="pins") {
        state[key]=value.toStringList();
        if (!demo) prefs.setValue(key,state[key]);
        emit changed();
        return;
    }
    if (key == "barPosition") {
        const auto pos = value.toString();
        if (!QStringList{"left","right","top","bottom"}.contains(pos)) return;
        state[key] = pos;
        if (!demo) prefs.setValue(key, pos);
        emit changed();
        return;
    }
    if (key == "backdrop") {
        const auto mode = value.toString();
        if (!QStringList{"solid","acrylic","mica"}.contains(mode)) return;
        state[key] = mode;
        if (!demo) prefs.setValue(key, mode);
        emit changed();
        return;
    }
    if (key == "gameMode") {
        const bool on = value.toBool();
        state[key] = on;
        if (!demo) {
            poll.setInterval(on ? 4000 : 1400);
            if (on) { meter.stop(); fft.setActive(false); }
            else if (listeners > 0) { fft.setActive(true); meter.start(35); }
        }
        emit changed();
        return;
    }
    if (!QStringList{"traySort","frame","dock","dynamic","light","motion","osd","banners",
                     "desktopClock","city","autoGameMode","clipboardHistory","clipboardPersist"}.contains(key)) return;
    state[key] = value;
    if (!demo) prefs.setValue(key,value);
    if (key == "dynamic" || key == "light") palette();
    else emit changed();
}

void Services::chooseWallpaper() {
    if (demo) return;
    wchar_t path[4096]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.lpstrFile = path;
    dialog.nMaxFile = 4096;
    dialog.lpstrFilter = L"Изображения\0*.bmp;*.jpg;*.jpeg;*.png\0";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog)) {
        bool ok = SystemParametersInfoW(SPI_SETDESKWALLPAPER,0,path,SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        emit notice(ok ? "Обои обновлены" : "Windows не приняла файл обоев");
        update();
    }
}

void Services::chooseAvatar() {
    if (demo) return;
    wchar_t path[4096]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.lpstrFile = path;
    dialog.nMaxFile = 4096;
    dialog.lpstrFilter = L"Изображения\0*.png;*.jpg;*.jpeg;*.bmp;*.webp\0";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return;
    QImage src(QString::fromWCharArray(path));
    if (src.isNull()) { emit notice("Не удалось открыть изображение"); return; }
    QImage circle(176, 176, QImage::Format_ARGB32_Premultiplied);
    circle.fill(Qt::transparent);
    QPainter paint(&circle);
    paint.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, 176, 176));
    paint.setClipPath(clip);
    const int side = qMin(src.width(), src.height());
    paint.drawImage(circle.rect(), src, QRect((src.width() - side) / 2, (src.height() - side) / 2, side, side));
    paint.end();
    const auto dir = QFileInfo(prefs.fileName()).dir();
    QDir().mkpath(dir.absolutePath());
    const auto targetFile = dir.filePath("avatar.png");
    if (circle.save(targetFile, "PNG")) {
        state["avatar"] = QUrl::fromLocalFile(targetFile).toString() + "?" + QString::number(QDateTime::currentMSecsSinceEpoch());
        emit changed();
        emit notice("Аватар обновлён");
    }
}

void Services::workspaceStep(int delta) {
    if (delta == 0) return;
    const auto [count, actual] = demo ? QPair<int,int>{desktopCount(),currentDesktop()} : desktops();
    const auto next = relativeWorkspace(count, actual, workspaceTarget, queuedWorkspace, delta);
    if (next < 0) return;
    const int previous = queuedWorkspace >= 0 ? queuedWorkspace : workspaceTarget >= 0 ? workspaceTarget : actual;
    if (next != previous) workspace(next);
}

void Services::workspace(int index) {
    if (index < 0) return;
    if (demo) {
        if (index < desktopCount() && index != currentDesktop()) {
            state["current"] = index;
            emit changed();
        }
        return;
    }
    const auto [count, current] = desktops();
    // Coalesce rapid wheel/click events while one native switch is in flight.
    // No second SendInput may use an optimistic desktop number as its origin.
    if (workspaceTarget >= 0) {
        if (index <= count) queuedWorkspace = index == workspaceTarget ? -1 : index;
        return;
    }
    if (current < 0) { shortcut("tasks"); return; }
    if (index > count || index == current) return;
    const bool create = index == count;
    const auto seq = create ? QList<KeyStep>{} : planWorkspaceSwitch(current, index, count);
    if (!create && seq.isEmpty()) return;
    workspaceTarget = index;
    queuedWorkspace = -1;
    settleUntil = qint64(GetTickCount64()) + 2500;
    state["count"] = create ? count + 1 : count;
    state["current"] = index;
    emit changed();
    workspacePoll.start();
    if (create) {
        QTimer::singleShot(25, this, [] { chord('D', true); });
        return;
    }
    const bool animate=state["motion"].toBool() && !state["gameMode"].toBool();
    auto native=animate ? nativeWorkspaceSwitch(current,index,count) : std::function<bool()>{};
    if (native) {
        auto perform=[this,native,seq] {
            if (native()) return;
            // Do not play a custom overlay over a normal Windows transition.
            QTimer::singleShot(0,this,[this,seq] {
                workspaceTransition.cancel();
                sendSequence(seq);
            });
        };
        if (workspaceTransition.start(index-current,perform,[index]{return desktops().second==index;}))
            return;
    }
    // Unsupported/private interface unavailable: native Windows switch only.
    QTimer::singleShot(25,this,[seq]{sendSequence(seq);});
}

void Services::pollWorkspaceRequest() {
    if (workspaceTarget < 0) { workspacePoll.stop(); return; }
    if (workspaceTransition.active()) return;
    const auto [count, actual] = desktops();
    if (actual != workspaceTarget && qint64(GetTickCount64()) < settleUntil) return;
    const int next = queuedWorkspace;
    const bool confirmed = actual == workspaceTarget;
    workspaceTarget = queuedWorkspace = -1;
    settleUntil = 0;
    workspacePoll.stop();
    // Reconcile to actual Windows state BEFORE consuming a queued request.
    pollDesktops();
    if (confirmed && next >= 0 && next <= count && next != actual)
        workspace(next);
}

int Services::nativeWorkspaceSwitchTest() {
    const auto [count,original]=desktops();
    if (count<2 || original<0) return 56;
    const int target=original==0 ? 1 : original-1;
    auto pump=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); };
    auto travel=[&](int from,int to) {
        auto action=nativeWorkspaceSwitch(from,to,count);
        if (!action) { qWarning()<<"Workspace native interface unsupported"; return false; }
        if (!action()) return false;
        QElapsedTimer clock; clock.start();
        while (desktops().second!=to && clock.elapsed()<2000) pump(20);
        qInfo()<<"Workspace native actual"<<desktops().second<<"elapsed"<<clock.elapsed();
        return desktops().second==to;
    };
    const bool out=travel(original,target);
    pump(350);
    bool back=desktops().second==original;
    if (!back) back=travel(target,original);
    if (desktops().second!=original) {
        sendSequence(planWorkspaceSwitch(desktops().second,original,count));
        pump(1100);
    }
    const bool restored=desktops().second==original;
    qInfo()<<"Workspace native test restored"<<restored;
    return out && back && restored ? 0 : 57;
}

int Services::liveWorkspaceTest() {
    Services svc(false);
    const auto [count, original] = desktops();
    if (count < 2 || original < 0) return 52;
    const int target = original == 0 ? 1 : original - 1;
    // Test only the two existing workspaces. Never create or delete one.
    // Avoid preference writes: enabling motion here affects only the test process.
    svc.state["motion"] = true;
    svc.state["gameMode"] = false;
    auto pump=[](int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); };
    // A burst of opposing detents before the initial OS switch has even
    // happened: coalesce to exactly two transitions, no extra desktop.
    const int direction=target-original;
    const auto before=svc.completedWorkspaceTransitions();
    QElapsedTimer clock; clock.start();
    svc.workspaceStep(direction);
    svc.workspaceStep(-direction);
    svc.workspaceStep(direction);
    svc.workspaceStep(-direction);
    svc.workspaceStep(0);
    while (clock.elapsed()<6500) {
        pump(40);
        if (svc.workspaceTarget<0 && !svc.workspaceTransitionActive() &&
            desktops().second==original) break;
    }
    const int transitions=svc.completedWorkspaceTransitions()-before;
    const bool ok=svc.workspaceTarget<0 && transitions==2 &&
                  desktops().second==original && desktops().first==count;
    qInfo() << "Workspace rapid wheel roundtrip" << "completed" << transitions
            << "current" << desktops().second << "elapsed" << clock.elapsed() << "ok" << ok;
    // Always restore original even if the native OS switch failed.
    svc.workspaceTransition.cancel();
    svc.workspacePoll.stop();
    svc.workspaceTarget=svc.queuedWorkspace=-1;
    if (desktops().second!=original) {
        sendSequence(planWorkspaceSwitch(desktops().second, original, count));
        pump(1100);
    }
    const bool restored=desktops().second==original;
    qInfo() << "Workspace roundtrip restored" << restored;
    return ok && restored ? 0 : 53;
}

bool Services::test() {
    {
        MediaTimeline timeline;
        QVariantMap sample{{"sessionId","test"},{"title","A"},{"position",10.0},
                           {"duration",120.0},{"playing",true},{"timelineStamp",100000}};
        auto same=[](double a,double b){return std::abs(a-b)<0.001;};
        timeline.sync({},sample,0,100000);
        // No new position data for twenty seconds; repeated reads must not rewind.
        for(int i=1;i<=20;++i) {
            timeline.sync(sample,sample,i*1000,100000+i*1000);
            if(!same(timeline.position(i*1000),10+i)) return false;
        }
        auto paused=sample; paused["playing"]=false;
        timeline.sync(sample,paused,20000,120000);
        if(!same(timeline.position(25000),30)) return false;
        timeline.sync(paused,sample,25000,125000);
        if(!same(timeline.position(26000),31)) return false;
        auto seek=sample; seek["position"]=5.0; seek["timelineStamp"]=126000;
        timeline.sync(sample,seek,26000,126000);
        if(!same(timeline.position(27000),6)) return false;
        auto faster=seek; faster["playbackRate"]=2.;
        timeline.sync(seek,faster,27000,127000);
        if(!same(timeline.position(28000),8)) return false;
        auto next=faster; next["title"]="B";
        timeline.sync(faster,next,28000,128000);
        if(!same(timeline.position(28000),0) || !same(timeline.position(29000),2)) return false;
        if(!same(timeline.position(200000),120)) return false;
        timeline.sync(next,{},200000,300000);
        if(!same(timeline.position(200000),0)) return false;
        qInfo()<<"Media timeline regression: stale snapshots, pause/resume, seek, speed, track change and end passed";
    }

    if (relativeWorkspace(3,1,-1,-1,0) != -1 ||
        relativeWorkspace(3,0,-1,-1,-1) != 0 ||
        relativeWorkspace(3,2,-1,-1,1) != 2 ||
        relativeWorkspace(3,0,1,-1,1) != 2 ||
        relativeWorkspace(3,0,1,2,-1) != 1 ||
        relativeWorkspace(3,-1,-1,-1,1) != -1) return false;
    const auto fwd = planWorkspaceSwitch(0, 3, 5);
    if (fwd.size() != 10 || fwd[0].vk != VK_LWIN || fwd[1].vk != VK_CONTROL ||
        fwd[2].vk != VK_RIGHT || fwd[7].vk != VK_RIGHT || !fwd[8].up || !fwd[9].up) return false;
    const auto back = planWorkspaceSwitch(4, 2, 5);
    if (back.size() != 8 || back[2].vk != VK_LEFT || back[5].vk != VK_LEFT) return false;
    if (!planWorkspaceSwitch(2, 2, 5).isEmpty() || !planWorkspaceSwitch(0, 1, 1).isEmpty()) return false;
    // Verify theme JSON export/import roundtrip in temp path
    Services svc(true);
    const auto tmp = QDir::temp().filePath("lunaria_theme_test.json");
    if (!svc.exportTheme(tmp) || !svc.importTheme(tmp)) return false;
    QFile::remove(tmp);
    return true;
}

void Services::shortcut(QString name) {
    if (demo) return;
    QTimer::singleShot(70, this, [name] {
        if (name == "tasks") chord(VK_TAB);
        if (name == "notifications") chord('N');
        if (name == "quick") chord('A');
        if (name == "explorer") chord('E');
        if (name == "tray") chord('B');
        if (name == "snip") chord('S', false, true, false);
        if (name == "record") chord('R', false, false, true);
        if (name == "layout") chord(VK_SPACE);
    });
}

void Services::play(QString command) {
    if (demo) return;
    if (mediaBusy) {
        if (!command.isEmpty()) QTimer::singleShot(150,this,[this,command]{ play(command); });
        else mediaPending=true;
        return;
    }
    mediaBusy=true;
    track.setFuture(QtConcurrent::run(readTrack,command,media,activePlayerId,mediaMonitor));
}

void Services::seekMedia(double seconds) {
    if (demo) {
        auto next=media;
        next["position"] = qBound(0, qRound(seconds), qMax(1, media.value("duration").toInt()));
        syncMediaTimeline(next);
        media=next;
        emit mediaChanged();
        emit mediaPositionChanged();
        return;
    }
    play("seek:" + QString::number(qMax(0.0, seconds), 'f', 1));
}

void Services::selectPlayer(QString id) {
    if (demo) {
        media["sessionId"] = id;
        for (const auto &p : media.value("players").toList()) {
            const auto m = p.toMap();
            if (m["id"].toString() == id) media["playerLabel"] = m["label"];
        }
        emit mediaChanged();
        return;
    }
    activePlayerId = id;
    play({});
}

void Services::listen(bool enabled) {
    listeners=qMax(0,listeners+(enabled ? 1 : -1));
    if (listeners && !demo && !state["gameMode"].toBool()) {
        fft.setActive(true);
        meter.start(35);
    } else {
        meter.stop();
        fft.setActive(false);
    }
}

bool Services::loadLocalLyrics(const QString &title, const QString &artist) {
    const auto musicDir = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (musicDir.isEmpty()) return false;
    const QDir lrcDir(musicDir + "/lyrics");
    if (!lrcDir.exists()) return false;
    QStringList candidates;
    if (!artist.isEmpty()) candidates << (artist + " - " + title + ".lrc") << (title + " - " + artist + ".lrc");
    candidates << (title + ".lrc");
    for (const auto &name : candidates) {
        QFile f(lrcDir.filePath(name));
        if (!f.exists() || !f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        bool synced = false;
        const auto lines = parseLrcText(QString::fromUtf8(f.readAll()), synced);
        if (!lines.isEmpty()) {
            lyrics["lines"] = lines;
            lyrics["synced"] = synced;
            lyrics["source"] = "Локальный .lrc";
            lyrics["status"] = "";
            emit lyricsChanged();
            return true;
        }
    }
    return false;
}

void Services::requestLyrics() {
    const auto title = media.value("title").toString().trimmed();
    const auto artist = media.value("artist").toString().trimmed();
    if (demo) {
        lyrics["synced"] = true;
        lyrics["source"] = "LRCLIB";
        lyrics["status"] = "";
        lyrics["lines"] = QVariantList{
            QVariantMap{{"time", 0.0}, {"text", "Waiting in a car"}},
            QVariantMap{{"time", 45.0}, {"text", "Waiting for a ride in the dark"}},
            QVariantMap{{"time", 90.0}, {"text", "The night city grows"}},
            QVariantMap{{"time", 120.0}, {"text", "Look at the horizon glow"}}
        };
        emit lyricsChanged();
        return;
    }
    const auto key = title + "|" + artist;
    if (key == lastLyricsKey) return;
    lastLyricsKey = key;
    ++lyricsGen;
    lyrics.clear();
    if (title.isEmpty()) {
        emit lyricsChanged();
        return;
    }
    if (loadLocalLyrics(title, artist)) return;
    lyrics["status"] = "Поиск текста…";
    emit lyricsChanged();
    QUrl url("https://lrclib.net/api/get");
    QUrlQuery q;
    q.addQueryItem("track_name", title);
    if (!artist.isEmpty()) q.addQueryItem("artist_name", artist);
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setTransferTimeout(8000);
    req.setRawHeader("User-Agent", "LunariaShell/0.7 (Windows)");
    const int token = lyricsGen;
    auto reply = network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, token] {
        reply->deleteLater();
        if (token != lyricsGen) return;
        const auto data = QJsonDocument::fromJson(reply->readAll()).toVariant().toMap();
        bool synced = false;
        const auto syncedStr = data["syncedLyrics"].toString();
        const auto lines = !syncedStr.isEmpty()
            ? parseLrcText(syncedStr, synced)
            : parseLrcText(data["plainLyrics"].toString(), synced);
        lyrics["synced"] = synced;
        lyrics["lines"] = lines;
        lyrics["source"] = lines.isEmpty() ? "" : "LRCLIB";
        lyrics["status"] = lines.isEmpty() ? "Текст не найден" : "";
        emit lyricsChanged();
    });
}

void Services::session(QString command) {
    if (demo) return;
    const QMap<QString,QString> flags{{"logout","/l"},{"shutdown","/s"},{"restart","/r"},{"hibernate","/h"}};
    if (!flags.contains(command)) return;
    QStringList args{flags[command]};
    if (command == "shutdown" || command == "restart") args << "/t" << "0";
    wchar_t folder[MAX_PATH]{};
    GetSystemDirectoryW(folder,MAX_PATH);
    if (!QProcess::startDetached(QString::fromWCharArray(folder)+"/shutdown.exe",args))
        emit notice("Невозможно выполнить команду");
}

void Services::forecast(QString city) {
    if (demo) return;
    city = city.simplified().left(80);
    option("city",city);
    ++generation;
    weather.clear();
    if (!city.isEmpty()) {
        weather["status"] = "Обновление…";
        QUrl url("https://geocoding-api.open-meteo.com/v1/search");
        QUrlQuery query;
        query.addQueryItem("name",city);
        query.addQueryItem("count","1");
        query.addQueryItem("language","ru");
        url.setQuery(query);
        request(url,true,generation);
    }
    emit weatherChanged();
}

void Services::request(QUrl url, bool geocode, int token) {
    QNetworkRequest req(url);
    req.setTransferTimeout(12000);
    auto reply = network.get(req);
    connect(reply,&QNetworkReply::finished,this,[this,reply,geocode,token] {
        reply->deleteLater();
        if (token != generation) return;
        auto data = QJsonDocument::fromJson(reply->readAll()).toVariant().toMap();
        if (reply->error() || data.isEmpty()) weather["status"] = "Ошибка сети. Попробуйте позже";
        else if (geocode) {
            auto place = data["results"].toList().value(0).toMap();
            if (place.isEmpty()) weather["status"] = "Город не найден";
            else {
                weather["name"] = place["name"].toString()+", "+place["country"].toString();
                QUrl next("https://api.open-meteo.com/v1/forecast");
                QUrlQuery query;
                for (auto k : {"latitude","longitude"}) query.addQueryItem(k,place[k].toString());
                query.addQueryItem("current","temperature_2m,apparent_temperature,wind_speed_10m,relative_humidity_2m,weather_code");
                query.addQueryItem("daily","weather_code,temperature_2m_max,temperature_2m_min,sunrise,sunset");
                query.addQueryItem("timezone","auto");
                query.addQueryItem("forecast_days","7");
                next.setQuery(query);
                request(next,false,token);
                return;
            }
        } else {
            auto current = data["current"].toMap();
            if (current.isEmpty()) weather["status"] = "Нет данных";
            else {
                weather.insert(current);
                const auto daily = data["daily"].toMap();
                const auto times = daily["time"].toList();
                const auto codes = daily["weather_code"].toList();
                const auto mins = daily["temperature_2m_min"].toList();
                const auto maxs = daily["temperature_2m_max"].toList();
                const auto sunrises = daily["sunrise"].toList();
                const auto sunsets = daily["sunset"].toList();
                if (!sunrises.isEmpty()) weather["sunrise"] = sunrises.first().toString().section('T', 1, 1).left(5);
                if (!sunsets.isEmpty()) weather["sunset"] = sunsets.first().toString().section('T', 1, 1).left(5);
                QVariantList forecast;
                const int n = qMin(7, qMin(times.size(), qMin(codes.size(), qMin(mins.size(), maxs.size()))));
                for (int i = 0; i < n; ++i)
                    forecast << QVariantMap{{"date", times[i].toString()}, {"code", codes[i].toInt()},
                                            {"min", qRound(mins[i].toDouble())}, {"max", qRound(maxs[i].toDouble())}};
                weather["forecast"] = forecast;
                weather["status"] = "";
            }
        }
        emit weatherChanged();
    });
}
