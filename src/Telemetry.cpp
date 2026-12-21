#include <winsock2.h>
#include <windows.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <wrl/client.h>

#include "Telemetry.h"
#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace {
QString processLabel(DWORD pid) {
    if (pid == 0) return QStringLiteral("Системные звуки");
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return QStringLiteral("Приложение");
    wchar_t path[MAX_PATH * 4]{};
    DWORD len = MAX_PATH * 4;
    QString name;
    if (QueryFullProcessImageNameW(proc, 0, path, &len)) {
        name = QFileInfo(QString::fromWCharArray(path)).completeBaseName();
        if (!name.isEmpty()) name[0] = name[0].toUpper();
    }
    CloseHandle(proc);
    return name.isEmpty() ? QStringLiteral("Приложение") : name;
}

ComPtr<IAudioSessionManager2> sessionManager() {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioSessionManager2> manager;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   IID_PPV_ARGS(&enumerator))) &&
        SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device))) {
        device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                         reinterpret_cast<void **>(manager.GetAddressOf()));
    }
    return manager;
}

QString currentKbLayout() {
    HWND fg = GetForegroundWindow();
    DWORD tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    HKL hkl = GetKeyboardLayout(tid);
    LANGID lang = LOWORD(reinterpret_cast<quintptr>(hkl));
    wchar_t iso[16]{};
    if (GetLocaleInfoW(MAKELCID(lang, SORT_DEFAULT), LOCALE_SISO639LANGNAME, iso, 16) > 0)
        return QString::fromWCharArray(iso).toUpper();
    return QStringLiteral("EN");
}

QVariantList listDisks() {
    QVariantList list;
    const double gb = 1024.0 * 1024.0 * 1024.0;
    for (const auto &vol : QStorageInfo::mountedVolumes()) {
        if (!vol.isValid() || !vol.isReady() || vol.bytesTotal() <= 0) continue;
        auto root = QDir::toNativeSeparators(vol.rootPath());
        if (root.endsWith('\\')) root.chop(1);
        if (root.isEmpty()) continue;
        const double total = std::round(double(vol.bytesTotal()) / gb * 10.0) / 10.0;
        const double used = std::round(double(vol.bytesTotal() - vol.bytesAvailable()) / gb * 10.0) / 10.0;
        const int pct = qBound(0, qRound(100.0 * (1.0 - double(vol.bytesAvailable()) / vol.bytesTotal())), 100);
        list << QVariantMap{{"root", root}, {"usedGb", used}, {"totalGb", total}, {"percent", pct}};
    }
    return list;
}

QPair<quint64, quint64> readNetOctets() {
    PMIB_IF_TABLE2 table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR || !table) return {0, 0};
    quint64 rx = 0, tx = 0;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto &row = table->Table[i];
        if (row.OperStatus != IfOperStatusUp) continue;
        if (row.InterfaceAndOperStatusFlags.FilterInterface) continue;
        if (row.Type != IF_TYPE_ETHERNET_CSMACD && row.Type != IF_TYPE_IEEE80211) continue;
        rx += row.InOctets;
        tx += row.OutOctets;
    }
    FreeMibTable(table);
    return {rx, tx};
}

double computeRate(quint64 now, quint64 prev, qint64 elapsedMs) {
    if (elapsedMs <= 0 || now < prev) return 0.0;
    return double(now - prev) * 1000.0 / double(elapsedMs);
}
}

Telemetry::Telemetry() {
    initGpu();
}

Telemetry::~Telemetry() {
    setKeepAwake(false);
    if (pdhQuery) PdhCloseQuery(reinterpret_cast<PDH_HQUERY>(pdhQuery));
}

void Telemetry::initGpu() {
    ComPtr<IDXGIFactory1> factory;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                gpuName = QString::fromWCharArray(desc.Description).simplified();
                gpuVramGb = std::round(double(desc.DedicatedVideoMemory) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
                break;
            }
            adapter.Reset();
        }
    }
    PDH_HQUERY q = nullptr;
    PDH_HCOUNTER c = nullptr;
    if (PdhOpenQueryW(nullptr, 0, &q) == ERROR_SUCCESS) {
        if (PdhAddEnglishCounterW(q, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0, &c) == ERROR_SUCCESS) {
            pdhQuery = q;
            pdhCounter = c;
            PdhCollectQueryData(q);
            pdhPrimed = true;
        } else {
            PdhCloseQuery(q);
        }
    }
}

int Telemetry::sampleGpu() {
    if (!pdhQuery || !pdhCounter || !pdhPrimed) return -1;
    auto q = reinterpret_cast<PDH_HQUERY>(pdhQuery);
    auto c = reinterpret_cast<PDH_HCOUNTER>(pdhCounter);
    if (PdhCollectQueryData(q) != ERROR_SUCCESS) return -1;
    DWORD bufSize = 0, itemCount = 0;
    const auto status = PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &bufSize, &itemCount, nullptr);
    if (status != static_cast<PDH_STATUS>(PDH_MORE_DATA) || bufSize == 0 || itemCount == 0) return 0;
    QByteArray raw(int(bufSize), Qt::Uninitialized);
    auto *items = reinterpret_cast<PPDH_FMT_COUNTERVALUE_ITEM_W>(raw.data());
    if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &bufSize, &itemCount, items) != ERROR_SUCCESS) return -1;
    double sum = 0.0;
    for (DWORD i = 0; i < itemCount; ++i) {
        if (items[i].FmtValue.CStatus == ERROR_SUCCESS && std::isfinite(items[i].FmtValue.doubleValue))
            sum += items[i].FmtValue.doubleValue;
    }
    return qBound(0, qRound(sum), 100);
}

void Telemetry::sampleNetwork(QVariantMap &metrics, bool demo) {
    if (demo) {
        metrics["netDownBps"] = 1850000.0;
        metrics["netUpBps"] = 240000.0;
        metrics["netDownTotal"] = 482000000.0;
        metrics["netUpTotal"] = 64000000.0;
        return;
    }
    const auto [rx, tx] = readNetOctets();
    const qint64 now = qint64(GetTickCount64());
    if (!netPrimed) {
        netPrimed = true;
        baseInBytes = prevInBytes = rx;
        baseOutBytes = prevOutBytes = tx;
        prevNetTick = now;
        metrics["netDownBps"] = 0.0;
        metrics["netUpBps"] = 0.0;
        metrics["netDownTotal"] = 0.0;
        metrics["netUpTotal"] = 0.0;
        return;
    }
    const qint64 elapsed = now - prevNetTick;
    if (elapsed >= 200) {
        metrics["netDownBps"] = computeRate(rx, prevInBytes, elapsed);
        metrics["netUpBps"] = computeRate(tx, prevOutBytes, elapsed);
        prevInBytes = rx;
        prevOutBytes = tx;
        prevNetTick = now;
    }
    metrics["netDownTotal"] = double(rx >= baseInBytes ? rx - baseInBytes : 0);
    metrics["netUpTotal"] = double(tx >= baseOutBytes ? tx - baseOutBytes : 0);
}

void Telemetry::sampleInto(QVariantMap &metrics, bool demo) {
    metrics["gpuName"] = gpuName;
    metrics["gpuVramGb"] = gpuVramGb;
    metrics["gpu"] = demo ? 14 : sampleGpu();
    metrics["disks"] = listDisks();
    metrics["layout"] = demo ? QStringLiteral("RU") : currentKbLayout();
    metrics["capsLock"] = !demo && ((GetKeyState(VK_CAPITAL) & 1) != 0);
    metrics["numLock"] = !demo && ((GetKeyState(VK_NUMLOCK) & 1) != 0);
    metrics["keepAwake"] = awake;
    sampleNetwork(metrics, demo);
}

QVariantList Telemetry::audioSessions(bool demo) const {
    if (demo) {
        return {
            QVariantMap{{"id", "demo-browser"}, {"name", "Браузер"}, {"volume", 82}, {"muted", false}},
            QVariantMap{{"id", "demo-music"}, {"name", "Музыка"}, {"volume", 64}, {"muted", false}},
            QVariantMap{{"id", "demo-chat"}, {"name", "Discord"}, {"volume", 100}, {"muted", true}},
        };
    }
    QVariantList list;
    auto mgr = sessionManager();
    if (!mgr) return list;
    ComPtr<IAudioSessionEnumerator> enumerator;
    if (FAILED(mgr->GetSessionEnumerator(&enumerator)) || !enumerator) return list;
    int count = 0;
    enumerator->GetCount(&count);
    for (int i = 0; i < count; ++i) {
        ComPtr<IAudioSessionControl> ctrl;
        if (FAILED(enumerator->GetSession(i, &ctrl)) || !ctrl) continue;
        AudioSessionState st = AudioSessionStateExpired;
        if (FAILED(ctrl->GetState(&st)) || st == AudioSessionStateExpired) continue;
        ComPtr<IAudioSessionControl2> ctrl2;
        ComPtr<ISimpleAudioVolume> vol;
        if (FAILED(ctrl.As(&ctrl2)) || FAILED(ctrl.As(&vol))) continue;
        DWORD pid = 0;
        ctrl2->GetProcessId(&pid);
        if (pid == GetCurrentProcessId()) continue;
        LPWSTR sid = nullptr;
        QString id;
        if (SUCCEEDED(ctrl2->GetSessionInstanceIdentifier(&sid)) && sid) {
            id = QString::fromWCharArray(sid);
            CoTaskMemFree(sid);
        }
        if (id.isEmpty()) continue;
        float level = 1.f;
        BOOL muted = FALSE;
        vol->GetMasterVolume(&level);
        vol->GetMute(&muted);
        list << QVariantMap{{"id", id}, {"name", processLabel(pid)},
                            {"volume", qBound(0, qRound(level * 100.f), 100)}, {"muted", bool(muted)}};
    }
    return list;
}

bool Telemetry::setSessionVolume(const QString &id, int percent) const {
    auto mgr = sessionManager();
    if (!mgr) return false;
    ComPtr<IAudioSessionEnumerator> enumerator;
    if (FAILED(mgr->GetSessionEnumerator(&enumerator)) || !enumerator) return false;
    int count = 0;
    enumerator->GetCount(&count);
    for (int i = 0; i < count; ++i) {
        ComPtr<IAudioSessionControl> ctrl;
        ComPtr<IAudioSessionControl2> ctrl2;
        ComPtr<ISimpleAudioVolume> vol;
        if (FAILED(enumerator->GetSession(i, &ctrl)) || !ctrl || FAILED(ctrl.As(&ctrl2)) || FAILED(ctrl.As(&vol))) continue;
        LPWSTR sid = nullptr;
        QString cur;
        if (SUCCEEDED(ctrl2->GetSessionInstanceIdentifier(&sid)) && sid) {
            cur = QString::fromWCharArray(sid);
            CoTaskMemFree(sid);
        }
        if (cur == id) {
            const float clamped = float(qBound(0, percent, 100)) / 100.f;
            return SUCCEEDED(vol->SetMasterVolume(clamped, nullptr));
        }
    }
    return false;
}

bool Telemetry::toggleSessionMute(const QString &id) const {
    auto mgr = sessionManager();
    if (!mgr) return false;
    ComPtr<IAudioSessionEnumerator> enumerator;
    if (FAILED(mgr->GetSessionEnumerator(&enumerator)) || !enumerator) return false;
    int count = 0;
    enumerator->GetCount(&count);
    for (int i = 0; i < count; ++i) {
        ComPtr<IAudioSessionControl> ctrl;
        ComPtr<IAudioSessionControl2> ctrl2;
        ComPtr<ISimpleAudioVolume> vol;
        if (FAILED(enumerator->GetSession(i, &ctrl)) || !ctrl || FAILED(ctrl.As(&ctrl2)) || FAILED(ctrl.As(&vol))) continue;
        LPWSTR sid = nullptr;
        QString cur;
        if (SUCCEEDED(ctrl2->GetSessionInstanceIdentifier(&sid)) && sid) {
            cur = QString::fromWCharArray(sid);
            CoTaskMemFree(sid);
        }
        if (cur == id) {
            BOOL muted = FALSE;
            vol->GetMute(&muted);
            return SUCCEEDED(vol->SetMute(!muted, nullptr));
        }
    }
    return false;
}

void Telemetry::setKeepAwake(bool enabled) {
    awake = enabled;
    SetThreadExecutionState(enabled ? (ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED) : ES_CONTINUOUS);
}

bool Telemetry::test() {
    if (std::abs(computeRate(2000, 1000, 500) - 2000.0) > 0.1) return false;
    if (computeRate(100, 500, 500) != 0.0 || computeRate(500, 100, 0) != 0.0) return false;
    if (listDisks().isEmpty()) return false;
    return true;
}
