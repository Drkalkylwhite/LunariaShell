#pragma once
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QHash>
#include <windows.h>

class Telemetry final {
public:
    Telemetry();
    ~Telemetry();

    void sampleInto(QVariantMap &metrics, bool demo, bool detailed = false);
    QVariantList audioSessions(bool demo) const;
    QVariantList audioDevices(bool demo) const;
    QVariantList audioInputDevices(bool demo) const;
    QVariantList sampleProcesses(bool demo);
    bool setSessionVolume(const QString &id, int percent) const;
    bool toggleSessionMute(const QString &id) const;
    static int brightness(int target = -1, HMONITOR monitor = nullptr);
    static bool selectOutput(const QString &id);
    static bool selectInput(const QString &id);
    void setKeepAwake(bool enabled);
    bool keepAwake() const { return awake; }
    static bool test();

private:
    void initGpu();
    void releaseGpu();
    int sampleGpu();
    double sampleVramUsedGb() const;
    void sampleSensors(QVariantMap &metrics, bool demo);
    void sampleNetwork(QVariantMap &metrics, bool demo);

    QString gpuName;
    double gpuVramGb = 0.0;
    void *dxgiAdapter3 = nullptr;
    void *pdhQuery = nullptr;
    void *pdhCounter = nullptr;
    bool pdhPrimed = false;
    bool gpuInitialized = false;
    qint64 lastDetailedTick = 0;

    // Optional NVML dynamic loader (zero hard dependency)
    HMODULE nvmlLib = nullptr;
    void *nvmlDevice = nullptr;
    bool nvmlReady = false;

    // Cached disk & sensor poll timestamps (throttled for low CPU usage)
    QVariantList cachedDisks;
    qint64 lastDiskTick = 0;
    qint64 lastSensorTick = 0;
    int cachedCpuTemp = -1;
    int cachedGpuTemp = -1;
    int cachedFanRpm = -1;
    int cachedGpuFanPct = -1;

    // Process CPU delta tracking
    QHash<quint32, quint64> prevProcTime;
    qint64 prevProcTick = 0;
    QVariantList cachedProcesses;

    quint64 prevInBytes = 0, prevOutBytes = 0;
    quint64 baseInBytes = 0, baseOutBytes = 0;
    qint64 prevNetTick = 0;
    bool netPrimed = false;
    bool awake = false;
};
