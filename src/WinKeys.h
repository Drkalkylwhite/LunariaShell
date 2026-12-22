#pragma once
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <atomic>
#include <functional>
#include <thread>
#include <windows.h>

// Remapping of standard Windows "Win" shortcuts onto LunariaShell panels.
//
// Design:
//  * A WH_KEYBOARD_LL hook runs on its own thread with a private message loop, so the hook
//    callback is never blocked by the Qt GUI thread. The callback only reads atomics and posts
//    a queued call to the GUI thread (no input is stored or logged).
//  * Only the assigned combinations are swallowed. Everything else (Win+L/E/D/R/X/I,
//    Ctrl+Alt+Del, Win+Shift+S, ...) is passed through untouched.
//  * Because Windows opens Start on a lone Win release, a harmless "unassigned" key is injected
//    before the Win key-up whenever Lunaria consumed the chord. That is the same technique used
//    by AutoHotkey / PowerToys.
//  * The hook is removed on exit; the OS removes it automatically if the process dies. A heartbeat
//    makes the hook pass everything through if the GUI thread stops responding.
namespace winkeys {

constexpr int kRules = 5;
struct RuleDef { const char *id; const char *name; const char *page; int defaultVk; };
extern const RuleDef kDefs[kRules];
constexpr uint32_t kOn = 0x10000;
inline uint32_t pack(bool on, int vk) { return (on ? kOn : 0u) | uint32_t(vk & 0xFFFF); }

// State shared between the GUI thread (writers) and the hook thread (reader). Lock-free.
struct Shared {
    std::atomic<bool> master{true};
    std::atomic<bool> suspended{false};   // fullscreen application in the foreground
    std::atomic<int> capture{-1};         // rule index being re-assigned, or -1
    std::atomic<qint64> beat{0};          // GUI heartbeat (GetTickCount64)
    std::atomic<uint32_t> rule[kRules];
    Shared() { for (auto &r : rule) r = 0; }
};
Shared &shared();

struct Decision {
    bool swallow = false;     // eat this key event
    bool injectMask = false;  // inject the neutral key before letting a Win key-up through
    int fire = -1;            // rule index to trigger
    int captured = -2;        // capture result: -2 none, 0 = Win alone, otherwise vk
};

// Pure state machine, independent of the hook so it can be tested deterministically.
class Engine {
public:
    explicit Engine(Shared &shared);
    Decision key(unsigned vk, bool down, qint64 now);
    void reset();
    std::function<bool(unsigned)> physicalDown;   // GetAsyncKeyState by default
private:
    bool active(qint64 now) const;
    int findRule(unsigned vk) const;
    bool physical(unsigned vk) const;
    Shared &s;
    unsigned winMask = 0;
    bool chordUsed = false, swallowedInChord = false;
    bool swallowed[256]{};
};

bool bindable(int vk);
bool reserved(int vk);
QString label(int vk);
}

class WinKeys final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool fullscreenPassthrough READ fullscreenPassthrough WRITE setFullscreenPassthrough NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(int capturing READ capturing NOTIFY captureChanged)
    Q_PROPERTY(QVariantList rules READ rules NOTIFY changed)
public:
    explicit WinKeys(bool demo, QObject *parent = nullptr);
    ~WinKeys() override;

    bool enabled() const { return on; }
    bool fullscreenPassthrough() const { return passthrough; }
    bool running() const { return hookThread.joinable(); }
    int capturing() const { return captureId; }
    QVariantList rules() const;
    void setEnabled(bool value);
    void setFullscreenPassthrough(bool value);
    void setFullscreenProbe(std::function<bool()> probe) { fullscreen = std::move(probe); }

    Q_INVOKABLE void setRuleEnabled(int id, bool value);
    Q_INVOKABLE QString setRuleKey(int id, int vk);
    Q_INVOKABLE QString resetRule(int id);
    Q_INVOKABLE void resetAll();
    Q_INVOKABLE void beginCapture(int id);
    Q_INVOKABLE void cancelCapture();

    bool start();
    void stop();
    static void emergencyStop();
    static bool test();
    // Opt-in self test that injects real key events through the real hook (--winkeys-test).
    static int liveTest();
signals:
    void changed();
    void captureChanged();
    void captureResult(QString message);
    void triggered(QString page);
private:
    void load();
    void save() const;
    void sync();
    void tick();
    void onCaptured(int vk);
    void finishCapture(const QString &message);
    bool demo, on = true, passthrough = true;
    int captureId = -1;
    int vks[winkeys::kRules]{};
    bool enabledRule[winkeys::kRules]{};
    std::thread hookThread;
    DWORD hookThreadId = 0;
    QTimer heartbeat, captureTimeout;
    std::function<bool()> fullscreen;
    friend struct HookAccess;
};
