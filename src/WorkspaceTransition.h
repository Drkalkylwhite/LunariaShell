#pragma once
#include <QObject>
#include <QElapsedTimer>
#include <QTimer>
#include <QEasingCurve>
#include <functional>
#include <memory>
#include <vector>

// A temporary, click-through representation of the Windows work area. No
// desktop/window ownership changes, persistent screen captures, or DWM hooks.
class WorkspaceTransition final : public QObject {
public:
    explicit WorkspaceTransition(QObject *parent = nullptr);
    ~WorkspaceTransition() override;
    bool start(int direction, std::function<void()> switchDesktop,
               std::function<bool()> targetReached);
    void cancel();
    bool active() const { return phase != Phase::Idle; }
    int completed() const { return completedCount; }
    static bool test();
private:
    struct Surface;
    enum class Phase { Idle, Preparing, Waiting, Animating };
    void tick();
    void beginAnimation();
    void finish(bool completed);
    Phase phase = Phase::Idle;
    QTimer poll;
    QElapsedTimer clock;
    QEasingCurve easing;
    std::vector<std::unique_ptr<Surface>> surfaces;
    std::function<void()> switchDesktop;
    std::function<bool()> targetReached;
    qint64 confirmedAt = -1;
    int direction = 1;
    int completedCount = 0;
};
