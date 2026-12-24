#include "Desktop.h"
#include "Capture.h"
#include "Spectrum.h"
#include "WinKeys.h"
#include <QClipboard>
#include <QCursor>
#include <QScreen>
#include <QKeySequence>
#include <QDir>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSettings>
#include <QWindow>
#include <QImage>
#include <QDirIterator>
#include <QNetworkInterface>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QDesktopServices>
#include <dwmapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <QtConcurrentRun>

using Microsoft::WRL::ComPtr;
namespace {
constexpr UINT callback = WM_APP + 93;
ComPtr<IAudioEndpointVolume> speaker(EDataFlow flow = eRender) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> endpoint;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   IID_PPV_ARGS(&enumerator))) &&
        SUCCEEDED(enumerator->GetDefaultAudioEndpoint(flow, eMultimedia, &device)))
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

QString readCpuBrand() {
    wchar_t buf[256]{};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE,
                     L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                     L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS) {
        auto s = QString::fromWCharArray(buf).simplified();
        s.remove(QStringLiteral("(R)")).remove(QStringLiteral("(TM)")).remove(QStringLiteral(" Processor")).remove(QStringLiteral(" CPU"));
        return s.simplified();
    }
    return QStringLiteral("Процессор Windows");
}

QList<GUID> readDesktopGuids() {
    QList<GUID> out;
    DWORD size = 0;
    const wchar_t *subkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops";
    if (RegGetValueW(HKEY_CURRENT_USER, subkey, L"VirtualDesktopIDs", RRF_RT_REG_BINARY, nullptr, nullptr, &size) != ERROR_SUCCESS
        || size < 16 || size > 65536) return out;
    QByteArray bytes(int(size), Qt::Uninitialized);
    if (RegGetValueW(HKEY_CURRENT_USER, subkey, L"VirtualDesktopIDs", RRF_RT_REG_BINARY, nullptr, bytes.data(), &size) != ERROR_SUCCESS)
        return out;
    const int n = int(size / 16);
    for (int i = 0; i < n; ++i) {
        GUID g{};
        memcpy(&g, bytes.constData() + i * 16, 16);
        out << g;
    }
    return out;
}

// Safe recursive-descent arithmetic evaluator with math functions for Launcher calculator.
struct CalcParser {
    const QString &s;
    int pos = 0;
    bool ok = true;

    void skip() { while (pos < s.size() && s[pos].isSpace()) ++pos; }
    bool match(QChar c) { skip(); if (pos < s.size() && s[pos] == c) { ++pos; return true; } return false; }

    double expr() {
        double v = term();
        while (ok) {
            if (match('+')) v += term();
            else if (match('-')) v -= term();
            else break;
        }
        return v;
    }

    double term() {
        double v = power();
        while (ok) {
            if (match('*')) v *= power();
            else if (match('/')) {
                double d = power();
                if (std::abs(d) < 1e-15) { ok = false; return 0; }
                v /= d;
            } else if (match('%')) {
                double d = power();
                if (std::abs(d) < 1e-15) { ok = false; return 0; }
                v = std::fmod(v, d);
            } else break;
        }
        return v;
    }

    double power() {
        double base = unary();
        if (ok && match('^')) return std::pow(base, power());
        return base;
    }

    double unary() {
        if (match('+')) return unary();
        if (match('-')) return -unary();
        return primary();
    }

    double primary() {
        skip();
        if (match('(')) {
            double v = expr();
            if (!match(')')) ok = false;
            return v;
        }
        if (pos + 2 < s.size() && s[pos] == '0' && (s[pos + 1] == 'x' || s[pos + 1] == 'X')) {
            int start = pos + 2;
            pos = start;
            while (pos < s.size() && ((s[pos] >= '0' && s[pos] <= '9') ||
                   (s[pos] >= 'a' && s[pos] <= 'f') || (s[pos] >= 'A' && s[pos] <= 'F'))) ++pos;
            bool parsed = false;
            quint64 hv = s.mid(start, pos - start).toULongLong(&parsed, 16);
            if (!parsed) { ok = false; return 0; }
            return double(hv);
        }
        if (pos < s.size() && s[pos].isLetter()) {
            int start = pos;
            while (pos < s.size() && s[pos].isLetter()) ++pos;
            const auto name = s.mid(start, pos - start).toLower();
            if (name == "pi") return 3.14159265358979323846;
            if (name == "e") return 2.71828182845904523536;
            if (match('(')) {
                double arg = expr();
                if (!match(')')) { ok = false; return 0; }
                if (name == "sqrt") { if (arg < 0) { ok = false; return 0; } return std::sqrt(arg); }
                if (name == "sin") return std::sin(arg);
                if (name == "cos") return std::cos(arg);
                if (name == "tan") return std::tan(arg);
                if (name == "abs") return std::abs(arg);
                if (name == "round") return std::round(arg);
                if (name == "log" || name == "ln") { if (arg <= 0) { ok = false; return 0; } return std::log(arg); }
                if (name == "log10") { if (arg <= 0) { ok = false; return 0; } return std::log10(arg); }
            }
            ok = false;
            return 0;
        }
        int start = pos;
        bool dot = false;
        while (pos < s.size() && (s[pos].isDigit() || (!dot && (s[pos] == '.' || s[pos] == ',')))) {
            if (s[pos] == '.' || s[pos] == ',') dot = true;
            ++pos;
        }
        if (pos == start) { ok = false; return 0; }
        bool parsed = false;
        auto token = s.mid(start, pos - start);
        token.replace(',', '.');
        double v = token.toDouble(&parsed);
        if (!parsed) ok = false;
        return v;
    }
};

std::optional<QString> evaluateCalc(const QString &raw) {
    QString q = raw.trimmed();
    if (q.isEmpty()) return std::nullopt;
    const bool explicitCalc = q.startsWith('=');
    if (explicitCalc) q = q.mid(1).trimmed();
    if (q.isEmpty()) return std::nullopt;
    if (!explicitCalc) {
        bool hasDigit = false, hasOp = false;
        for (QChar ch : q) {
            if (ch.isDigit()) hasDigit = true;
            else if (QStringLiteral("+-*/%^").contains(ch)) hasOp = true;
            else if (!ch.isSpace() && ch != '(' && ch != ')' && ch != '.' && ch != ',') return std::nullopt;
        }
        if (!hasDigit || !hasOp) return std::nullopt;
    }
    CalcParser p{q};
    double val = p.expr();
    p.skip();
    if (!p.ok || p.pos != q.size() || !std::isfinite(val)) return std::nullopt;
    if (std::abs(val) < 1e-12) val = 0;
    const double rounded = std::round(val);
    if (std::abs(val - rounded) < 1e-9 && std::abs(rounded) < 1e15)
        return QString::number(static_cast<qint64>(rounded));
    return QString::number(val, 'g', 10);
}

int rankApp(const QString &name, const QString &query) {
    if (query.isEmpty()) return 0;
    const auto lower = name.toLower();
    if (lower == query) return 0;
    if (lower.startsWith(query)) return 1;
    const int idx = lower.indexOf(query);
    if (idx > 0 && !lower[idx - 1].isLetterOrNumber()) return 2;
    if (idx >= 0) return 3;
    int qi = 0;
    for (int i = 0; i < lower.size() && qi < query.size(); ++i)
        if (lower[i] == query[qi]) ++qi;
    return qi == query.size() ? 4 : -1;
}

struct EmojiEntry { const char *glyph; const char *name; const char *tags; };
constexpr EmojiEntry kEmojis[] = {
    {"😀","Улыбка","smile happy grin радость улыбка"},
    {"😂","Смех до слёз","laugh joy lol смех ржач"},
    {"🥰","Влюблённость","love heart affection любовь мило"},
    {"😎","Крутой","cool sunglasses круто очки"},
    {"🤔","Задумчивый","think hmm думаю вопрос"},
    {"😴","Сонный","sleep tired сон спать"},
    {"😭","Плач","cry sad грусть слёзы"},
    {"😡","Злость","angry mad злость гнев"},
    {"🤯","Взрыв мозга","mindblown shock шок мозг"},
    {"🥳","Праздник","party celebrate праздник ура"},
    {"👍","Класс","thumbs up ok лайк да хорошо"},
    {"👎","Дизлайк","thumbs down no нет плохо"},
    {"👏","Аплодисменты","clap bravo хлопки браво"},
    {"🙏","Спасибо","pray thanks please спасибо пожалуйста"},
    {"🤝","Рукопожатие","handshake deal сделка привет"},
    {"✌️","Победа","peace victory мир победа"},
    {"💪","Сила","muscle strong сила мощь"},
    {"❤️","Красное сердце","heart love red сердце любовь"},
    {"💜","Фиолетовое сердце","purple heart фиолетовое сердце lunaria"},
    {"💙","Синее сердце","blue heart синее сердце"},
    {"🔥","Огонь","fire hot lit огонь жара топ"},
    {"✨","Искры","sparkles magic stars искры магия"},
    {"⭐","Звезда","star favorite звезда избранное"},
    {"🌙","Луна","moon night lunaria луна ночь"},
    {"☀️","Солнце","sun sunny day солнце день"},
    {"❄️","Снежинка","snow cold winter снег зима"},
    {"🌧️","Дождь","rain weather дождь погода"},
    {"⚡","Молния","lightning fast power молния быстро"},
    {"🎵","Нота","music note song музыка песня"},
    {"🎧","Наушники","headphones audio наушники звук"},
    {"🎮","Геймпад","game gaming controller игра геймпад"},
    {"💻","Ноутбук","laptop computer code ноутбук код"},
    {"🖥️","Монитор","desktop pc monitor компьютер монитор"},
    {"📱","Телефон","phone mobile телефон смартфон"},
    {"📷","Камера","camera photo скриншот фото"},
    {"📁","Папка","folder files directory папка файлы"},
    {"📄","Документ","file document text файл документ"},
    {"🔒","Замок","lock security password замок пароль"},
    {"🔑","Ключ","key access ключ доступ"},
    {"⚙️","Настройки","settings gear config настройки"},
    {"✅","Готово","check done ok yes готово верно"},
    {"❌","Отмена","cross error no ошибка нет"},
    {"⚠️","Внимание","warning alert внимание предупреждение"},
    {"ℹ️","Информация","info help инфо справка"},
    {"🚀","Ракета","rocket launch fast ракета запуск"},
    {"☕","Кофе","coffee awake break кофе перерыв"},
    {"🍕","Пицца","pizza food еда пицца"},
    {"🐱","Котик","cat kitty pet кот котик"},
    {"🐶","Собака","dog puppy pet собака пёс"},
    {"🎉","Хлопушка","tada confetti party ура салют"},
    {"💡","Идея","bulb idea light идея мысль"},
    {"📌","Булавка","pin закреп пин"},
    {"🔔","Колокольчик","bell notification уведомление"},
    {"📋","Буфер обмена","clipboard copy paste буфер"}
};
}

Desktop::Desktop(bool preview) : demo(preview) {
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"CaelestiaWin","Shell");
    const QStringList names{"Приложения","Уведомления","Обзор","Сеанс","Dock","Утилиты","Снимок","Микрофон","Настройки","Обзор окон"};
    const QList<int> defaults{VK_SPACE,'N','D','P','B','U','S','M',VK_OEM_COMMA,'W'};
    for (int i=0;i<names.size();++i) {
        const int id=i<7 ? i+1 : i+2;
        const QString label="Ctrl+Alt+"+(i==0 ? QString("Space") : i==8 ? QString(",") : QString(QChar(defaults[i])));
        QVariantMap hk{{"id",id},{"name",names[i]},{"vk",defaults[i]},{"mods",int(MOD_CONTROL|MOD_ALT)},
                       {"label",label},{"defaultLabel",label},{"defaultKey",defaults[i]}};
        if (!demo) {
            const auto v=prefs.value("shortcut/"+QString::number(id)).toMap();
            if (v.contains("vk") && v.contains("mods") && v.contains("label"))
                for (auto k:{"vk","mods","label"}) hk[k]=v[k];
        }
        bindings.append(hk);
    }
    cpuBrand = readCpuBrand();
    cpuThreads = int(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    if (!demo) {
        barEdge = prefs.value("barPosition", "left").toString();
        clipEnabled = prefs.value("clipboardHistory", true).toBool();
        clipPersist = prefs.value("clipboardPersist", false).toBool();
        for (const auto &fav : prefs.value("launcher/favorites").toStringList())
            if (!fav.isEmpty()) favoritePaths.insert(fav);
        if (clipEnabled && clipPersist) loadClipboard();

        // Shortcuts are indexed immediately; the full list (including Microsoft Store / UWP apps from
        // shell:AppsFolder) is built in the background and swapped in when ready.
        applyApps(scanApps(false));
        connect(&appScan, &QFutureWatcher<QList<App>>::finished, this, [this] { applyApps(appScan.result()); });
        reloadApps(true);
        if (auto *clip = QGuiApplication::clipboard())
            connect(clip, &QClipboard::dataChanged, this, &Desktop::onClipboardDataChanged);
    } else {
        entries = {"Проводник", "Параметры", "Блокнот"};
        current = 1;
        activeTitle = entries[current].toString();
        for (const auto &entry : entries) apps.append({entry.toString(), {}});
        pathStore->set(shortcuts());
        clipHistory = {
            QVariantMap{{"text", "https://github.com/Drkalkylwhite/LunariaShell"}, {"time", "12:04"}},
            QVariantMap{{"text", "cmake --build build"}, {"time", "11:52"}}
        };
    }
    sample();
    connect(&timer, &QTimer::timeout, this, &Desktop::refresh);
    if (!demo) {
        refresh();
        timer.start(800);
        connect(&brightnessJob, &QFutureWatcher<int>::finished, this, [this] {
            const int result = brightnessJob.result();
            if (result >= 0) confirmedBrightness = result;
            if (pendingBrightness >= 0) {
                const int next = pendingBrightness;
                HMONITOR nextMon = pendingBrightnessMon;
                pendingBrightness = -1;
                pendingBrightnessMon = nullptr;
                runBrightness(next, nextMon);
                return;
            }
            metrics["brightness"] = confirmedBrightness;
            emit statsChanged();
            if (requestedBrightness >= 0 && result < 0) emit notice("Не удалось изменить яркость экрана");
            requestedBrightness = -1;
        });
        runBrightness(-1);
    }
}

Desktop::~Desktop() {
    appScan.waitForFinished();
    release();
}

QList<Desktop::App> Desktop::scanApps(bool includeAppsFolder) {
    QList<App> out;
    QSet<QString> seen;
    auto add = [&](const QString &rawName, const QString &path) {
        const auto name = rawName.trimmed();
        const auto key = name.toLower();
        if (name.isEmpty() || path.isEmpty() || seen.contains(key)) return;
        if (key.contains("uninstall") || name.startsWith("Удалить") || name.startsWith("Удаление")) return;
        seen.insert(key);
        out.append({name, path});
    };
    const QStringList patterns{"*.lnk", "*.url", "*.appref-ms"};
    // Start menu (all users + current user), searched recursively.
    for (const auto &folder : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        QDirIterator it(folder, patterns, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            add(it.fileInfo().completeBaseName(), it.filePath());
        }
    }
    // Desktop shortcuts (current user + public desktop).
    QStringList desktops = QStandardPaths::standardLocations(QStandardPaths::DesktopLocation);
    PWSTR publicDesktop = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_PublicDesktop, 0, nullptr, &publicDesktop)) && publicDesktop)
        desktops << QString::fromWCharArray(publicDesktop);
    CoTaskMemFree(publicDesktop);
    for (const auto &folder : std::as_const(desktops)) {
        QDirIterator it(folder, patterns, QDir::Files);
        while (it.hasNext()) {
            it.next();
            add(it.fileInfo().completeBaseName(), it.filePath());
        }
    }
    // Every installed app known to the shell, including Store/UWP apps that have no .lnk file
    // (Settings, Calculator, Photos, Terminal, ...). Launched through shell:AppsFolder\<AppUserModelID>.
    if (includeAppsFolder) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        {
            ComPtr<IShellItem> folder;
            ComPtr<IEnumShellItems> items;
            if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&folder))) &&
                SUCCEEDED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&items)))) {
                for (;;) {
                    ComPtr<IShellItem> item;
                    ULONG fetched = 0;
                    if (items->Next(1, &item, &fetched) != S_OK || !fetched) break;
                    PWSTR display = nullptr, parse = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &display)) && display &&
                        SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &parse)) && parse)
                        add(QString::fromWCharArray(display), QStringLiteral("shell:AppsFolder\\") + QString::fromWCharArray(parse));
                    CoTaskMemFree(display);
                    CoTaskMemFree(parse);
                }
            }
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
    std::sort(out.begin(), out.end(), [](const App &a, const App &b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return out;
}

void Desktop::applyApps(QList<App> next) {
    bool same = next.size() == apps.size();
    for (int i = 0; same && i < next.size(); ++i)
        same = next[i].name == apps[i].name && next[i].path == apps[i].path;
    if (same) return;
    apps = std::move(next);
    pathStore->set(shortcuts());
    ++appsRev;
    emit appsChanged();
}

void Desktop::reloadApps(bool force) {
    if (demo || appScan.isRunning()) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!force && now - lastAppScan < 20000) return;
    lastAppScan = now;
    appScan.setFuture(QtConcurrent::run([] { return scanApps(true); }));
}

bool Desktop::foregroundFullscreen() const {
    if (demo) return false;
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state)) &&
        (state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_BUSY))
        return true;
    const HWND window = GetForegroundWindow();
    if (!window || window == GetShellWindow() || !IsWindowVisible(window) || IsIconic(window)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId()) return false;
    wchar_t cls[64]{};
    GetClassNameW(window, cls, 64);
    if (!wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"Shell_TrayWnd") ||
        !wcscmp(cls, L"Shell_SecondaryTrayWnd")) return false;
    RECT rect{};
    MONITORINFO mi{sizeof(mi)};
    if (!GetWindowRect(window, &rect) || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi))
        return false;
    return !(GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) &&
           rect.left <= mi.rcMonitor.left && rect.top <= mi.rcMonitor.top &&
           rect.right >= mi.rcMonitor.right && rect.bottom >= mi.rcMonitor.bottom;
}

void Desktop::setBarPosition(const QString &pos) {
    if (!QStringList{"left","right","top","bottom"}.contains(pos) || barEdge == pos) return;
    barEdge = pos;
    place();
}

void Desktop::setGameMode(bool on) {
    if (gameModeOn == on) return;
    gameModeOn = on;
    if (!demo) {
        timer.setInterval(on ? 2000 : 800);
        if (pointerTimer.isActive()) pointerTimer.setInterval(on ? 350 : 32);
    }
}

void Desktop::setDetailedTelemetry(bool on) {
    if (detailedMetrics == on) return;
    detailedMetrics = on;
    if (on) sample();
}

void Desktop::setClipboardConfig(bool enabled, bool persist) {
    clipEnabled = enabled;
    clipPersist = persist;
    if (!enabled) {
        clipHistory.clear();
        if (!demo) {
            QSettings prefs(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
            prefs.remove("clipboard/items");
        }
        emit clipboardChanged();
    } else if (!persist && !demo) {
        QSettings prefs(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
        prefs.remove("clipboard/items");
    } else if (persist && !demo) {
        saveClipboard();
    }
}

void Desktop::onClipboardDataChanged() {
    if (demo || !clipEnabled) return;
    auto *clip = QGuiApplication::clipboard();
    if (!clip) return;
    const auto text = clip->text().trimmed();
    if (text.isEmpty() || text.size() > 4000) return;
    clipHistory.removeIf([&](const QVariant &v) { return v.toMap()["text"].toString() == text; });
    clipHistory.prepend(QVariantMap{
        {"text", text},
        {"time", QTime::currentTime().toString("HH:mm")}
    });
    while (clipHistory.size() > 40) clipHistory.removeLast();
    if (clipPersist) saveClipboard();
    emit clipboardChanged();
}

void Desktop::loadClipboard() {
    QSettings prefs(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
    const auto saved = prefs.value("clipboard/items").toStringList();
    for (const auto &s : saved) {
        if (clipHistory.size() >= 40) break;
        if (!s.isEmpty() && s.size() <= 4000) clipHistory << QVariantMap{{"text", s}, {"time", "—"}};
    }
}

void Desktop::saveClipboard() {
    if (demo || !clipPersist) return;
    QStringList list;
    for (const auto &v : std::as_const(clipHistory)) list << v.toMap()["text"].toString();
    QSettings prefs(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
    prefs.setValue("clipboard/items", list);
}

void Desktop::removeClipboardItem(int index) {
    if (index < 0 || index >= clipHistory.size()) return;
    clipHistory.removeAt(index);
    if (clipPersist) saveClipboard();
    emit clipboardChanged();
}

void Desktop::clearClipboard() {
    clipHistory.clear();
    if (!demo) {
        QSettings prefs(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
        prefs.remove("clipboard/items");
    }
    emit clipboardChanged();
}

void Desktop::applyBackdrop(QQuickWindow *window, const QString &mode, bool light) const {
    if (!window || demo) return;
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;
    const BOOL dark = light ? FALSE : TRUE;
    constexpr DWORD kImmersiveDark = 20;
    constexpr DWORD kCornerPref = 33;
    constexpr DWORD kBorderColor = 34;
    constexpr DWORD kSystemBackdrop = 38;
    constexpr DWORD kCornerDoNotRound = 1; // DWMWCP_DONOTROUND — prevents native 1px DWM frame on transparent/docked windows
    constexpr COLORREF kColorNone = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, kImmersiveDark, &dark, sizeof(dark));
    DWORD corner = kCornerDoNotRound;
    DwmSetWindowAttribute(hwnd, kCornerPref, &corner, sizeof(corner));
    COLORREF noBorder = kColorNone;
    DwmSetWindowAttribute(hwnd, kBorderColor, &noBorder, sizeof(noBorder));
    DWORD backdropType = 1; // DWMSBT_NONE
    if (mode == "mica") backdropType = 2;      // DWMSBT_MAINWINDOW
    else if (mode == "acrylic") backdropType = 3; // DWMSBT_TRANSIENTWINDOW
    DwmSetWindowAttribute(hwnd, kSystemBackdrop, &backdropType, sizeof(backdropType));
}

QString Desktop::windowExe(int index) const {
    HWND w = handles.value(index);
    if (!w) return {};
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (!pid) return {};
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return {};
    wchar_t path[MAX_PATH * 4]{};
    DWORD len = MAX_PATH * 4;
    QString exe;
    if (QueryFullProcessImageNameW(proc, 0, path, &len))
        exe = QFileInfo(QString::fromWCharArray(path)).fileName();
    CloseHandle(proc);
    return exe;
}

int Desktop::windowDesktop(int index) const {
    if (demo) return index >= 0 && index < entries.size() ? demoWindowDesktops.value(index, index % 3) : -1;
    HWND w = handles.value(index);
    if (!w || !IsWindow(w)) return -1;
    ComPtr<IVirtualDesktopManager> vdm;
    if (FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&vdm)))) return -1;
    GUID winGuid{};
    if (FAILED(vdm->GetWindowDesktopId(w, &winGuid))) return -1;
    const auto guids = readDesktopGuids();
    for (int i = 0; i < guids.size(); ++i)
        if (IsEqualGUID(guids[i], winGuid)) return i;
    return -1;
}

QVariantMap Desktop::windowDesktops() const {
    QVariantMap result;
    if (demo) {
        for (int i = 0; i < entries.size(); ++i) result.insert(icon(i), windowDesktop(i));
        return result;
    }
    // Read the desktop list and create the COM manager once for the whole overview.
    const auto guids = readDesktopGuids();
    ComPtr<IVirtualDesktopManager> vdm;
    if (FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&vdm))))
        return result;
    for (int i = 0; i < handles.size(); ++i) {
        GUID guid{};
        int desktop = -1;
        HWND hwnd = handles[i];
        if (IsWindow(hwnd) && SUCCEEDED(vdm->GetWindowDesktopId(hwnd, &guid))) {
            for (int j = 0; j < guids.size(); ++j)
                if (IsEqualGUID(guids[j], guid)) { desktop = j; break; }
        }
        result.insert(icon(i), desktop);
    }
    return result;
}

bool Desktop::moveWindowToDesktop(int windowIndex, int desktopIndex) {
    if (demo) {
        if (windowIndex < 0 || windowIndex >= entries.size() || desktopIndex < 0 || desktopIndex >= 3)
            return false;
        demoWindowDesktops.insert(windowIndex, desktopIndex);
        emit windowsChanged();
        return true;
    }
    HWND w = handles.value(windowIndex);
    if (!w || !IsWindow(w)) return false;
    const auto guids = readDesktopGuids();
    if (desktopIndex < 0 || desktopIndex >= guids.size()) return false;
    ComPtr<IVirtualDesktopManager> vdm;
    if (FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&vdm)))) return false;
    const bool ok = SUCCEEDED(vdm->MoveWindowToDesktop(w, guids[desktopIndex]));
    if (ok) {
        emit notice(QString("Окно перенесено на стол %1").arg(desktopIndex + 1));
        QTimer::singleShot(120, this, &Desktop::refresh);
    }
    return ok;
}

namespace {
const auto runKey=QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
QString launchCommand() {
    return "\"" + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + "\"";
}
}
bool Desktop::startup() const {
    return !demo && QSettings(runKey,QSettings::NativeFormat).value("LunariaShell").toString()==launchCommand();
}
bool Desktop::setStartup(bool enabled) {
    if (demo) return false;
    QSettings run(runKey,QSettings::NativeFormat);
    if (enabled) run.setValue("LunariaShell",launchCommand());
    else run.remove("LunariaShell");
    run.sync();
    emit bindingsChanged();
    return run.status()==QSettings::NoError && startup()==enabled;
}

QString Desktop::bindKey(int index,int key,int modifiers) {
    if (index<0 || index>=bindings.size()) return "Нет такой команды";
    auto hk=bindings[index].toMap();
    int vk=key, mods=0;
    QString label;
    if (!key) {
        vk=hk["defaultKey"].toInt();
        mods=MOD_CONTROL|MOD_ALT;
        label=hk["defaultLabel"].toString();
    } else {
        if (key>=Qt::Key_F1 && key<=Qt::Key_F24) vk=VK_F1+key-Qt::Key_F1;
        else if (key==Qt::Key_Comma) vk=VK_OEM_COMMA;
        else if (!(key>='A' && key<='Z') && !(key>='0' && key<='9') && key!=Qt::Key_Space)
            return "Используйте букву A–Z, цифру, F1–F24 или пробел";
        if (modifiers & Qt::ControlModifier) mods|=MOD_CONTROL;
        if (modifiers & Qt::AltModifier) mods|=MOD_ALT;
        if (modifiers & Qt::ShiftModifier) mods|=MOD_SHIFT;
        if (modifiers & Qt::MetaModifier) mods|=MOD_WIN;
        if (!(mods & (MOD_CONTROL|MOD_ALT|MOD_WIN))) return "Добавьте Ctrl, Alt или Win";
        label=QKeySequence(QKeyCombination::fromCombined(key|modifiers)).toString(QKeySequence::PortableText);
    }
    const int id=hk["id"].toInt();
    for (const auto &other: bindings) {
        auto entry=other.toMap();
        if (entry["id"]!=id && entry["vk"]==vk && entry["mods"]==mods)
            return "Уже назначено: "+entry["name"].toString();
    }
    if (!demo) {
        if (!data.hWnd) return "Нет активной панели";
        if (vk!=hk["vk"] || mods!=hk["mods"] || hk["conflict"].toBool()) {
            if (!RegisterHotKey(data.hWnd,100+id,mods|MOD_NOREPEAT,vk)) return "Сочетание занято в Windows";
            UnregisterHotKey(data.hWnd,100+id);
            UnregisterHotKey(data.hWnd,id);
            if (!RegisterHotKey(data.hWnd,id,mods|MOD_NOREPEAT,vk)) {
                RegisterHotKey(data.hWnd,id,hk["mods"].toUInt()|MOD_NOREPEAT,hk["vk"].toUInt());
                return "Не удалось назначить сочетание";
            }
        }
        QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"CaelestiaWin","Shell");
        prefs.setValue("shortcut/"+QString::number(id),QVariantMap{{"vk",vk},{"mods",mods},{"label",label}});
    }
    hk["vk"]=vk; hk["mods"]=mods; hk["label"]=label; hk["conflict"]=false;
    bindings[index]=hk;
    emit bindingsChanged();
    return {};
}

bool Desktop::ownsPointer(QQuickWindow *window) const {
    if (!window) return false;
    if (QCoreApplication::arguments().contains("--smoke")) return true;
    const auto screen=QGuiApplication::screenAt(QCursor::pos());
    return (screen ? screen : QGuiApplication::primaryScreen())==window->screen();
}

bool Desktop::attach(QQuickWindow *bar) {
    data.hWnd = reinterpret_cast<HWND>(bar->winId());
    data.uCallbackMessage = callback;
    data.uEdge = ABE_LEFT;
    registered = SHAppBarMessage(ABM_NEW, &data) != 0;
    if (!registered) return false;
    qApp->installNativeEventFilter(this);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Desktop::release);
    for (auto &row : bindings) {
        auto hk=row.toMap();
        const int id=hk["id"].toInt();
        if (!RegisterHotKey(data.hWnd,id,MOD_NOREPEAT|hk["mods"].toUInt(),hk["vk"].toUInt())) {
            hk["conflict"]=true;
            row=hk;
            qWarning() << "Shortcut unavailable" << hk["label"];
        }
    }
    emit bindingsChanged();
    if (!QCoreApplication::arguments().contains("--smoke")) {
        connect(&pointerTimer, &QTimer::timeout, this, [this] {
            if (gameModeOn && full) return;
            const bool down = (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) |
                               GetAsyncKeyState(VK_MBUTTON)) & 0x8000;
            emit pointerSample(QCursor::pos(), down);
        });
        pointerTimer.start(32);
    }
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
    for (auto &entry: extraBars) SHAppBarMessage(ABM_REMOVE,&entry);
    extraBars.clear();
    pointerTimer.stop();
    qApp->removeNativeEventFilter(this);
    for (int id : {1,2,3,4,5,6,7,9,10,11}) UnregisterHotKey(data.hWnd, id);
    Shell_NotifyIconW(NIM_DELETE,&tray);
    if (tray.hIcon) DestroyIcon(tray.hIcon);
    if (registered) SHAppBarMessage(ABM_REMOVE, &data);
    data.hWnd = nullptr;
    registered = false;
}

void Desktop::addBar(QQuickWindow *window) {
    APPBARDATA item{sizeof(APPBARDATA)};
    item.hWnd=reinterpret_cast<HWND>(window->winId());
    item.uCallbackMessage=callback;
    item.uEdge = barEdge == "right" ? ABE_RIGHT : barEdge == "top" ? ABE_TOP : barEdge == "bottom" ? ABE_BOTTOM : ABE_LEFT;
    if (SHAppBarMessage(ABM_NEW,&item)) {
        extraBars.insert(quintptr(item.hWnd),item);
        place();
    }
}

void Desktop::dropBar(QQuickWindow *window) {
    lowered.remove(quintptr(window->winId()));
    auto entry=extraBars.take(quintptr(window->winId()));
    if (entry.hWnd) SHAppBarMessage(ABM_REMOVE,&entry);
}

void Desktop::place() {
    if (!registered || placing) return;
    QScopedValueRollback<bool> guard(placing, true);
    const UINT edge = barEdge == "right" ? ABE_RIGHT : barEdge == "top" ? ABE_TOP : barEdge == "bottom" ? ABE_BOTTOM : ABE_LEFT;
    auto reserve=[edge](APPBARDATA &item,bool primary) {
        MONITORINFO mi{sizeof(mi)};
        auto monitor=primary ? MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY) :
                               MonitorFromWindow(item.hWnd,MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(monitor,&mi)) return;
        const int thickness = MulDiv(52, GetDpiForWindow(item.hWnd), 96);
        item.uEdge = edge;
        item.rc = mi.rcMonitor;
        if (edge == ABE_LEFT) item.rc.right = item.rc.left + thickness;
        else if (edge == ABE_RIGHT) item.rc.left = item.rc.right - thickness;
        else if (edge == ABE_TOP) item.rc.bottom = item.rc.top + thickness;
        else item.rc.top = item.rc.bottom - thickness;
        SHAppBarMessage(ABM_QUERYPOS,&item);
        if (edge == ABE_LEFT) item.rc.right = item.rc.left + thickness;
        else if (edge == ABE_RIGHT) item.rc.left = item.rc.right - thickness;
        else if (edge == ABE_TOP) item.rc.bottom = item.rc.top + thickness;
        else item.rc.top = item.rc.bottom - thickness;
        SHAppBarMessage(ABM_SETPOS,&item);
        SetWindowPos(item.hWnd,nullptr,item.rc.left,item.rc.top,
                     item.rc.right - item.rc.left, item.rc.bottom - item.rc.top,
                     SWP_NOZORDER|SWP_NOACTIVATE);
    };
    reserve(data,true);
    for (auto &entry:extraBars) reserve(entry,false);
}

bool Desktop::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *) {
    if (eventType != "windows_generic_MSG") return false;
    const auto m = static_cast<MSG *>(message);
    if (m->hwnd != data.hWnd) {
        if (extraBars.contains(quintptr(m->hwnd)) && !placing &&
            (m->message==WM_DPICHANGED || (m->message==callback && m->wParam==ABN_POSCHANGED)))
            QTimer::singleShot(100,this,&Desktop::place);
        return false;
    }
    if (m->message == callback+1) {
        if (m->lParam == WM_LBUTTONUP) { emit toggle("dash"); return true; }
        if (m->lParam == WM_RBUTTONUP) { emit toggle("controls"); return true; }
    } else if (m->message == restart) {
        Shell_NotifyIconW(NIM_ADD,&tray);
        emit explorerRestarted();
        registered = SHAppBarMessage(ABM_NEW, &data) != 0;
        for (auto &entry : extraBars) SHAppBarMessage(ABM_NEW,&entry);
        place();
    } else if (m->message == WM_HOTKEY) {
        if (editingShortcut) {
            emit shortcutConflict();
            return true;
        }
        if (m->wParam == 9) { toggleMic(); return true; }
        static const QMap<WPARAM, QString> pages{
            {1, "apps"}, {2, "notifications"}, {3, "dash"}, {4, "session"},
            {5, "dock"}, {6, "utilities"}, {7, "capture"}, {10,"settings"}, {11,"windows"}
        };
        if (pages.contains(m->wParam)) {
            emit toggle(pages.value(m->wParam));
            return true;
        }
    } else if (m->message == WM_DISPLAYCHANGE || m->message == WM_DPICHANGED ||
               (m->message == callback && m->wParam == ABN_POSCHANGED && !placing)) {
        QTimer::singleShot(100, this, &Desktop::place);
    } else if (m->message == callback && m->wParam == ABN_FULLSCREENAPP) {
        QTimer::singleShot(80, this, &Desktop::updateFullscreen);
    }
    return false;
}

void Desktop::updateFullscreen() {
    if (!registered) return;
    QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
    const bool d3dFs = SUCCEEDED(SHQueryUserNotificationState(&quns)) && quns == QUNS_RUNNING_D3D_FULL_SCREEN;
    const auto window = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    RECT winRect{}, client{};
    POINT origin{};
    wchar_t cls[128]{};
    GetClassNameW(window, cls, 128);
    const bool validWin = window && pid != GetCurrentProcessId() && window != GetShellWindow() &&
        wcscmp(cls, L"WorkerW") && wcscmp(cls, L"Progman") && wcscmp(cls, L"Shell_TrayWnd") && wcscmp(cls, L"Shell_SecondaryTrayWnd") &&
        IsWindowVisible(window) && !IsIconic(window) && GetWindowRect(window, &winRect) &&
        GetClientRect(window, &client) && ClientToScreen(window, &origin);
    const LONG_PTR style = validWin ? GetWindowLongPtrW(window, GWL_STYLE) : 0;
    const bool borderless = validWin && !(style & WS_CAPTION);
    auto check=[&](HWND hwnd) {
        MONITORINFO mi{sizeof(mi)};
        const auto &rect=mi.rcMonitor;
        const bool monOk = GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi) != 0;
        const bool sameMon = validWin && monOk && MonitorFromWindow(window, MONITOR_DEFAULTTONULL) == MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        const bool coversClient = sameMon && !IsZoomed(window) &&
            origin.x <= rect.left && origin.y <= rect.top &&
            (origin.x + client.right) >= rect.right && (origin.y + client.bottom) >= rect.bottom;
        const bool coversBorderless = sameMon && borderless &&
            winRect.left <= rect.left && winRect.top <= rect.top &&
            winRect.right >= rect.right && winRect.bottom >= rect.bottom;
        const bool active = coversClient || coversBorderless || (d3dFs && sameMon);
        const auto key=quintptr(hwnd);
        if (lowered.contains(key)==active) return active;
        if (active) lowered.insert(key); else lowered.remove(key);
        emit fullscreen(key,active);
        SetWindowPos(hwnd,active ? HWND_BOTTOM : HWND_TOPMOST,0,0,0,0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        return active;
    };
    full=check(data.hWnd);
    for (const auto &entry: std::as_const(extraBars)) check(entry.hWnd);
}

void Desktop::refresh() {
    updateFullscreen();
    QList<HWND> found;
    EnumWindows(collect, reinterpret_cast<LPARAM>(&found));

    const auto previousHandles = handles;
    handles.removeIf([&](HWND w) { return !found.contains(w); });
    for (auto w : found) if (!handles.contains(w)) handles.append(w);
    HWND fg = GetForegroundWindow();
    int index = int(handles.indexOf(fg));

    QVariantList list;
    for (auto w : handles) list.append(caption(w));
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId()) index = current < list.size() ? current : -1;
    QString title = index >= 0 ? list[index].toString() : QStringLiteral("Рабочий стол");
    if (previousHandles != handles || list != entries || index != current || title != activeTitle) {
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
    else if (!metrics.contains("cpu"))
        metrics["cpu"] = 0;
    prevTotal = total;
    prevIdle = ticks(idle);
    MEMORYSTATUSEX memory{sizeof(memory)};
    GlobalMemoryStatusEx(&memory);
    metrics["uptime"] = demo ? 83 : int(GetTickCount64()/60000);
    metrics["cpuName"] = cpuBrand;
    metrics["cpuCores"] = cpuThreads;
    metrics["ram"] = int(memory.dwMemoryLoad);
    const double gb = 1024.0 * 1024.0 * 1024.0;
    const double ramTotal = double(memory.ullTotalPhys) / gb;
    const double ramUsed = double(memory.ullTotalPhys - memory.ullAvailPhys) / gb;
    metrics["ramTotalGb"] = std::round(ramTotal * 10.0) / 10.0;
    metrics["ramUsedGb"] = std::round(ramUsed * 10.0) / 10.0;
    const auto disk = QStorageInfo::root();
    metrics["disk"] = disk.bytesTotal() > 0 ? qRound(100.0 * (1.0 - double(disk.bytesAvailable()) / disk.bytesTotal())) : 0;
    metrics["diskTotalGb"] = disk.bytesTotal() > 0 ? std::round(double(disk.bytesTotal()) / gb * 10.0) / 10.0 : 0.0;
    metrics["diskUsedGb"] = disk.bytesTotal() > 0 ? std::round(double(disk.bytesTotal() - disk.bytesAvailable()) / gb * 10.0) / 10.0 : 0.0;
    auto rootPath = QDir::toNativeSeparators(disk.rootPath());
    if (rootPath.endsWith('\\')) rootPath.chop(1);
    metrics["diskRoot"] = rootPath.isEmpty() ? QStringLiteral("C:") : rootPath;
    SYSTEM_POWER_STATUS power{};
    const bool hasBattery = GetSystemPowerStatus(&power) && power.BatteryLifePercent <= 100 && !(power.BatteryFlag & 128);
    metrics["battery"] = hasBattery ? int(power.BatteryLifePercent) : -1;
    metrics["charging"] = hasBattery && power.ACLineStatus == 1;
    QString network, networkName;
    for (const auto &iface : QNetworkInterface::allInterfaces()) {
        if (iface.flags().testFlag(QNetworkInterface::IsRunning) &&
            (iface.type() == QNetworkInterface::Ethernet || iface.type() == QNetworkInterface::Wifi)) {
            network = iface.type() == QNetworkInterface::Wifi ? "wifi" : "lan";
            networkName = iface.humanReadableName();
            if (network == "wifi") break;
        }
    }
    metrics["network"] = network;
    metrics["networkName"] = networkName;
    float level = 0;
    BOOL muted = false;
    auto audio = speaker();
    metrics["volume"] = audio && SUCCEEDED(audio->GetMasterVolumeLevelScalar(&level)) ? qRound(level * 100) : -1;
    if (audio) audio->GetMute(&muted);
    metrics["muted"] = bool(muted);
    if (demo) {
        metrics["micAvailable"] = true;
        if (!metrics.contains("micMuted")) metrics["micMuted"] = false;
        metrics["micVolume"] = 80;
        metrics["volume"] = 64;
        metrics["muted"] = false;
    } else {
        const auto mic = speaker(eCapture);
        BOOL off = FALSE;
        float micLvl = 0;
        metrics["micAvailable"] = mic && SUCCEEDED(mic->GetMute(&off));
        metrics["micMuted"] = bool(off);
        metrics["micVolume"] = mic && SUCCEEDED(mic->GetMasterVolumeLevelScalar(&micLvl)) ? qRound(micLvl * 100) : -1;
    }
    telemetry.sampleInto(metrics, demo, detailedMetrics);
    emit statsChanged();
}

void Desktop::setKeepAwake(bool enabled) {
    if (demo) { metrics["keepAwake"] = enabled; emit statsChanged(); return; }
    telemetry.setKeepAwake(enabled);
    metrics["keepAwake"] = telemetry.keepAwake();
    emit statsChanged();
}

void Desktop::refreshAudio() {
    auto nextSessions = telemetry.audioSessions(demo);
    auto nextDevices = !demo || devices.isEmpty() ? telemetry.audioDevices(demo) : devices;
    auto nextInputs = !demo || inputs.isEmpty() ? telemetry.audioInputDevices(demo) : inputs;
    if (nextSessions == sessions && nextDevices == devices && nextInputs == inputs) return;
    sessions = std::move(nextSessions);
    devices = std::move(nextDevices);
    inputs = std::move(nextInputs);
    emit audioAppsChanged();
}

bool Desktop::selectOutput(const QString &id) {
    for (auto &item : devices) {
        if (item.toMap()["id"].toString() != id) continue;
        if (demo) {
            for (auto &row : devices) {
                auto entry = row.toMap();
                entry["active"] = entry["id"] == id;
                row = entry;
            }
            emit audioAppsChanged();
            return true;
        }
        const bool ok = Telemetry::selectOutput(id);
        QTimer::singleShot(250, this, &Desktop::refreshAudio);
        return ok;
    }
    return false;
}

bool Desktop::selectInput(const QString &id) {
    for (auto &item : inputs) {
        if (item.toMap()["id"].toString() != id) continue;
        if (demo) {
            for (auto &row : inputs) {
                auto entry = row.toMap();
                entry["active"] = entry["id"] == id;
                row = entry;
            }
            emit audioAppsChanged();
            return true;
        }
        const bool ok = Telemetry::selectInput(id);
        QTimer::singleShot(250, this, &Desktop::refreshAudio);
        return ok;
    }
    return false;
}

void Desktop::toggleMic() {
    if (demo) {
        metrics["micMuted"] = !metrics["micMuted"].toBool();
        emit statsChanged();
        return;
    }
    const auto mic = speaker(eCapture);
    BOOL off = FALSE;
    if (!mic || FAILED(mic->GetMute(&off)) || FAILED(mic->SetMute(!off, nullptr))) {
        emit notice("Микрофон недоступен");
        return;
    }
    sample();
}

void Desktop::setMicVolume(int value) {
    value = qBound(0, value, 100);
    if (demo) {
        metrics["micVolume"] = value;
        emit statsChanged();
        return;
    }
    if (auto mic = speaker(eCapture)) {
        mic->SetMasterVolumeLevelScalar(value / 100.f, nullptr);
        metrics["micVolume"] = value;
        emit statsChanged();
    }
}

void Desktop::runBrightness(int target, HMONITOR monitor) {
    requestedBrightness = target;
    brightnessJob.setFuture(QtConcurrent::run(&Telemetry::brightness, target, monitor));
}

void Desktop::setBrightness(int value, QQuickWindow *window) {
    value = qBound(0, value, 100);
    HMONITOR mon = nullptr;
    if (window) mon = MonitorFromWindow(reinterpret_cast<HWND>(window->winId()), MONITOR_DEFAULTTONEAREST);
    if (!demo) {
        if (confirmedBrightness < 0) return;
        if (requestedBrightness >= 0) { pendingBrightness = value; pendingBrightnessMon = mon; }
        else runBrightness(value, mon);
    }
    metrics["brightness"] = value;
    emit statsChanged();
    emit brightnessChanged();
}

void Desktop::sendToBottom(QQuickWindow *window) const {
    if (!window) return;
    if (auto hwnd = reinterpret_cast<HWND>(window->winId())) {
        if (GetWindow(hwnd, GW_OWNER)) return;
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
    }
}

namespace {
QString pinHash(const QString &pin) {
    return QString::fromLatin1(
        QCryptographicHash::hash(("LunariaLock-v1:" + pin).toUtf8(), QCryptographicHash::Sha256).toHex());
}
}

bool Desktop::hasPin() const {
    if (demo) return false;
    QSettings cfg(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
    return !cfg.value("lockPinHash").toString().isEmpty();
}

void Desktop::setPin(const QString &pin) {
    if (demo) return;
    QSettings cfg(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
    const auto trimmed = pin.trimmed();
    if (trimmed.isEmpty()) cfg.remove("lockPinHash");
    else cfg.setValue("lockPinHash", pinHash(trimmed));
    emit pinChanged();
}

bool Desktop::verifyUnlock(const QString &secret) const {
    if (demo) return true;
    QSettings cfg(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
    const auto savedHash = cfg.value("lockPinHash").toString();
    return savedHash.isEmpty() || pinHash(secret.trimmed()) == savedHash;
}

void Desktop::setAppVolume(const QString &id, int value) {
    if (demo) {
        for (auto &row : sessions) {
            auto map = row.toMap();
            if (map["id"].toString() == id) { map["volume"] = qBound(0, value, 100); row = map; }
        }
        emit audioAppsChanged();
        return;
    }
    if (telemetry.setSessionVolume(id, value)) refreshAudio();
}

void Desktop::toggleAppMute(const QString &id) {
    if (demo) {
        for (auto &row : sessions) {
            auto map = row.toMap();
            if (map["id"].toString() == id) { map["muted"] = !map["muted"].toBool(); row = map; }
        }
        emit audioAppsChanged();
        return;
    }
    if (telemetry.toggleSessionMute(id)) refreshAudio();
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

bool Desktop::isFavorite(int appIndex) const {
    if (appIndex < 0 || appIndex >= apps.size()) return false;
    const auto key = apps[appIndex].path.isEmpty() ? apps[appIndex].name : apps[appIndex].path;
    return favoritePaths.contains(key);
}

bool Desktop::toggleFavorite(int appIndex) {
    if (appIndex < 0 || appIndex >= apps.size()) return false;
    const auto key = apps[appIndex].path.isEmpty() ? apps[appIndex].name : apps[appIndex].path;
    bool nowFav = false;
    if (favoritePaths.contains(key)) favoritePaths.remove(key);
    else { favoritePaths.insert(key); nowFav = true; }
    if (!demo) {
        QSettings prefs(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
        prefs.setValue("launcher/favorites", QStringList(favoritePaths.begin(), favoritePaths.end()));
    }
    emit favoritesChanged();
    return nowFav;
}

QVariantList Desktop::search(const QString &query) const {
    QVariantList results;
    const auto trimmed = query.trimmed();
    if (const auto calc = evaluateCalc(trimmed)) {
        results.append(QVariantMap{{"kind", "calc"}, {"name", "= " + *calc},
                                   {"value", *calc}, {"index", -1},
                                   {"folder", QStringLiteral("Калькулятор · Enter копирует результат")}});
        if (trimmed.startsWith('=')) return results;
    }
    const auto lower = trimmed.toLower();
    struct Scored { int rank; bool fav; int idx; };
    QList<Scored> matches;
    for (int i = 0; i < apps.size(); ++i) {
        const int r = rankApp(apps[i].name, lower);
        if (r >= 0) matches.append({r, isFavorite(i), i});
    }
    std::stable_sort(matches.begin(), matches.end(), [](const Scored &a, const Scored &b) {
        if (a.fav != b.fav) return a.fav;
        return a.rank < b.rank;
    });
    for (const auto &m : matches)
        results.append(QVariantMap{{"kind", "app"}, {"name", apps[m.idx].name}, {"index", m.idx},
                                   {"favorite", m.fav},
                                   {"folder", demo ? QStringLiteral("Windows") : QFileInfo(apps[m.idx].path).dir().dirName()}});
    return results;
}

QVariantList Desktop::searchFiles(const QString &query) const {
    QVariantList out;
    const auto q = query.trimmed();
    if (demo) {
        const QList<QPair<QString,QString>> samples{
            {"README.md", "Документы\\LunariaShell"},
            {"Отчёт_2026.pdf", "Документы"},
            {"wallpaper.png", "Изображения"}
        };
        for (const auto &s : samples) {
            if (q.isEmpty() || s.first.contains(q, Qt::CaseInsensitive))
                out << QVariantMap{{"kind", "file"}, {"name", s.first}, {"path", ""}, {"folder", s.second}, {"isDir", false}};
        }
        return out;
    }
    // Direct directory browsing if user types an absolute path (e.g. C:\Users\...)
    if (q.size() >= 2 && q[1] == ':') {
        QFileInfo fi(q);
        QDir dir(fi.isDir() ? q : fi.absolutePath());
        const QString filter = fi.isDir() ? QString() : fi.fileName().toLower();
        if (dir.exists()) {
            const auto list = dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name);
            for (const auto &e : list) {
                if (!filter.isEmpty() && !e.fileName().toLower().contains(filter)) continue;
                out << QVariantMap{{"kind", "file"}, {"name", e.fileName()},
                                   {"path", QDir::toNativeSeparators(e.absoluteFilePath())},
                                   {"folder", QDir::toNativeSeparators(dir.absolutePath())},
                                   {"isDir", e.isDir()}};
                if (out.size() >= 24) break;
            }
        }
        return out;
    }
    const auto lower = q.toLower();
    const QList<QStandardPaths::StandardLocation> roots{
        QStandardPaths::DesktopLocation,
        QStandardPaths::DocumentsLocation,
        QStandardPaths::DownloadLocation,
        QStandardPaths::PicturesLocation,
        QStandardPaths::MusicLocation,
        QStandardPaths::MoviesLocation
    };
    QSet<QString> seen;
    int scanned = 0;
    for (auto loc : roots) {
        const auto rootDir = QStandardPaths::writableLocation(loc);
        if (rootDir.isEmpty() || seen.contains(rootDir)) continue;
        seen.insert(rootDir);
        QDirIterator it(rootDir, QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext() && scanned < 1800 && out.size() < 24) {
            it.next();
            ++scanned;
            const auto fi = it.fileInfo();
            const auto name = fi.fileName();
            if (name.startsWith('.')) continue;
            if (!lower.isEmpty() && !name.toLower().contains(lower)) continue;
            out << QVariantMap{
                {"kind", "file"}, {"name", name},
                {"path", QDir::toNativeSeparators(fi.absoluteFilePath())},
                {"folder", QDir::toNativeSeparators(fi.absolutePath())},
                {"isDir", fi.isDir()}
            };
        }
        if (out.size() >= 24) break;
    }
    return out;
}

QVariantList Desktop::searchEmoji(const QString &query) const {
    QVariantList out;
    const auto q = query.trimmed().toLower();
    for (const auto &e : kEmojis) {
        const auto name = QString::fromUtf8(e.name);
        const auto tags = QString::fromUtf8(e.tags);
        if (q.isEmpty() || name.toLower().contains(q) || tags.toLower().contains(q)) {
            out << QVariantMap{
                {"kind", "emoji"},
                {"glyph", QString::fromUtf8(e.glyph)},
                {"name", name},
                {"folder", QStringLiteral("Эмодзи · Enter копирует")},
                {"value", QString::fromUtf8(e.glyph)}
            };
        }
    }
    return out;
}

bool Desktop::openPath(const QString &path) const {
    return !demo && !path.isEmpty() && QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void Desktop::copyText(const QString &text) const {
    if (auto clip = QGuiApplication::clipboard()) clip->setText(text);
}

void Desktop::focusPanel(QQuickWindow *window) const {
    if (demo || !window) return;
    if (auto hwnd = reinterpret_cast<HWND>(window->winId())) {
        ShowWindow(hwnd, SW_SHOW);
        // A low-level keyboard hook (Win key remapping) is not a window message, so Windows may refuse a
        // plain SetForegroundWindow. Attaching to the current foreground thread makes the focus (and
        // therefore the search field) reliable on whichever monitor the cursor is on.
        const HWND foreground = GetForegroundWindow();
        const DWORD foregroundThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
        const DWORD thisThread = GetCurrentThreadId();
        const bool attached = foregroundThread && foregroundThread != thisThread &&
                              AttachThreadInput(thisThread, foregroundThread, TRUE);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        SetActiveWindow(hwnd);
        if (attached) AttachThreadInput(thisThread, foregroundThread, FALSE);
    }
}

bool Desktop::test() {
    auto check = [](const QString &expr, const QString &expected) {
        auto v = evaluateCalc(expr);
        return v.has_value() && *v == expected;
    };
    if (!check("2+2", "4") || !check("= 1920 / 16 * 9", "1080") ||
        !check("(10 + 5) * 2 - 4", "26") || !check("= 2^10", "1024") ||
        !check("= sqrt(144)", "12") || !check("= 0xFF", "255")) return false;
    if (evaluateCalc("10 / 0").has_value() || evaluateCalc("hello").has_value()) return false;
    if (rankApp("Telegram", "tel") != 1 || rankApp("Visual Studio Code", "code") != 2 ||
        rankApp("Notepad", "npd") != 4 || rankApp("Notepad", "xyz") != -1) return false;
    QWindow dummy;
    dummy.setFlags(Qt::Tool | Qt::FramelessWindowHint);
    dummy.setGeometry(-200, -200, 10, 10);
    dummy.create();
    HWND hwnd = reinterpret_cast<HWND>(dummy.winId());
    if (!hwnd) return false;
    Desktop bridge(true);
    if (bridge.searchEmoji("луна").isEmpty() || bridge.searchFiles("").isEmpty()) return false;
    const auto initialDesktops = bridge.windowDesktops();
    if (initialDesktops.size() != 3 || initialDesktops.value("2").toInt() != 1 ||
        bridge.moveWindowToDesktop(-1, 0) || bridge.moveWindowToDesktop(1, 9) ||
        !bridge.moveWindowToDesktop(1, 2) || bridge.windowDesktops().value("2").toInt() != 2)
        return false;
    bridge.data.hWnd = hwnd;
    QStringList received;
    QObject::connect(&bridge, &Desktop::toggle, [&](const QString &page) { received << page; });
    qApp->installNativeEventFilter(&bridge);
    for (WPARAM id = 1; id <= 5; ++id) PostMessageW(hwnd, WM_HOTKEY, id, 0);
    QEventLoop loop;
    QTimer::singleShot(80, &loop, &QEventLoop::quit);
    loop.exec();
    qApp->removeNativeEventFilter(&bridge);
    bridge.data.hWnd = nullptr;
    const QStringList expected{"apps", "notifications", "dash", "session", "dock"};
    if (pinHash("1234") == pinHash("4321") || pinHash("1234").size() != 64) return false;
    const auto quick = scanApps(false);
    const auto full = scanApps(true);
    qInfo() << "App index" << "shortcuts" << quick.size() << "with AppsFolder" << full.size();
    if (full.size() < quick.size()) return false;
    return received == expected && WinKeys::test() && Telemetry::test() && Spectrum::test() && Capture::test();
}

bool Desktop::launch(int index) {
    if (demo || index < 0 || index >= apps.size()) return false;
    const auto &path = apps[index].path;
    if (path.startsWith("shell:", Qt::CaseInsensitive)) {
        const auto target = path.toStdWString();
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void Desktop::settings(const QString &page) {
    if (!demo) QDesktopServices::openUrl(QUrl("ms-settings:" + page));
}
bool Desktop::lock() {
    if (demo) return false;
    if (LockWorkStation()) return true;
    emit notice("Не удалось заблокировать Windows. Нажмите Win+L");
    return false;
}
