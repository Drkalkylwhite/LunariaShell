#pragma once
#include <QObject>
#include <QTimer>

class Taskbar final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hidden READ hidden WRITE setHidden NOTIFY changed)
public:
    explicit Taskbar(bool testing);
    void start();
    bool hidden() const { return active; }
    void setHidden(bool hide);
signals:
    void changed();
    void failed(QString reason);
private:
    void sync();
    bool testing, active=false;
    int pending=0;
    QTimer poll;
};
