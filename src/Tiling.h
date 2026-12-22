#pragma once
#include <QObject>
#include <QTimer>
#include <QMap>
#include <QSet>
#include <QRect>
#include <QVariantList>
#include <windows.h>

class Tiling final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(int layout READ layout WRITE setLayout NOTIFY changed)
    Q_PROPERTY(int gap READ gap WRITE setGap NOTIFY changed)
    Q_PROPERTY(double masterRatio READ masterRatio WRITE setMasterRatio NOTIFY changed)
    Q_PROPERTY(QVariantList rules READ rules NOTIFY changed)
public:
    enum LayoutMode {
        MasterStack = 0,
        Grid = 1,
        Columns = 2,
        Dwindle = 3,
        Monocle = 4
    };
    Q_ENUM(LayoutMode)

    explicit Tiling(bool preview);
    ~Tiling() override;
    bool enabled() const { return automatic; }
    int layout() const { return mode; }
    int gap() const { return padding; }
    double masterRatio() const { return ratio; }
    QVariantList rules() const;

    void setEnabled(bool value);
    void setLayout(int value);
    void setGap(int value);
    void setMasterRatio(double value);
    Q_INVOKABLE void adjustMasterRatio(double delta);
    Q_INVOKABLE void addRule(const QString &match, const QString &action);
    Q_INVOKABLE void removeRule(const QString &match);

    void update(const QList<HWND> &windows, bool fullscreen = false);
    void restore();
    void once();
    bool floating(HWND window) const;
    QString ruleActionFor(HWND window) const;
    void toggle(HWND window);
    void promoteMaster(HWND window);
    void moveSlot(HWND window, int delta);
    void setFocused(HWND window);
    static bool test();
signals:
    void changed();
private:
    struct Original { WINDOWPLACEMENT pos; DWORD pid; };
    struct AppRule { QString match; QString action; };
    void loadRules();
    void saveRules();
    void restoreOne(HWND window);
    void apply();
    void schedule();
    bool demo;
    bool automatic = false, suspended = false;
    int mode = 0, padding = 12;
    double ratio = 0.55;
    HWND focusedWindow = nullptr;
    QList<HWND> clients;
    QMap<HWND,Original> saved;
    QSet<HWND> excluded;
    QList<AppRule> appRules;
    QRect work;
    int dpi = 96;
    QTimer settle;
};
