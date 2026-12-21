#pragma once
#include <QObject>
#include <QFutureWatcher>
#include <QVariantList>

class Tray final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items MEMBER items NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY changed)
public:
    explicit Tray(bool preview);
    Q_INVOKABLE void refresh(bool overflow);
    Q_INVOKABLE void activate(int index, bool context);
signals:
    void changed();
    void ready();
    void failed();
private:
    bool demo, busy=false, action=false;
    QVariantList items;
    QFutureWatcher<QVariantList> job;
};
