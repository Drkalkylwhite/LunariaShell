#include <winsock2.h>
#include <windows.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <dxgi1_4.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <wrl/client.h>
#include <wbemidl.h>

#include "Telemetry.h"
#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
// Minimal NVML ABI signatures for dynamic LoadLibraryW("nvml.dll")
using NvmlInitFn = int (*)();
using NvmlShutdownFn = int (*)();
using NvmlGetHandleByIndexFn = int (*)(unsigned int, void **);
using NvmlGetTempFn = int (*)(void *, unsigned int, unsigned int *);
using NvmlGetFanSpeedFn = int (*)(void *, unsigned int *);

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

QVariantList enumAudioEndpoints(EDataFlow flow) {
    QVariantList list;
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) return list;
    QString defaultId;
    ComPtr<IMMDevice> defDev;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(flow, eMultimedia, &defDev)) && defDev) {
        LPWSTR did = nullptr;
        if (SUCCEEDED(defDev->GetId(&did)) && did) { defaultId = QString::fromWCharArray(did); CoTaskMemFree(did); }
    }
    ComPtr<IMMDeviceCollection> col;
    if (FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &col)) || !col) return list;
    UINT count = 0;
    col->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> dev;
        if (FAILED(col->Item(i, &dev)) || !dev) continue;
        LPWSTR rawId = nullptr;
        if (FAILED(dev->GetId(&rawId)) || !rawId) continue;
        QString id = QString::fromWCharArray(rawId);
        CoTaskMemFree(rawId);
        QString name = id;
        ComPtr<IPropertyStore> store;
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &store)) && store) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal)
                name = QString::fromWCharArray(pv.pwszVal);
            PropVariantClear(&pv);
        }
        list << QVariantMap{{"id", id}, {"name", name}, {"active", id == defaultId}};
    }
    return list;
}

// IPolicyConfig is not part of the Windows SDK.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) AudioPolicy : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(LPCWSTR, ERole) = 0;
};
struct __declspec(uuid("870af99c-171d-4f9e-af0d-e63df40c2bc9")) PolicyClient;

struct Bstr {
    BSTR value;
    explicit Bstr(const wchar_t *s) : value(SysAllocString(s)) {}
    ~Bstr() { SysFreeString(value); }
    operator BSTR() const { return value; }
};
struct Variant : VARIANT {
    Variant() { VariantInit(this); }
    ~Variant() { VariantClear(this); }
};

int laptopBrightness(int target) {
    ComPtr<IWbemLocator> locator;
    ComPtr<IWbemServices> service;
    if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator))) ||
        FAILED(locator->ConnectServer(Bstr(L"ROOT\\WMI"), nullptr, nullptr, nullptr,
                                      WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr, &service)) ||
        FAILED(CoSetProxyBlanket(service.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                 RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE)))
        return -1;

    auto findPanel = [&](const wchar_t *query, const QString &name) -> ComPtr<IWbemClassObject> {
        ComPtr<IEnumWbemClassObject> rows;
        if (FAILED(service->ExecQuery(Bstr(L"WQL"), Bstr(query),
                                      WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &rows))) return {};
        for (;;) {
            ComPtr<IWbemClassObject> row;
            ULONG count = 0;
            if (rows->Next(1500, 1, &row, &count) != S_OK || !count) return {};
            Variant key;
            if (name.isEmpty() || (SUCCEEDED(row->Get(L"InstanceName", 0, &key, nullptr, nullptr)) &&
                                   key.vt == VT_BSTR && name == QString::fromWCharArray(key.bstrVal))) return row;
        }
    };
    auto panel = findPanel(L"SELECT * FROM WmiMonitorBrightness WHERE Active = TRUE", {});
    Variant current, instance;
    if (!panel || FAILED(panel->Get(L"CurrentBrightness", 0, &current, nullptr, nullptr)) || current.vt != VT_UI1) return -1;
    if (target < 0) return current.bVal;
    if (FAILED(panel->Get(L"InstanceName", 0, &instance, nullptr, nullptr)) || instance.vt != VT_BSTR) return -1;
    auto methods = findPanel(L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active = TRUE",
                             QString::fromWCharArray(instance.bstrVal));
    Variant path, timeout, level, result;
    timeout.vt = VT_I4; timeout.lVal = 0;
    level.vt = VT_UI1; level.bVal = BYTE(target);
    ComPtr<IWbemClassObject> cls, signature, args, output;
    Bstr method(L"WmiSetBrightness");
    if (!methods || FAILED(methods->Get(L"__PATH", 0, &path, nullptr, nullptr)) || path.vt != VT_BSTR ||
        FAILED(service->GetObject(Bstr(L"WmiMonitorBrightnessMethods"), 0, nullptr, &cls, nullptr)) ||
        FAILED(cls->GetMethod(method, 0, &signature, nullptr)) || !signature ||
        FAILED(signature->SpawnInstance(0, &args)) ||
        FAILED(args->Put(L"Timeout", 0, &timeout, 0)) || FAILED(args->Put(L"Brightness", 0, &level, 0)) ||
        FAILED(service->ExecMethod(path.bstrVal, method, 0, nullptr, args.Get(), &output, nullptr)) || !output ||
        FAILED(output->Get(L"ReturnValue", 0, &result, nullptr, nullptr)) || result.vt != VT_I4 || result.lVal != 0)
        return -1;
    return target;
}

// Query real hardware sensors via WMI (LibreHardwareMonitor / OpenHardwareMonitor / ACPI ThermalZone / Win32_Fan).
// Never synthesizes fake values: returns -1 for any metric not provided by the platform.
void queryWmiSensors(int &cpuTemp, int &gpuTemp, int &fanRpm) {
    ComPtr<IWbemLocator> locator;
    if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator)))) return;

    auto connectNs = [&](const wchar_t *ns) -> ComPtr<IWbemServices> {
        ComPtr<IWbemServices> svc;
        if (SUCCEEDED(locator->ConnectServer(Bstr(ns), nullptr, nullptr, nullptr,
                                             WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr, &svc)) &&
            SUCCEEDED(CoSetProxyBlanket(svc.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                        RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE)))
            return svc;
        return {};
    };

    // 1. Optional LibreHardwareMonitor / OpenHardwareMonitor WMI providers if running on the system
    for (const wchar_t *ns : {L"ROOT\\LibreHardwareMonitor", L"ROOT\\OpenHardwareMonitor"}) {
        auto svc = connectNs(ns);
        if (!svc) continue;
        ComPtr<IEnumWbemClassObject> rows;
        if (FAILED(svc->ExecQuery(Bstr(L"WQL"), Bstr(L"SELECT Name, SensorType, Value FROM Sensor WHERE SensorType='Temperature' OR SensorType='Fan'"),
                                  WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &rows)) || !rows)
            continue;
        for (;;) {
            ComPtr<IWbemClassObject> row;
            ULONG cnt = 0;
            if (rows->Next(400, 1, &row, &cnt) != S_OK || !cnt) break;
            Variant name, type, val;
            if (FAILED(row->Get(L"Name", 0, &name, nullptr, nullptr)) || name.vt != VT_BSTR) continue;
            if (FAILED(row->Get(L"SensorType", 0, &type, nullptr, nullptr)) || type.vt != VT_BSTR) continue;
            if (FAILED(row->Get(L"Value", 0, &val, nullptr, nullptr))) continue;
            double v = (val.vt == VT_R4) ? val.fltVal : (val.vt == VT_R8) ? val.dblVal : -1.0;
            if (!std::isfinite(v) || v <= 0) continue;
            const auto n = QString::fromWCharArray(name.bstrVal).toLower();
            const auto t = QString::fromWCharArray(type.bstrVal);
            if (t == "Temperature") {
                if (cpuTemp < 0 && (n.contains("cpu") || n.contains("package") || n.contains("core")))
                    cpuTemp = qBound(1, qRound(v), 130);
                else if (gpuTemp < 0 && n.contains("gpu"))
                    gpuTemp = qBound(1, qRound(v), 130);
            } else if (t == "Fan" && fanRpm < 0 && v >= 100.0 && v <= 20000.0) {
                fanRpm = qRound(v);
            }
        }
        if (cpuTemp >= 0 || gpuTemp >= 0 || fanRpm >= 0) break;
    }

    // 2. Fallback CPU/ACPI thermal zone in ROOT\WMI (available on many laptops & motherboards)
    if (cpuTemp < 0) {
        if (auto svc = connectNs(L"ROOT\\WMI")) {
            ComPtr<IEnumWbemClassObject> rows;
            if (SUCCEEDED(svc->ExecQuery(Bstr(L"WQL"), Bstr(L"SELECT CurrentTemperature FROM MSAcpi_ThermalZoneTemperature WHERE Active = TRUE"),
                                         WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &rows)) && rows) {
                ComPtr<IWbemClassObject> row;
                ULONG cnt = 0;
                if (rows->Next(400, 1, &row, &cnt) == S_OK && cnt) {
                    Variant temp;
                    if (SUCCEEDED(row->Get(L"CurrentTemperature", 0, &temp, nullptr, nullptr)) &&
                        (temp.vt == VT_I4 || temp.vt == VT_UI4)) {
                        const double celsius = (double(temp.ulVal) / 10.0) - 273.15;
                        if (celsius >= 1.0 && celsius <= 130.0) cpuTemp = qRound(celsius);
                    }
                }
            }
        }
    }

    // 3. Fallback Win32_Fan in ROOT\CIMV2
    if (fanRpm < 0) {
        if (auto svc = connectNs(L"ROOT\\CIMV2")) {
            ComPtr<IEnumWbemClassObject> rows;
            if (SUCCEEDED(svc->ExecQuery(Bstr(L"WQL"), Bstr(L"SELECT DesiredSpeed FROM Win32_Fan"),
                                         WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &rows)) && rows) {
                ComPtr<IWbemClassObject> row;
                ULONG cnt = 0;
                if (rows->Next(400, 1, &row, &cnt) == S_OK && cnt) {
                    Variant spd;
                    if (SUCCEEDED(row->Get(L"DesiredSpeed", 0, &spd, nullptr, nullptr)) &&
                        (spd.vt == VT_I4 || spd.vt == VT_UI4 || spd.vt == VT_UI8) && spd.ullVal >= 100 && spd.ullVal <= 20000) {
                        fanRpm = int(spd.ullVal);
                    }
                }
            }
        }
    }
}
}

Telemetry::Telemetry() = default;

Telemetry::~Telemetry() {
    setKeepAwake(false);
    releaseGpu();
}

void Telemetry::releaseGpu() {
    if (dxgiAdapter3) {
        reinterpret_cast<IDXGIAdapter3 *>(dxgiAdapter3)->Release();
        dxgiAdapter3 = nullptr;
    }
    if (pdhQuery) PdhCloseQuery(reinterpret_cast<PDH_HQUERY>(pdhQuery));
    pdhQuery = nullptr;
    pdhCounter = nullptr;
    pdhPrimed = false;
    if (nvmlLib) {
        if (nvmlReady) {
            if (auto fn = reinterpret_cast<NvmlShutdownFn>(GetProcAddress(nvmlLib, "nvmlShutdown"))) fn();
        }
        FreeLibrary(nvmlLib);
    }
    nvmlLib = nullptr;
    nvmlReady = false;
    nvmlDevice = nullptr;
    gpuInitialized = false;
    lastSensorTick = 0;
}

void Telemetry::initGpu() {
    if (gpuInitialized) return;
    gpuInitialized = true;
    ComPtr<IDXGIFactory1> factory;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                gpuName = QString::fromWCharArray(desc.Description).simplified();
                gpuVramGb = std::round(double(desc.DedicatedVideoMemory) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
                ComPtr<IDXGIAdapter3> a3;
                if (SUCCEEDED(adapter.As(&a3)) && a3)
                    dxgiAdapter3 = a3.Detach();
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

    // Try loading NVML (standard NVIDIA driver library on Windows 10/11) for real GPU temp & fan speed
    nvmlLib = LoadLibraryW(L"nvml.dll");
    if (!nvmlLib) {
        wchar_t sysDir[MAX_PATH]{};
        if (GetSystemDirectoryW(sysDir, MAX_PATH)) {
            const auto path = QString::fromWCharArray(sysDir) + QStringLiteral("\\nvml.dll");
            nvmlLib = LoadLibraryW(reinterpret_cast<LPCWSTR>(path.utf16()));
        }
    }
    if (nvmlLib) {
        auto initFn = reinterpret_cast<NvmlInitFn>(GetProcAddress(nvmlLib, "nvmlInit_v2"));
        auto devFn = reinterpret_cast<NvmlGetHandleByIndexFn>(GetProcAddress(nvmlLib, "nvmlDeviceGetHandleByIndex_v2"));
        if (initFn && devFn && initFn() == 0) {
            nvmlReady = true;
            if (devFn(0, &nvmlDevice) != 0) nvmlDevice = nullptr;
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

double Telemetry::sampleVramUsedGb() const {
    if (!dxgiAdapter3) return -1.0;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (FAILED(reinterpret_cast<IDXGIAdapter3 *>(dxgiAdapter3)->QueryVideoMemoryInfo(
            0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
        return -1.0;
    return std::round(double(info.CurrentUsage) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
}

void Telemetry::sampleSensors(QVariantMap &metrics, bool demo) {
    if (demo) {
        metrics["gpuVramUsedGb"] = 2.4;
        metrics["cpuTemp"] = 52;
        metrics["gpuTemp"] = 48;
        metrics["fanRpm"] = -1;
        metrics["gpuFanPct"] = 35;
        return;
    }
    const double vramUsed = sampleVramUsedGb();
    metrics["gpuVramUsedGb"] = vramUsed;

    const qint64 now = qint64(GetTickCount64());
    if (lastSensorTick == 0 || (now - lastSensorTick) >= 3000) {
        lastSensorTick = now;
        int cTemp = -1, gTemp = -1, fan = -1, gFan = -1;
        if (nvmlLib && nvmlReady && nvmlDevice) {
            if (auto tempFn = reinterpret_cast<NvmlGetTempFn>(GetProcAddress(nvmlLib, "nvmlDeviceGetTemperature"))) {
                unsigned int t = 0;
                if (tempFn(nvmlDevice, 0, &t) == 0 && t > 0 && t <= 130) gTemp = int(t);
            }
            if (auto fanFn = reinterpret_cast<NvmlGetFanSpeedFn>(GetProcAddress(nvmlLib, "nvmlDeviceGetFanSpeed"))) {
                unsigned int f = 0;
                if (fanFn(nvmlDevice, &f) == 0 && f <= 100) gFan = int(f);
            }
        }
        queryWmiSensors(cTemp, gTemp, fan);
        cachedCpuTemp = cTemp;
        cachedGpuTemp = gTemp;
        cachedFanRpm = fan;
        cachedGpuFanPct = gFan;
    }
    metrics["cpuTemp"] = cachedCpuTemp;
    metrics["gpuTemp"] = cachedGpuTemp;
    metrics["fanRpm"] = cachedFanRpm;
    metrics["gpuFanPct"] = cachedGpuFanPct;
}

QVariantList Telemetry::sampleProcesses(bool demo) {
    if (demo) {
        return {
            QVariantMap{{"name", "Chrome"}, {"cpu", 14.2}, {"ramMb", 1240}},
            QVariantMap{{"name", "Code"}, {"cpu", 8.5}, {"ramMb", 890}},
            QVariantMap{{"name", "CaelestiaWin"}, {"cpu", 1.1}, {"ramMb", 68}},
            QVariantMap{{"name", "Explorer"}, {"cpu", 0.6}, {"ramMb", 94}},
            QVariantMap{{"name", "Discord"}, {"cpu", 0.4}, {"ramMb", 310}}
        };
    }
    const qint64 now = qint64(GetTickCount64());
    if (prevProcTick > 0 && (now - prevProcTick) < 2000 && !cachedProcesses.isEmpty())
        return cachedProcesses;

    const qint64 elapsedMs = prevProcTick > 0 ? (now - prevProcTick) : 0;
    const int cores = qMax(1, int(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
    QHash<quint32, quint64> nextTimes;

    struct Row { QString name; double cpu; int ramMb; };
    QHash<QString, Row> merged;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{sizeof(pe)};
        for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == 4) continue;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            if (!h) continue;
            FILETIME ct{}, et{}, kt{}, ut{};
            quint64 procTicks = 0;
            if (GetProcessTimes(h, &ct, &et, &kt, &ut)) {
                procTicks = ((quint64(kt.dwHighDateTime) << 32) | kt.dwLowDateTime) +
                            ((quint64(ut.dwHighDateTime) << 32) | ut.dwLowDateTime);
                nextTimes.insert(pe.th32ProcessID, procTicks);
            }
            PROCESS_MEMORY_COUNTERS pmc{sizeof(pmc)};
            int ramMb = 0;
            if (K32GetProcessMemoryInfo(h, &pmc, sizeof(pmc)))
                ramMb = int(pmc.WorkingSetSize / (1024 * 1024));
            CloseHandle(h);

            double cpuPct = 0.0;
            if (elapsedMs > 0 && prevProcTime.contains(pe.th32ProcessID)) {
                const quint64 delta = procTicks >= prevProcTime[pe.th32ProcessID] ? (procTicks - prevProcTime[pe.th32ProcessID]) : 0;
                // 100ns ticks -> ms = delta / 10000.0
                cpuPct = (double(delta) / 10000.0) / (double(elapsedMs) * cores) * 100.0;
            }
            QString name = QFileInfo(QString::fromWCharArray(pe.szExeFile)).completeBaseName();
            if (!name.isEmpty()) name[0] = name[0].toUpper();
            auto &slot = merged[name];
            slot.name = name;
            slot.cpu += cpuPct;
            slot.ramMb += ramMb;
        }
        CloseHandle(snap);
    }

    prevProcTime = std::move(nextTimes);
    prevProcTick = now;

    QList<Row> rows = merged.values();
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (std::abs(a.cpu - b.cpu) > 0.3) return a.cpu > b.cpu;
        return a.ramMb > b.ramMb;
    });

    QVariantList out;
    const int limit = qMin(6, int(rows.size()));
    for (int i = 0; i < limit; ++i) {
        out << QVariantMap{
            {"name", rows[i].name},
            {"cpu", std::round(qBound(0.0, rows[i].cpu, 100.0) * 10.0) / 10.0},
            {"ramMb", rows[i].ramMb}
        };
    }
    cachedProcesses = out;
    return out;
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

void Telemetry::sampleInto(QVariantMap &metrics, bool demo, bool detailed) {
    const qint64 now = qint64(GetTickCount64());
    // The full GPU/PDH/NVML stack is only needed by the Resources panel.
    // Keep it warm across brief tab switches, but release driver handles and
    // process history after a longer idle period. Never sample GPU from an
    // eagerly evaluated QVariantMap default argument.
    if (!demo && detailed) {
        initGpu();
        lastDetailedTick = now;
    } else if (gpuInitialized && now - lastDetailedTick >= 30000) {
        releaseGpu();
        prevProcTime.clear();
        cachedProcesses.clear();
        prevProcTick = 0;
        metrics.remove("processes");
    }
    metrics["gpuName"] = gpuName;
    metrics["gpuVramGb"] = gpuVramGb;
    if (demo) metrics["gpu"] = 14;
    else if (detailed) metrics["gpu"] = sampleGpu();
    else if (!metrics.contains("gpu")) metrics["gpu"] = -1;
    if (cachedDisks.isEmpty() || (now - lastDiskTick) >= 10000) {
        cachedDisks = listDisks();
        lastDiskTick = now;
    }
    metrics["disks"] = cachedDisks;
    metrics["layout"] = demo ? QStringLiteral("RU") : currentKbLayout();
    metrics["capsLock"] = !demo && ((GetKeyState(VK_CAPITAL) & 1) != 0);
    metrics["numLock"] = !demo && ((GetKeyState(VK_NUMLOCK) & 1) != 0);
    metrics["keepAwake"] = awake;
    if (demo && !metrics.contains("brightness")) metrics["brightness"] = 78;
    sampleNetwork(metrics, demo);
    if (detailed || demo) {
        sampleSensors(metrics, demo);
        metrics["processes"] = sampleProcesses(demo);
    } else if (!metrics.contains("cpuTemp")) {
        metrics["gpuVramUsedGb"] = sampleVramUsedGb();
        metrics["cpuTemp"] = cachedCpuTemp;
        metrics["gpuTemp"] = cachedGpuTemp;
        metrics["fanRpm"] = cachedFanRpm;
        metrics["gpuFanPct"] = cachedGpuFanPct;
    }
}

QVariantList Telemetry::audioDevices(bool demo) const {
    if (demo) {
        return {
            QVariantMap{{"id", "demo-1"}, {"name", "Динамики (Realtek Audio)"}, {"active", true}},
            QVariantMap{{"id", "demo-2"}, {"name", "Наушники (USB Audio)"}, {"active", false}},
        };
    }
    return enumAudioEndpoints(eRender);
}

QVariantList Telemetry::audioInputDevices(bool demo) const {
    if (demo) {
        return {
            QVariantMap{{"id", "mic-1"}, {"name", "Микрофон (USB Studio)"}, {"active", true}},
            QVariantMap{{"id", "mic-2"}, {"name", "Встроенный микрофон"}, {"active", false}},
        };
    }
    return enumAudioEndpoints(eCapture);
}

bool Telemetry::selectOutput(const QString &id) {
    ComPtr<AudioPolicy> policy;
    if (FAILED(CoCreateInstance(__uuidof(PolicyClient), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&policy)))) return false;
    const auto wide = reinterpret_cast<LPCWSTR>(id.utf16());
    const bool ok = SUCCEEDED(policy->SetDefaultEndpoint(wide, eMultimedia));
    policy->SetDefaultEndpoint(wide, eConsole);
    return ok;
}

bool Telemetry::selectInput(const QString &id) {
    ComPtr<AudioPolicy> policy;
    if (FAILED(CoCreateInstance(__uuidof(PolicyClient), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&policy)))) return false;
    const auto wide = reinterpret_cast<LPCWSTR>(id.utf16());
    const bool ok = SUCCEEDED(policy->SetDefaultEndpoint(wide, eCommunications));
    policy->SetDefaultEndpoint(wide, eMultimedia);
    policy->SetDefaultEndpoint(wide, eConsole);
    return ok;
}

int Telemetry::brightness(int target, HMONITOR monitor) {
    target = qBound(-1, target, 100);
    HMONITOR mon = monitor ? monitor : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    DWORD count = 0;
    if (mon && GetNumberOfPhysicalMonitorsFromHMONITOR(mon, &count) && count) {
        std::vector<PHYSICAL_MONITOR> mons(count);
        if (GetPhysicalMonitorsFromHMONITOR(mon, count, mons.data())) {
            DWORD mn = 0, cur = 0, mx = 0;
            const auto h = mons.front().hPhysicalMonitor;
            const bool supported = GetMonitorBrightness(h, &mn, &cur, &mx) && mx > mn;
            if (supported) {
                const int value = target < 0 ? qBound(0, qRound(100.0 * (double(cur)-mn)/(mx-mn)), 100)
                    : SetMonitorBrightness(h, mn + DWORD(qRound((mx-mn)*target/100.0))) ? target : -1;
                DestroyPhysicalMonitors(count, mons.data());
                return value;
            }
            DestroyPhysicalMonitors(count, mons.data());
        }
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com)) return -1;
    const int value = laptopBrightness(target);
    CoUninitialize();
    return value;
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
    Telemetry t;
    QVariantMap metrics;
    t.sampleInto(metrics, false, false);
    if (t.gpuInitialized || metrics.value("gpu").toInt() != -1) return false;
    t.sampleInto(metrics, true, true);
    if (t.gpuInitialized || metrics.value("gpu").toInt() != 14) return false;
    // Exercise idle expiry without relying on physical GPU availability.
    t.gpuInitialized = true;
    t.lastDetailedTick = qint64(GetTickCount64()) - 30001;
    t.prevProcTime.insert(1, 1);
    t.cachedProcesses = {QVariantMap{{"name", "test"}}};
    metrics["processes"] = t.cachedProcesses;
    t.sampleInto(metrics, false, false);
    if (t.gpuInitialized || !t.prevProcTime.isEmpty() || !t.cachedProcesses.isEmpty() ||
        metrics.contains("processes")) return false;
    if (t.sampleProcesses(false).isEmpty()) return false;
    return true;
}
