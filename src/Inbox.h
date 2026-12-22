#pragma once
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QFutureWatcher>

class Inbox final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items MEMBER items NOTIFY changed)
    Q_PROPERTY(QString status MEMBER status NOTIFY changed)
    Q_PROPERTY(bool packaged MEMBER packaged CONSTANT)
    Q_PROPERTY(bool connected MEMBER connected NOTIFY changed)
public:
    explicit Inbox(bool preview);
    Q_INVOKABLE void request();
    Q_INVOKABLE void disconnectListener();
    Q_INVOKABLE void remove(QString key);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void refresh();
signals:
    void changed();
    void received();
    void toastArrived(QString app, QString title, QString detail);
private:
    void enable();
    void load();
    bool demo=false,packaged=false,connected=false;
    QString status;
    QVariantList items;
    QStringList pending;
    bool initial=true;
    QTimer timer;
    QFutureWatcher<QVariantMap> job;
};
