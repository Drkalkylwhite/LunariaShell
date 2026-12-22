#include "WinKeys.h"
#include <QCoreApplication>
#include <QDebug>
#include <QEventLoop>
#include <QMetaObject>
#include <QPair>
#include <QSet>
#include <QSettings>
#include <future>
#include <memory>

namespace winkeys {
const RuleDef kDefs[kRules] = {
    {"launcher", "Нижняя панель приложений Lunaria", "dock-toggle", 0},
    {"search", "Поиск Lunaria", "apps", 'S'},
    {"overview", "Обзор окон и рабочих столов", "windows", VK_TAB},
    {"quick", "Быстрые настройки", "controls", 'A'},
    {"notifications", "Центр уведомлений", "notifications", 'N'},
};

Shared &shared() {
    static Shared instance;
    return instance;
}

bool bindable(int vk) {
    return (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || vk == VK_TAB || vk == VK_SPACE ||
           (vk >= VK_F1 && vk <= VK_F24);
}

// Combinations that must always keep their standard Windows behaviour.
bool reserved(int vk) {
    return vk == 'L' || vk == 'D' || vk == 'E' || vk == 'R' || vk == 'X' || vk == 'I';
}

QString label(int vk) {
    if (vk == 0) return QStringLiteral("Win");
    QString key;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) key = QChar(vk);
    else if (vk == VK_TAB) key = QStringLiteral("Tab");
    else if (vk == VK_SPACE) key = QStringLiteral("Space");
    else if (vk >= VK_F1 && vk <= VK_F24) key = QStringLiteral("F") + QString::number(vk - VK_F1 + 1);
    else key = QStringLiteral("?");
    return QStringLiteral("Win+") + key;
}

Engine::Engine(Shared &shared) : s(shared) {}

void Engine::reset() {
    winMask = 0;
    chordUsed = swallowedInChord = false;
    for (auto &b : swallowed) b = false;
}

bool Engine::physical(unsigned vk) const {
    if (physicalDown) return physicalDown(vk);
    return (GetAsyncKeyState(int(vk)) & 0x8000) != 0;
}

bool Engine::active(qint64 now) const {
    // The heartbeat guards against a hung GUI thread: without it Lunaria could never answer,
    // so the standard Windows behaviour must come back.
    return s.master.load() && !s.suspended.load() && (now - s.beat.load()) <= 3000;
}

int Engine::findRule(unsigned vk) const {
    for (int i = 0; i < kRules; ++i) {
        const auto v = s.rule[i].load();
        if ((v & kOn) && (v & 0xFFFF) == vk && vk != 0) return i;
    }
    return -1;
}

Decision Engine::key(unsigned vk, bool down, qint64 now) {
    Decision d;
    if (vk == VK_LWIN || vk == VK_RWIN) {
        const unsigned bit = vk == VK_LWIN ? 1u : 2u;
        if (down) {
            if (!(winMask & bit)) {            // ignore auto-repeat of a held Win key
                if (!winMask) chordUsed = swallowedInChord = false;
                winMask |= bit;
            }
            return d;
        }
        if (!(winMask & bit)) return d;
        winMask &= ~bit;
        if (winMask) return d;                 // the other Win key is still held
        if (swallowedInChord) {
            d.injectMask = true;               // Windows saw a lone Win: stop Start from opening
        } else if (!chordUsed) {               // a clean, single tap of Win
            if (s.capture.load() >= 0) {
                s.capture.store(-1);
                d.captured = 0;
                d.injectMask = true;
            } else if (active(now)) {
                for (int i = 0; i < kRules; ++i) {
                    const auto v = s.rule[i].load();
                    if ((v & kOn) && (v & 0xFFFF) == 0) {
                        d.fire = i;
                        d.injectMask = true;
                        break;
                    }
                }
            }
        }
        chordUsed = swallowedInChord = false;
        return d;
    }

    if (vk >= 256) return d;
    // Modifier keys count as "something else was pressed with Win".
    const bool modifier = vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_CONTROL ||
                          vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU;
    if (down) {
        if (swallowed[vk]) { d.swallow = true; return d; }   // auto-repeat of a consumed key
        if (!winMask) return d;
        // Recover from a missed Win key-up (lock screen, desktop switch, UAC).
        unsigned alive = 0;
        if ((winMask & 1) && physical(VK_LWIN)) alive |= 1;
        if ((winMask & 2) && physical(VK_RWIN)) alive |= 2;
        if (alive != winMask) {
            winMask = alive;
            if (!winMask) { chordUsed = swallowedInChord = false; return d; }
        }
        chordUsed = true;
        if (modifier) return d;
        if (physical(VK_SHIFT) || physical(VK_CONTROL) || physical(VK_MENU)) return d;   // Win+Shift+S etc.
        if (s.capture.load() >= 0 && bindable(int(vk))) {
            s.capture.store(-1);
            swallowed[vk] = true;
            swallowedInChord = true;
            d.swallow = true;
            d.captured = int(vk);
            return d;
        }
        if (!active(now)) return d;
        const int rule = findRule(vk);
        if (rule < 0) return d;
        swallowed[vk] = true;
        swallowedInChord = true;
        d.swallow = true;
        d.fire = rule;
        return d;
    }
    if (swallowed[vk]) {
        swallowed[vk] = false;
        d.swallow = true;
    }
    return d;
}
}

using namespace winkeys;

namespace {
constexpr ULONG_PTR kMarker = 0x4C554E41;   // "LUNA": events injected by this hook
Engine *gEngine = nullptr;
WinKeys *gOwner = nullptr;
}

struct HookAccess {
    static void captured(WinKeys *w, int vk) { w->onCaptured(vk); }
};

namespace {
void injectMask() {
    INPUT in[2]{};
    for (int i = 0; i < 2; ++i) {
        in[i].type = INPUT_KEYBOARD;
        in[i].ki.wVk = 0xE8;                       // unassigned virtual key
        in[i].ki.dwFlags = i ? KEYEVENTF_KEYUP : 0;
        in[i].ki.dwExtraInfo = kMarker;
    }
    SendInput(2, in, sizeof(INPUT));
}

LRESULT CALLBACK hookProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && gEngine && gOwner) {
        const auto *k = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lp);
        if (k->dwExtraInfo != kMarker) {
            const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
            const bool up = wp == WM_KEYUP || wp == WM_SYSKEYUP;
            if (down || up) {
                const auto d = gEngine->key(k->vkCode, down, qint64(GetTickCount64()));
                if (d.injectMask) injectMask();
                auto *owner = gOwner;
                if (d.fire >= 0) {
                    const QString page = QString::fromLatin1(kDefs[d.fire].page);
                    QMetaObject::invokeMethod(owner, [owner, page] { emit owner->triggered(page); },
                                              Qt::QueuedConnection);
                }
                if (d.captured != -2) {
                    const int vk = d.captured;
                    QMetaObject::invokeMethod(owner, [owner, vk] { HookAccess::captured(owner, vk); },
                                              Qt::QueuedConnection);
                }
                if (d.swallow) return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

QSettings openPrefs() {
    return QSettings(QSettings::IniFormat, QSettings::UserScope, "CaelestiaWin", "Shell");
}
}

WinKeys::WinKeys(bool preview, QObject *parent) : QObject(parent), demo(preview) {
    for (int i = 0; i < kRules; ++i) {
        vks[i] = kDefs[i].defaultVk;
        enabledRule[i] = true;
    }
    if (!demo) load();
    sync();
    heartbeat.setInterval(400);
    connect(&heartbeat, &QTimer::timeout, this, &WinKeys::tick);
    captureTimeout.setSingleShot(true);
    captureTimeout.setInterval(10000);
    connect(&captureTimeout, &QTimer::timeout, this, [this] { finishCapture(QStringLiteral("Время ожидания истекло")); });
}

WinKeys::~WinKeys() { stop(); }

void WinKeys::load() {
    auto prefs = openPrefs();
    prefs.beginGroup("winkeys");
    on = prefs.value("enabled", true).toBool();
    passthrough = prefs.value("fullscreenPassthrough", true).toBool();
    for (int i = 0; i < kRules; ++i) {
        const QString base = QString::fromLatin1(kDefs[i].id);
        if (prefs.contains(base + "/vk")) {
            const int v = prefs.value(base + "/vk").toInt();
            if (v == 0 || (bindable(v) && !reserved(v))) vks[i] = v;
        }
        enabledRule[i] = prefs.value(base + "/enabled", true).toBool();
    }
    for (int i = 0; i < kRules; ++i)
        for (int j = 0; j < i; ++j)
            if (vks[i] == vks[j]) {
                vks[i] = kDefs[i].defaultVk;
                if (vks[i] == vks[j]) enabledRule[i] = false;
            }
}

void WinKeys::save() const {
    if (demo) return;
    auto prefs = openPrefs();
    prefs.beginGroup("winkeys");
    prefs.setValue("enabled", on);
    prefs.setValue("fullscreenPassthrough", passthrough);
    for (int i = 0; i < kRules; ++i) {
        const QString base = QString::fromLatin1(kDefs[i].id);
        prefs.setValue(base + "/vk", vks[i]);
        prefs.setValue(base + "/enabled", enabledRule[i]);
    }
}

void WinKeys::sync() {
    auto &s = shared();
    s.master.store(on);
    for (int i = 0; i < kRules; ++i) s.rule[i].store(pack(enabledRule[i], vks[i]));
}

QVariantList WinKeys::rules() const {
    QVariantList out;
    for (int i = 0; i < kRules; ++i)
        out << QVariantMap{{"id", i},
                           {"key", QString::fromLatin1(kDefs[i].id)},
                           {"name", QString::fromUtf8(kDefs[i].name)},
                           {"page", QString::fromLatin1(kDefs[i].page)},
                           {"vk", vks[i]},
                           {"enabled", enabledRule[i]},
                           {"label", label(vks[i])},
                           {"defaultLabel", label(kDefs[i].defaultVk)},
                           {"modified", vks[i] != kDefs[i].defaultVk},
                           {"capturing", captureId == i}};
    return out;
}

void WinKeys::setEnabled(bool value) {
    if (on == value) return;
    on = value;
    if (!on) cancelCapture();
    save();
    sync();
    if (!demo) {
        if (on) start(); else stop();
    }
    emit changed();
}

void WinKeys::setFullscreenPassthrough(bool value) {
    if (passthrough == value) return;
    passthrough = value;
    save();
    if (!passthrough) shared().suspended.store(false);
    emit changed();
}

void WinKeys::setRuleEnabled(int id, bool value) {
    if (id < 0 || id >= kRules || enabledRule[id] == value) return;
    enabledRule[id] = value;
    save();
    sync();
    emit changed();
}

QString WinKeys::setRuleKey(int id, int vk) {
    if (id < 0 || id >= kRules) return QStringLiteral("Нет такой команды");
    if (vk != 0 && !bindable(vk)) return QStringLiteral("Используйте букву A-Z, цифру, Tab, пробел или F1-F24");
    if (reserved(vk)) return label(vk) + QStringLiteral(" зарезервировано Windows и не переназначается");
    for (int i = 0; i < kRules; ++i)
        if (i != id && vks[i] == vk) return QStringLiteral("Уже назначено: ") + QString::fromUtf8(kDefs[i].name);
    vks[id] = vk;
    save();
    sync();
    emit changed();
    return {};
}

QString WinKeys::resetRule(int id) {
    if (id < 0 || id >= kRules) return QStringLiteral("Нет такой команды");
    const QString error = setRuleKey(id, kDefs[id].defaultVk);
    if (error.isEmpty()) setRuleEnabled(id, true);
    return error;
}

void WinKeys::resetAll() {
    for (int i = 0; i < kRules; ++i) {
        vks[i] = kDefs[i].defaultVk;
        enabledRule[i] = true;
    }
    save();
    sync();
    emit changed();
}

void WinKeys::beginCapture(int id) {
    if (id < 0 || id >= kRules) return;
    if (captureId == id) { cancelCapture(); return; }
    if (!on || (!demo && !running())) {
        emit captureResult(QStringLiteral("Перехват клавиши Win выключен"));
        return;
    }
    captureId = id;
    shared().capture.store(id);
    captureTimeout.start();
    emit captureChanged();
    emit changed();
}

void WinKeys::cancelCapture() {
    if (captureId < 0) return;
    finishCapture({});
}

void WinKeys::finishCapture(const QString &message) {
    shared().capture.store(-1);
    captureTimeout.stop();
    captureId = -1;
    emit captureChanged();
    emit changed();
    if (!message.isEmpty()) emit captureResult(message);
}

void WinKeys::onCaptured(int vk) {
    const int id = captureId;
    if (id < 0) return;
    const QString error = setRuleKey(id, vk);
    finishCapture(error);
    if (error.isEmpty()) emit captureResult({});
}

void WinKeys::tick() {
    auto &s = shared();
    s.beat.store(qint64(GetTickCount64()));
    s.suspended.store(passthrough && fullscreen ? fullscreen() : false);
}

bool WinKeys::start() {
    if (hookThread.joinable()) return true;
    sync();
    auto &s = shared();
    s.beat.store(qint64(GetTickCount64()));
    s.suspended.store(false);
    s.capture.store(-1);
    delete gEngine;
    gEngine = new Engine(s);
    gOwner = this;
    auto ready = std::make_shared<std::promise<bool>>();
    auto result = ready->get_future();
    hookThread = std::thread([this, ready] {
        MSG msg;
        PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);   // create the thread's message queue
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, hookProc, GetModuleHandleW(nullptr), 0);
        hookThreadId = GetCurrentThreadId();
        ready->set_value(hook != nullptr);
        if (!hook) return;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {}               // hook callbacks run inside GetMessage
        UnhookWindowsHookEx(hook);
    });
    if (!result.get()) {
        hookThread.join();
        delete gEngine;
        gEngine = nullptr;
        gOwner = nullptr;
        qWarning() << "WinKeys: keyboard hook unavailable";
        return false;
    }
    heartbeat.start();
    emit changed();
    return true;
}

void WinKeys::stop() {
    if (!hookThread.joinable()) return;
    heartbeat.stop();
    shared().suspended.store(false);
    shared().capture.store(-1);
    PostThreadMessageW(hookThreadId, WM_QUIT, 0, 0);
    hookThread.join();
    delete gEngine;
    gEngine = nullptr;
    gOwner = nullptr;
    hookThreadId = 0;
    captureId = -1;
    emit changed();
}

void WinKeys::emergencyStop() {
    // Safe from a crash handler: only flips an atomic read by the hook thread.
    shared().master.store(false);
}

bool WinKeys::test() {
    // ---- state machine ----
    Shared sh;
    sh.beat.store(1000);
    for (int i = 0; i < kRules; ++i) sh.rule[i].store(pack(true, kDefs[i].defaultVk));
    QSet<unsigned> held;
    Engine e(sh);
    e.physicalDown = [&](unsigned v) {
        // Same semantics as GetAsyncKeyState: the generic modifier VKs cover left and right keys.
        if (v == VK_SHIFT) return held.contains(VK_LSHIFT) || held.contains(VK_RSHIFT);
        if (v == VK_CONTROL) return held.contains(VK_LCONTROL) || held.contains(VK_RCONTROL);
        if (v == VK_MENU) return held.contains(VK_LMENU) || held.contains(VK_RMENU);
        return held.contains(v);
    };
    qint64 now = 1500;
    auto ev = [&](unsigned vk, bool down) {
        if (down) held.insert(vk); else held.remove(vk);
        return e.key(vk, down, now);
    };
    constexpr unsigned L = VK_LWIN, R = VK_RWIN;

    // Win alone (left and right), with auto-repeat.
    auto d = ev(L, true);
    if (d.swallow || d.fire != -1) return false;
    ev(L, true); ev(L, true);
    d = ev(L, false);
    if (d.fire != 0 || !d.injectMask || d.swallow) return false;
    ev(R, true);
    d = ev(R, false);
    if (d.fire != 0 || !d.injectMask) return false;

    // Win+S: key consumed, repeats and release swallowed, mask injected on Win release.
    ev(L, true);
    d = ev('S', true);
    if (!d.swallow || d.fire != 1) return false;
    d = ev('S', true);
    if (!d.swallow || d.fire != -1) return false;
    d = ev('S', false);
    if (!d.swallow) return false;
    d = ev(L, false);
    if (d.fire != -1 || !d.injectMask || d.swallow) return false;

    // Win+Tab, Win+A, Win+N.
    const QList<QPair<unsigned, int>> chords{{VK_TAB, 2}, {'A', 3}, {'N', 4}};
    for (const auto &c : chords) {
        ev(L, true);
        d = ev(c.first, true);
        if (!d.swallow || d.fire != c.second) return false;
        ev(c.first, false);
        d = ev(L, false);
        if (!d.injectMask || d.fire != -1) return false;
    }

    // Standard combinations stay untouched and never open the launcher.
    for (unsigned vk : {unsigned('E'), unsigned('L'), unsigned('D'), unsigned('R'), unsigned(VK_LEFT)}) {
        ev(L, true);
        d = ev(vk, true);
        if (d.swallow || d.fire != -1) return false;
        d = ev(vk, false);
        if (d.swallow) return false;
        d = ev(L, false);
        if (d.fire != -1 || d.injectMask) return false;
    }

    // Win+Shift+S (Windows snipping) must pass through.
    ev(L, true);
    ev(VK_LSHIFT, true);
    d = ev('S', true);
    if (d.swallow || d.fire != -1) return false;
    ev('S', false);
    ev(VK_LSHIFT, false);
    d = ev(L, false);
    if (d.fire != -1 || d.injectMask) return false;

    // A key consumed under Win keeps being swallowed until it is released, even after Win.
    ev(L, true);
    ev('S', true);
    ev(L, false);
    d = ev('S', true);
    if (!d.swallow) return false;
    d = ev('S', false);
    if (!d.swallow) return false;
    d = ev('S', true);
    if (d.swallow) return false;       // plain typing is never swallowed
    ev('S', false);

    // Both Win keys: only the last release counts.
    ev(L, true); ev(R, true);
    d = ev(L, false);
    if (d.fire != -1) return false;
    d = ev(R, false);
    if (d.fire != 0) return false;

    // Disabled master / fullscreen suspension / stale heartbeat / disabled rule.
    sh.master.store(false);
    ev(L, true);
    d = ev('S', true);
    if (d.swallow || d.fire != -1) return false;
    ev('S', false);
    d = ev(L, false);
    if (d.fire != -1 || d.injectMask) return false;
    sh.master.store(true);
    sh.suspended.store(true);
    ev(L, true);
    d = ev(VK_TAB, true);
    if (d.swallow) return false;
    ev(VK_TAB, false);
    d = ev(L, false);
    if (d.fire != -1 || d.injectMask) return false;
    sh.suspended.store(false);
    now = 1000 + 3500;
    ev(L, true);
    d = ev('N', true);
    if (d.swallow || d.fire != -1) return false;
    ev('N', false);
    ev(L, false);
    now = 1500;
    sh.rule[1].store(pack(false, 'S'));
    ev(L, true);
    d = ev('S', true);
    if (d.swallow) return false;
    ev('S', false);
    ev(L, false);
    sh.rule[1].store(pack(true, 'Q'));          // remapped: Win+Q instead of Win+S
    ev(L, true);
    d = ev('S', true);
    if (d.swallow) return false;
    ev('S', false);
    d = ev('Q', true);
    if (!d.swallow || d.fire != 1) return false;
    ev('Q', false);
    ev(L, false);
    sh.rule[0].store(pack(false, 0));           // Win alone disabled: Start menu keeps working
    ev(L, true);
    d = ev(L, false);
    if (d.fire != -1 || d.injectMask) return false;
    sh.rule[0].store(pack(true, 0));
    sh.rule[1].store(pack(true, 'S'));

    // Missed Win release (e.g. Win+L lock screen): typing afterwards must not look like a chord.
    ev(L, true);
    held.remove(L);                              // key-up never reached the hook
    d = e.key('S', true, now);
    if (d.swallow || d.fire != -1) return false;
    e.key('S', false, now);

    // Capture of a new key and of Win alone.
    sh.capture.store(2);
    ev(L, true);
    d = ev('K', true);
    if (!d.swallow || d.captured != 'K' || sh.capture.load() != -1) return false;
    ev('K', false);
    d = ev(L, false);
    if (!d.injectMask) return false;
    sh.capture.store(0);
    ev(L, true);
    d = ev(L, false);
    if (d.captured != 0 || !d.injectMask) return false;

    // ---- rule management ----
    WinKeys keys(true);
    if (!keys.setRuleKey(1, 'L').contains(QStringLiteral("зарезервировано"))) return false;
    if (keys.setRuleKey(1, VK_LEFT).isEmpty()) return false;
    if (keys.setRuleKey(1, 'N').isEmpty()) return false;          // Win+N belongs to notifications
    if (!keys.setRuleKey(1, 'Q').isEmpty() || label(keys.rules().at(1).toMap()["vk"].toInt()) != "Win+Q") return false;
    if (!keys.resetRule(1).isEmpty() || keys.rules().at(1).toMap()["vk"].toInt() != 'S') return false;
    if (label(0) != "Win" || label(VK_TAB) != "Win+Tab" || label(VK_F5) != "Win+F5") return false;
    keys.setRuleEnabled(2, false);
    if (keys.rules().at(2).toMap()["enabled"].toBool() ||
        (shared().rule[2].load() & kOn)) return false;
    keys.resetAll();
    return (shared().rule[2].load() & kOn) != 0 && (shared().rule[0].load() & 0xFFFF) == 0;
}

int WinKeys::liveTest() {
    // A probe hook installed first sees only what the Lunaria hook lets through.
    static QList<QPair<unsigned, bool>> seen;
    seen.clear();
    HHOOK probe = SetWindowsHookExW(WH_KEYBOARD_LL, [](int code, WPARAM wp, LPARAM lp) -> LRESULT {
        if (code == HC_ACTION) {
            const auto *k = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lp);
            seen.append({k->vkCode, wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN});
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }, GetModuleHandleW(nullptr), 0);
    if (!probe) return 1;
    int result = 0;
    {
        WinKeys keys(true);
        keys.resetAll();
        QStringList pages;
        connect(&keys, &WinKeys::triggered, &keys, [&](const QString &page) { pages << page; });
        if (!keys.start()) { UnhookWindowsHookEx(probe); return 2; }
        auto pump = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto send = [&](WORD vk, bool down) {
            INPUT in{};
            in.type = INPUT_KEYBOARD;
            in.ki.wVk = vk;
            in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
            SendInput(1, &in, sizeof(in));
            pump(15);
        };
        auto chord = [&](WORD key) {
            seen.clear();
            send(VK_LWIN, true); send(key, true); send(key, false); send(VK_LWIN, false);
            pump(120);
        };
        auto sawKey = [&](unsigned vk) {
            for (const auto &e : std::as_const(seen)) if (e.first == vk) return true;
            return false;
        };
        auto maskBeforeWinUp = [&] {
            int mask = -1, winUp = -1;
            for (int i = 0; i < seen.size(); ++i) {
                if (seen[i].first == 0xE8 && mask < 0) mask = i;
                if (seen[i].first == VK_LWIN && !seen[i].second) winUp = i;
            }
            return mask >= 0 && winUp > mask;
        };
        chord('S');
        {
            QStringList trace;
            for (const auto &e : std::as_const(seen)) trace << QString::asprintf("%02X%s", e.first, e.second ? "v" : "^");
            qInfo() << "Live Win+S" << pages << "probe saw" << trace << "hook running" << keys.running();
        }
        if (pages != QStringList{"apps"} || sawKey('S') || !maskBeforeWinUp()) result = 3;
        pages.clear();
        if (!result) {
            chord(VK_TAB);
            if (pages != QStringList{"windows"} || sawKey(VK_TAB) || !maskBeforeWinUp()) result = 4;
        }
        pages.clear();
        if (!result) {
            chord('A');
            if (pages != QStringList{"controls"} || sawKey('A')) result = 5;
        }
        pages.clear();
        if (!result) {
            chord('N');
            if (pages != QStringList{"notifications"} || sawKey('N')) result = 6;
        }
        pages.clear();
        if (!result) {                                  // Win alone
            seen.clear();
            send(VK_LWIN, true); send(VK_LWIN, false);
            pump(120);
            if (pages != QStringList{"dock-toggle"} || !maskBeforeWinUp()) result = 7;
        }
        pages.clear();
        if (!result) {                                  // unassigned combination must pass through
            chord(VK_F12);
            if (!pages.isEmpty() || !sawKey(VK_F12)) result = 8;
        }
        keys.stop();
        if (!result) {                                  // after stop() everything is passed through
            pages.clear();
            chord('S');
            if (!pages.isEmpty() || !sawKey('S')) result = 9;
        }
    }
    UnhookWindowsHookEx(probe);
    return result;
}
