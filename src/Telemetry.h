#pragma once
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

class Telemetry final {
public:
    Telemetry();
    ~Telemetry();

    void sampleInto(QVariantMap &metrics, bool demo);
    QVariantList audioSessions(bool demo) const;
    QVariantList audioDevices(bool demo) const;
    bool setSessionVolume(const QString &id, int percent) const;
    bool toggleSessionMute(const QString &id) const;
    static int brightness(int target = -1);
    static bool selectOutput(const QString &id);
    void setKeepAwake(bool enabled);
    bool keepAwake() const { return awake; }
    static bool test();

private:
    void initGpu();
    int sampleGpu();
    void sampleNetwork(QVariantMap &metrics, bool demo);

    QString gpuName;
    double gpuVramGb = 0.0;
    void *pdhQuery = nullptr;
    void *pdhCounter = nullptr;
    bool pdhPrimed = false;

    quint64 prevInBytes = 0, prevOutBytes = 0;
    quint64 baseInBytes = 0, baseOutBytes = 0;
    qint64 prevNetTick = 0;
    bool netPrimed = false;
    bool awake = false;
};
