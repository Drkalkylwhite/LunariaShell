#include "Services.h"
#include "cpp/cam/hct.h"
#include <QDateTime>
#include <QImageReader>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QtConcurrentRun>
#include <QProcess>
#include <QDir>
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>
#include <QRegularExpression>
#include <array>
#include <cmath>

QVariantMap readTrack(const QString &,const QVariantMap &,const QString &);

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
    // Always guarantee modifiers are released even on partial failure.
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
    // Read the two GUID blobs without QSettings' QVariant deserialization.
    // Check SessionInfo\<SessionId>\VirtualDesktops first (Windows 11), then fallback to Explorer\VirtualDesktops.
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
}

QImage Icons::requestImage(const QString &id, QSize *size, const QSize &) {
    auto hwnd = reinterpret_cast<HWND>(id.toULongLong());
    QImage image;
    if (id.startsWith("app/")) {
        const auto path = paths.value(id.mid(4).toInt());
        if (!path.isEmpty()) {
            const HRESULT com = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            SHFILEINFOW info{};
            if (SHGetFileInfoW(reinterpret_cast<LPCWSTR>(path.utf16()),0,&info,sizeof(info),
                               SHGFI_ICON | SHGFI_LARGEICON) && info.hIcon) {
                image = QImage::fromHICON(info.hIcon);
                DestroyIcon(info.hIcon);
            }
            if (SUCCEEDED(com)) CoUninitialize();
        }
    } else if (IsWindow(hwnd)) {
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
    if (image.isNull()) image = QImage(":/assets/logo.svg");
    if (size) *size = image.size();
    return image;
}

Services::Services(bool preview)
    : prefs(QSettings::IniFormat,QSettings::UserScope,"CaelestiaWin","Shell"), demo(preview) {
    for (const auto key : {"frame","dock","dynamic","motion","osd","banners","desktopClock"})
        state[key] = preview || prefs.value(key,true).toBool();
    state["pins"]=preview ? QStringList{} : prefs.value("pins").toStringList();
    state["traySort"]=preview ? false : prefs.value("traySort",false).toBool();
    specBands.reserve(Spectrum::kBands);
    for (int i = 0; i < Spectrum::kBands; ++i)
        specBands << (preview ? (0.18 + 0.35 * std::abs(std::sin(i * 0.42))) : 0.0);
    state["user"] = preview ? QStringLiteral("Caelestia") : qEnvironmentVariable("USERNAME","Windows");
    state["light"] = !preview && prefs.value("light",false).toBool();
    state["scheme"] = preview ? QStringLiteral("dynamic") : prefs.value("scheme","dynamic").toString();
    state["city"] = preview ? QStringLiteral("Кавасаки") : prefs.value("city","").toString();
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
    }
    connect(&track,&QFutureWatcher<QVariantMap>::finished,this,[this] {
        auto latest = track.result();
        if (latest != media) {
            const auto newTitle = latest.value("title").toString();
            if (mediaInitialized && !newTitle.isEmpty() && newTitle != media.value("title").toString())
                emit notice("Музыка · " + newTitle);
            media = latest;
            emit mediaChanged();
        }
        mediaInitialized = true;
    });
    connect(&meter,&QTimer::timeout,this,[this] {
        specBands = fft.bands();
        emit spectrumChanged();
        peak = soundLevel();
        emit peakChanged();
    });
    connect(&poll,&QTimer::timeout,this,&Services::update);
    connect(&desktopPoll,&QTimer::timeout,this,&Services::pollDesktops);
    connect(&forecastTimer,&QTimer::timeout,this,[this]{ forecast(state["city"].toString()); });
    update();
    if (!demo) {
        poll.start(1400);
        desktopPoll.start(260);
        forecastTimer.start(1800000);
        if (!state["city"].toString().isEmpty()) forecast(state["city"].toString());
    }
}

void Services::pollDesktops() {
    if (!demo && qint64(GetTickCount64()) < settleUntil) return;
    const auto [count,current] = demo ? QPair<int,int>{3,1} : desktops();
    if (state["count"] != count || state["current"] != current) {
        state["count"] = count;
        state["current"] = current;
        emit changed();
    }
}

void Services::update() {
    pollDesktops();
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
    if (!demo && !track.isRunning()) play({});
}

void Services::palette() {
    using material_color_utilities::Hct;
    double hue = 274;
    double primaryChroma = 48;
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
        reader.setScaledSize({72,72});
        auto image = reader.read();
        if (!image.isNull()) {
            image = image.scaled(72,72);
            std::array<double,36> votes{};
            for (int y=0;y<72;y++) for (int x=0;x<72;x++) {
                auto p = image.pixelColor(x,y);
                if (p.hslSaturation() < 30 || p.lightness() < 18 || p.lightness() > 235) continue;
                votes[p.hslHue()/10] += p.hslSaturationF() * (1-std::abs(p.lightnessF()-.5));
            }
            auto best = std::max_element(votes.begin(),votes.end());
            if (*best > 0) hue = Hct(QColor::fromHsl(int(best-votes.begin())*10+5,175,135).rgb()).get_hue();
        }
    }
    const bool light = state["light"].toBool();
    auto tone = [&](double offset,double chroma,int dark,int bright) {
        return QColor::fromRgb(Hct(std::fmod(hue+offset+360,360.),chroma,light ? bright : dark).ToInt()).name();
    };
    state["bg"] = tone(0,9,7,97);
    state["card"] = tone(0,11,13,92);
    state["hover"] = tone(0,16,22,84);
    state["primary"] = tone(0,primaryChroma,81,37);
    state["secondary"] = tone(-65,31,83,34);
    state["tertiary"] = tone(60,35,81,38);
    state["text"] = tone(0,5,92,12);
    state["dim"] = tone(0,10,72,41);
    state["danger"] = light ? "#af2420" : "#ffb4ab";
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
    bool valid = false;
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
    if (!QStringList{"traySort","frame","dock","dynamic","light","motion","osd","banners","desktopClock","city"}.contains(key)) return;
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

void Services::workspace(int index) {
    if (demo) return;
    auto [count, regCurrent] = desktops();
    const bool settling = qint64(GetTickCount64()) < settleUntil;
    const int effectiveCurrent = settling ? state.value("current", regCurrent).toInt() : regCurrent;
    const int effectiveCount = settling ? qMax(count, state.value("count", count).toInt()) : count;
    if (index == effectiveCount) {
        state["count"] = effectiveCount + 1;
        state["current"] = effectiveCount;
        settleUntil = qint64(GetTickCount64()) + 1000;
        emit changed();
        QTimer::singleShot(25, this, [this] {
            chord('D', true);
            QTimer::singleShot(1050, this, &Services::pollDesktops);
        });
        return;
    }
    if (effectiveCurrent < 0) { shortcut("tasks"); return; }
    if (index < 0 || index >= effectiveCount || index == effectiveCurrent) return;
    const auto seq = planWorkspaceSwitch(effectiveCurrent, index, effectiveCount);
    if (seq.isEmpty()) return;
    // Animate the pill immediately and hold off registry reconciliation until Explorer flushes CurrentVirtualDesktop.
    state["count"] = effectiveCount;
    state["current"] = index;
    settleUntil = qint64(GetTickCount64()) + 950;
    emit changed();
    QTimer::singleShot(25, this, [this, seq] {
        sendSequence(seq);
        QTimer::singleShot(1000, this, &Services::pollDesktops);
    });
}

bool Services::test() {
    const auto fwd = planWorkspaceSwitch(0, 3, 5);
    if (fwd.size() != 10 || fwd[0].vk != VK_LWIN || fwd[1].vk != VK_CONTROL ||
        fwd[2].vk != VK_RIGHT || fwd[7].vk != VK_RIGHT || !fwd[8].up || !fwd[9].up) return false;
    const auto back = planWorkspaceSwitch(4, 2, 5);
    if (back.size() != 8 || back[2].vk != VK_LEFT || back[5].vk != VK_LEFT) return false;
    if (!planWorkspaceSwitch(2, 2, 5).isEmpty() || !planWorkspaceSwitch(0, 1, 1).isEmpty()) return false;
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
    if (track.isRunning()) {
        if (!command.isEmpty()) QTimer::singleShot(150,this,[this,command]{ play(command); });
        return;
    }
    track.setFuture(QtConcurrent::run(readTrack,command,media,activePlayerId));
}

void Services::selectPlayer(QString id) {
    if (demo) return;
    activePlayerId = id;
    play({});
}

void Services::listen(bool enabled) {
    listeners=qMax(0,listeners+(enabled ? 1 : -1));
    if (listeners && !demo) {
        fft.setActive(true);
        meter.start(35);
    } else {
        meter.stop();
        fft.setActive(false);
    }
}

void Services::requestLyrics() {
    const auto title = media.value("title").toString();
    const auto artist = media.value("artist").toString();
    if (demo) return;
    const auto key = title.trimmed() + "|" + artist.trimmed();
    if (key == lastLyricsKey) return;
    lastLyricsKey = key;
    ++lyricsGen;
    lyrics.clear();
    if (title.trimmed().isEmpty()) {
        emit lyricsChanged();
        return;
    }
    lyrics["status"] = "Поиск текста…";
    emit lyricsChanged();
    QUrl url("https://lrclib.net/api/get");
    QUrlQuery q;
    q.addQueryItem("track_name", title.trimmed());
    if (!artist.trimmed().isEmpty()) q.addQueryItem("artist_name", artist.trimmed());
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setTransferTimeout(8000);
    req.setRawHeader("User-Agent", "LunariaShell/0.5 (Windows)");
    const int token = lyricsGen;
    auto reply = network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, token] {
        reply->deleteLater();
        if (token != lyricsGen) return;
        const auto data = QJsonDocument::fromJson(reply->readAll()).toVariant().toMap();
        QVariantList lines;
        const auto synced = data["syncedLyrics"].toString();
        if (!synced.isEmpty()) {
            static const QRegularExpression rx(R"(\[(\d+):(\d+(?:\.\d+)?)\]\s*(.*))");
            for (const auto &rawLine : synced.split('\n')) {
                auto m = rx.match(rawLine);
                if (!m.hasMatch()) continue;
                const double sec = m.captured(1).toInt() * 60.0 + m.captured(2).toDouble();
                const auto text = m.captured(3).trimmed();
                if (!text.isEmpty()) lines << QVariantMap{{"time", sec}, {"text", text}};
            }
            lyrics["synced"] = true;
        } else {
            const auto plain = data["plainLyrics"].toString();
            for (const auto &rawLine : plain.split('\n')) {
                const auto text = rawLine.trimmed();
                if (!text.isEmpty()) lines << QVariantMap{{"time", -1.0}, {"text", text}};
            }
            lyrics["synced"] = false;
        }
        lyrics["lines"] = lines;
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
