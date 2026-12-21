#pragma once
#include <QObject>
#include <QTimer>
#include <QMap>
#include <QSet>
#include <QRect>
#include <windows.h>

class Tiling final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(int layout READ layout WRITE setLayout NOTIFY changed)
    Q_PROPERTY(int gap READ gap WRITE setGap NOTIFY changed)
public:
    explicit Tiling(bool preview);
    ~Tiling() override;
    bool enabled() const { return automatic; }
    int layout() const { return mode; }
    int gap() const { return padding; }
    void setEnabled(bool value);
    void setLayout(int value);
    void setGap(int value);
    void update(const QList<HWND> &windows, bool fullscreen = false);
    void restore();
    void once();
    bool floating(HWND window) const { return excluded.contains(window); }
    void toggle(HWND window);
    static bool test();
signals:
    void changed();
private:
    struct Original { WINDOWPLACEMENT pos; DWORD pid; };
    void restoreOne(HWND window);
    void apply();
    void schedule();
    bool demo;
    bool automatic = false, suspended = false;
    int mode = 0, padding = 12;
    QList<HWND> clients;
    QMap<HWND,Original> saved;
    QSet<HWND> excluded;
    QRect work;
    int dpi = 96;
    QTimer settle;
};
