#pragma once
#include <QObject>
#include <QFutureWatcher>
#include <QVariantMap>

class Radios final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap wifi MEMBER wifi NOTIFY changed)
    Q_PROPERTY(QVariantMap bluetooth MEMBER bluetooth NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    explicit Radios(bool preview);
    bool busy() const { return pending; }
    Q_INVOKABLE void request(bool bt, QString id, QString password);
    Q_INVOKABLE void togglePower(bool bt, bool enable);
    Q_INVOKABLE void forget(bool bt, QString id);
signals:
    void changed();
private:
    bool demo, pending=false, bluetoothJob=false;
    QVariantMap wifi, bluetooth;
    QFutureWatcher<QVariantMap> job;
};
