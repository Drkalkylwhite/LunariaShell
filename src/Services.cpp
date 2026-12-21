#include "Services.h"
#include "cpp/cam/hct.h"
#include <QDateTime>
#include <QImageReader>
#include <QJsonDocument>
#include <QNetworkReply>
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
#include <array>

QVariantMap readTrack(const QString &,const QVariantMap &);

namespace {
void chord(WORD key, bool ctrl = false) {
    INPUT keys[6]{};
    int count = 0;
    auto add = [&](WORD k, DWORD flags = 0) {
        auto &input = keys[count++];
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = k;
        input.ki.dwFlags = flags | ((k == VK_LEFT || k == VK_RIGHT || k == VK_LWIN) ? KEYEVENTF_EXTENDEDKEY : 0);
    };
    add(VK_LWIN);
    if (ctrl) add(VK_CONTROL);
    add(key); add(key, KEYEVENTF_KEYUP);
    if (ctrl) add(VK_CONTROL, KEYEVENTF_KEYUP);
    add(VK_LWIN, KEYEVENTF_KEYUP);
    SendInput(count, keys, sizeof(INPUT));
}

QPair<int,int> desktops() {
    // Read the two GUID blobs without QSettings' QVariant deserialization.
    auto binary = [](const wchar_t *name) {
        constexpr auto key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops";
        DWORD size = 0;
        if (RegGetValueW(HKEY_CURRENT_USER,key,name,RRF_RT_REG_BINARY,nullptr,nullptr,&size) != ERROR_SUCCESS
            || size == 0 || size > 65536) return QByteArray{};
        QByteArray bytes(size, Qt::Uninitialized);
        if (RegGetValueW(HKEY_CURRENT_USER,key,name,RRF_RT_REG_BINARY,nullptr,bytes.data(),&size) != ERROR_SUCCESS)
            return QByteArray{};
        bytes.resize(size);
        return bytes;
    };
    auto ids = binary(L"VirtualDesktopIDs");
    auto active = binary(L"CurrentVirtualDesktop");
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
    for (const auto key : {"frame","dock","dynamic","motion","osd","banners"})
        state[key] = preview || prefs.value(key,true).toBool();
    state["user"] = preview ? QStringLiteral("Caelestia") : qEnvironmentVariable("USERNAME","Windows");
    state["light"] = !preview && prefs.value("light",false).toBool();
    state["city"] = preview ? QString() : prefs.value("city","").toString();
    connect(&track,&QFutureWatcher<QVariantMap>::finished,this,[this] {
        auto latest = track.result();
        if (latest != media) {
            if (!latest.value("title").toString().isEmpty() && latest.value("title") != media.value("title"))
                emit notice("Музыка · " + latest.value("title").toString());
            media = latest;
            emit mediaChanged();
        }
    });
    connect(&meter,&QTimer::timeout,this,[this] {
        peak = soundLevel();
        emit peakChanged();
    });
    connect(&poll,&QTimer::timeout,this,&Services::update);
    connect(&forecastTimer,&QTimer::timeout,this,[this]{ forecast(state["city"].toString()); });
    update();
    if (!demo) {
        poll.start(1400);
        forecastTimer.start(1800000);
        if (!state["city"].toString().isEmpty()) forecast(state["city"].toString());
    }
}

void Services::update() {
    const auto [count,current] = demo ? QPair<int,int>{3,1} : desktops();
    if (state["count"] != count || state["current"] != current) {
        state["count"] = count;
        state["current"] = current;
        emit changed();
    }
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
        palette();
    }
    if (!demo && !track.isRunning()) play({});
}

void Services::palette() {
    using material_color_utilities::Hct;
    double hue = 274;
    if (state["dynamic"].toBool() && !lastWallpaper.isEmpty()) {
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
    state["primary"] = tone(0,48,81,37);
    state["secondary"] = tone(-65,31,83,34);
    state["tertiary"] = tone(60,35,81,38);
    state["text"] = tone(0,5,92,12);
    state["dim"] = tone(0,10,72,41);
    state["danger"] = light ? "#af2420" : "#ffb4ab";
    emit changed();
}

void Services::option(QString key, QVariant value) {
    if (demo || !QStringList{"frame","dock","dynamic","light","motion","osd","banners","city"}.contains(key)) return;
    state[key] = value;
    prefs.setValue(key,value);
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

void Services::workspace(int index) {
    if (demo || target >= 0) return;
    auto [count,current] = desktops();
    if (index == count) { chord('D',true); return; }
    if (current < 0) { shortcut("tasks"); return; }
    if (index < 0 || index >= count || index == current) return;
    target = index;
    attempts = 0;
    switchStep();
}

void Services::switchStep() {
    auto [count,current] = desktops();
    if (target >= count || current == target || current < 0 || ++attempts > count+1) {
        target = -1;
        update();
        return;
    }
    chord(current < target ? VK_RIGHT : VK_LEFT,true);
    QTimer::singleShot(520,this,&Services::switchStep);
}

void Services::shortcut(QString name) {
    if (demo) return;
    if (name == "tasks") chord(VK_TAB);
    if (name == "notifications") chord('N');
    if (name == "quick") chord('A');
    if (name == "explorer") chord('E');
    if (name == "tray") chord('B');
}

void Services::play(QString command) {
    if (demo) return;
    if (track.isRunning()) {
        if (!command.isEmpty()) QTimer::singleShot(150,this,[this,command]{ play(command); });
        return;
    }
    track.setFuture(QtConcurrent::run(readTrack,command,media));
}

void Services::listen(bool enabled) {
    if (enabled && !demo) meter.start(50);
    else meter.stop();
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
                next.setQuery(query);
                request(next,false,token);
                return;
            }
        } else {
            auto current = data["current"].toMap();
            if (current.isEmpty()) weather["status"] = "Нет данных";
            else {
                weather.insert(current);
                weather["status"] = "";
            }
        }
        emit weatherChanged();
    });
}
