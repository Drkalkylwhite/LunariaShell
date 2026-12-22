#pragma once
#include <QObject>
#include <QFutureWatcher>
#include <QVariantList>
#include <QVariantMap>

class Tray final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items MEMBER items NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY changed)
    Q_PROPERTY(bool incomplete READ incomplete NOTIFY changed)
public:
    explicit Tray(bool preview);
    bool incomplete() const { return incompleteSnapshot; }
    // Normal open: read whatever Explorer already exposes, without revealing it.
    Q_INVOKABLE void refresh(bool overflow);
    // Explicit user action: allow temporary native tray access if necessary.
    Q_INVOKABLE void refreshInteractive(bool overflow);
    Q_INVOKABLE void activate(int index, bool context);
signals:
    void changed();
    void ready();
    void failed();
private:
    void startRefresh(bool overflow, bool interactive);
    bool demo, busy=false, action=false, incompleteSnapshot=true;
    QVariantList items;
    QFutureWatcher<QVariantMap> job;
};
