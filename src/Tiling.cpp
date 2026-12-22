#include "Tiling.h"
#include <QSettings>
#include <QEventLoop>
#include <QCoreApplication>
#include <QFileInfo>
#include <QtMath>
#include <algorithm>
#include <dwmapi.h>

namespace {
QSettings settings() {
    return QSettings(QSettings::IniFormat,QSettings::UserScope,"CaelestiaWin","Layout");
}

DWORD owner(HWND w) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w,&pid);
    return pid;
}

QString windowExeName(HWND w) {
    DWORD pid = owner(w);
    if (!pid) return {};
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return {};
    wchar_t path[MAX_PATH * 4]{};
    DWORD len = MAX_PATH * 4;
    QString exe;
    if (QueryFullProcessImageNameW(proc, 0, path, &len))
        exe = QFileInfo(QString::fromWCharArray(path)).fileName();
    CloseHandle(proc);
    return exe;
}

QString windowTitle(HWND w) {
    wchar_t buf[256]{};
    GetWindowTextW(w, buf, 256);
    return QString::fromWCharArray(buf).trimmed();
}

// Split at integer boundaries so the final cell receives any rounding remainder.
// Modes: 0=Master/Stack, 1=Grid, 2=Columns, 3=Dwindle (Hyprland BSP), 4=Monocle
QList<QRect> arrange(QRect area, int count, int mode, int gap, double ratio = 0.55) {
    QList<QRect> result;
    if (count < 1) return result;
    area.adjust(gap,gap,-gap,-gap);
    if (!area.isValid()) return result;

    if (mode == Tiling::Monocle) {
        for (int i = 0; i < count; ++i) result << area;
        return result;
    }

    if (mode == Tiling::Dwindle) {
        QRect rem = area;
        const double r = qBound(0.30, ratio, 0.75);
        for (int i = 0; i < count; ++i) {
            if (i == count - 1) {
                result << rem;
                break;
            }
            bool splitHoriz = (i % 2 == 0) ? (rem.width() >= rem.height()) : (rem.width() > rem.height() * 1.4);
            if (splitHoriz && rem.width() <= gap + 2) splitHoriz = false;
            else if (!splitHoriz && rem.height() <= gap + 2) splitHoriz = true;
            if (splitHoriz) {
                const int avail = rem.width() - gap;
                const int w = qBound(1, int(std::lround(avail * r)), qMax(1, avail - 1));
                result << QRect(rem.left(), rem.top(), w, rem.height());
                rem.adjust(w + gap, 0, 0, 0);
            } else {
                const int avail = rem.height() - gap;
                const int h = qBound(1, int(std::lround(avail * r)), qMax(1, avail - 1));
                result << QRect(rem.left(), rem.top(), rem.width(), h);
                rem.adjust(0, h + gap, 0, 0);
            }
        }
        return result;
    }

    if (mode == Tiling::MasterStack && count > 1) {
        const double r = qBound(0.30, ratio, 0.75);
        const int first = int(std::lround((area.width() - gap) * r));
        result << QRect(area.topLeft(),QSize(first,area.height()));
        area.adjust(first+gap,0,0,0);
        --count;
    }
    const int columns = mode == Tiling::MasterStack ? 1 : mode == Tiling::Grid ? qCeil(qSqrt(double(count))) : count;
    const int rows = (count+columns-1)/columns;
    for (int i=0;i<count;++i) {
        int row=i/columns, col=i%columns, n=qMin(columns,count-row*columns);
        int x=col*(area.width()+gap)/n, y=row*(area.height()+gap)/rows;
        int right=(col+1)*(area.width()+gap)/n-gap;
        int bottom=(row+1)*(area.height()+gap)/rows-gap;
        result << QRect(area.left()+x,area.top()+y,right-x,bottom-y);
    }
    return result;
}
}

Tiling::Tiling(bool preview) : demo(preview) {
    if (!demo) {
        mode = qBound(0,settings().value("layout",0).toInt(),4);
        padding = qBound(0,settings().value("gap",12).toInt(),32);
        ratio = qBound(0.30,settings().value("masterRatio",0.55).toDouble(),0.75);
        automatic = settings().value("auto",false).toBool();
        loadRules();
    } else {
        appRules = {
            {QStringLiteral("CalculatorApp.exe"), QStringLiteral("float")},
            {QStringLiteral("Taskmgr.exe"), QStringLiteral("float")}
        };
    }
    settle.setSingleShot(true);
    settle.setInterval(160);
    connect(&settle,&QTimer::timeout,this,[this] {
        if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) { settle.start(); return; }
        if (automatic && !suspended) apply();
    });
    connect(qApp,&QCoreApplication::aboutToQuit,this,&Tiling::restore);
}

Tiling::~Tiling() { restore(); }

void Tiling::loadRules() {
    appRules.clear();
    auto cfg = settings();
    const int n = cfg.beginReadArray("rules");
    for (int i = 0; i < n; ++i) {
        cfg.setArrayIndex(i);
        const auto m = cfg.value("match").toString().trimmed();
        const auto a = cfg.value("action", "float").toString().trimmed();
        if (!m.isEmpty()) appRules.append({m, a});
    }
    cfg.endArray();
}

void Tiling::saveRules() {
    if (demo) return;
    auto cfg = settings();
    cfg.remove("rules");
    cfg.beginWriteArray("rules", int(appRules.size()));
    for (int i = 0; i < appRules.size(); ++i) {
        cfg.setArrayIndex(i);
        cfg.setValue("match", appRules[i].match);
        cfg.setValue("action", appRules[i].action);
    }
    cfg.endArray();
}

QVariantList Tiling::rules() const {
    QVariantList out;
    for (const auto &r : appRules)
        out << QVariantMap{{"match", r.match}, {"action", r.action}};
    return out;
}

void Tiling::addRule(const QString &match, const QString &action) {
    const auto m = match.trimmed();
    if (m.isEmpty()) return;
    const auto act = (action == "tile" || action == "ignore") ? action : QStringLiteral("float");
    for (auto &r : appRules) {
        if (r.match.compare(m, Qt::CaseInsensitive) == 0) {
            r.action = act;
            saveRules();
            schedule();
            emit changed();
            return;
        }
    }
    appRules.append({m, act});
    saveRules();
    schedule();
    emit changed();
}

void Tiling::removeRule(const QString &match) {
    const auto before = appRules.size();
    appRules.removeIf([&](const AppRule &r) { return r.match.compare(match.trimmed(), Qt::CaseInsensitive) == 0; });
    if (appRules.size() != before) {
        saveRules();
        schedule();
        emit changed();
    }
}

QString Tiling::ruleActionFor(HWND window) const {
    if (!window || appRules.isEmpty()) return {};
    const auto exe = windowExeName(window);
    const auto title = windowTitle(window);
    for (const auto &r : appRules) {
        if ((!exe.isEmpty() && exe.contains(r.match, Qt::CaseInsensitive)) ||
            (!title.isEmpty() && title.contains(r.match, Qt::CaseInsensitive)))
            return r.action;
    }
    return {};
}

bool Tiling::floating(HWND window) const {
    if (!window) return false;
    if (excluded.contains(window)) return true;
    const auto act = ruleActionFor(window);
    return act == "float" || act == "ignore";
}

void Tiling::schedule() { if (automatic && !suspended && !demo) settle.start(); }

void Tiling::setEnabled(bool value) {
    if (demo || automatic == value) return;
    automatic=value;
    settings().setValue("auto",value);
    if (automatic) schedule(); else restore();
    emit changed();
}

void Tiling::setLayout(int value) {
    mode=qBound(0,value,4);
    if (!demo) settings().setValue("layout",mode);
    schedule();
    emit changed();
}

void Tiling::setGap(int value) {
    padding=qBound(0,value,32);
    if (!demo) settings().setValue("gap",padding);
    schedule();
    emit changed();
}

void Tiling::setMasterRatio(double value) {
    ratio = qBound(0.30, std::round(value * 100.0) / 100.0, 0.75);
    if (!demo) settings().setValue("masterRatio", ratio);
    schedule();
    emit changed();
}

void Tiling::adjustMasterRatio(double delta) {
    setMasterRatio(ratio + delta);
    if (!automatic && !demo && !suspended) apply();
}

void Tiling::promoteMaster(HWND window) {
    if (demo || !window) return;
    const int idx = int(clients.indexOf(window));
    if (idx > 0) {
        clients.move(idx, 0);
        if (automatic && !suspended) apply();
        else if (!suspended) apply();
        emit changed();
    }
}

void Tiling::moveSlot(HWND window, int delta) {
    if (demo || !window) return;
    const int idx = int(clients.indexOf(window));
    const int next = qBound(0, idx + delta, int(clients.size()) - 1);
    if (idx >= 0 && next != idx) {
        clients.move(idx, next);
        if (!suspended) apply();
        emit changed();
    }
}

void Tiling::setFocused(HWND window) {
    if (focusedWindow == window) return;
    focusedWindow = window;
    if (automatic && !suspended && mode == Monocle && clients.contains(window))
        schedule();
}

void Tiling::restoreOne(HWND w) {
    if (!saved.contains(w)) return;
    auto old=saved.take(w);
    if (!IsWindow(w) || owner(w)!=old.pid) return;
    if (IsIconic(w)) {
        if (old.pos.showCmd == SW_SHOWMAXIMIZED) old.pos.flags |= WPF_RESTORETOMAXIMIZED;
        old.pos.showCmd=SW_SHOWMINNOACTIVE;
    } else if (old.pos.showCmd==SW_SHOWNORMAL) old.pos.showCmd=SW_SHOWNOACTIVATE;
    old.pos.flags |= WPF_ASYNCWINDOWPLACEMENT;
    SetWindowPlacement(w,&old.pos);
}

void Tiling::restore() {
    settle.stop();
    for (auto w : saved.keys()) restoreOne(w);
}

void Tiling::once() { if (!demo && !suspended) apply(); }

void Tiling::toggle(HWND w) {
    if (demo || !w) return;
    if (excluded.contains(w)) excluded.remove(w);
    else { excluded.insert(w); restoreOne(w); }
    schedule();
    emit changed();
}

void Tiling::update(const QList<HWND> &windows, bool fullscreen) {
    if (demo) return;
    saved.removeIf([](auto it){return !IsWindow(it.key()) || owner(it.key())!=it.value().pid;});
    excluded.removeIf([](HWND w){return !IsWindow(w);});
    const auto monitor = MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor,&info)) return;
    auto r=info.rcWork;
    QRect available(r.left,r.top,r.right-r.left,r.bottom-r.top);
    QList<HWND> next;
    // Preserve existing manual slot order for still-present windows, then append new ones.
    for (auto w : clients) {
        if (!windows.contains(w)) continue;
        const LONG_PTR style=GetWindowLongPtrW(w,GWL_STYLE);
        const LONG_PTR ex=GetWindowLongPtrW(w,GWL_EXSTYLE);
        if (!IsWindowVisible(w) || IsIconic(w) || !(style & WS_THICKFRAME) ||
            !(style & WS_CAPTION) || (style & WS_CHILD) || (ex & (WS_EX_TOPMOST|WS_EX_NOACTIVATE)) ||
            MonitorFromWindow(w,MONITOR_DEFAULTTONULL)!=monitor) continue;
        wchar_t cls[128]{};
        GetClassNameW(w,cls,128);
        if (wcscmp(cls,L"#32770")==0 || wcscmp(cls,L"Windows.UI.Core.CoreWindow")==0) continue;
        next << w;
    }
    for (auto w : windows) {
        if (next.contains(w)) continue;
        const LONG_PTR style=GetWindowLongPtrW(w,GWL_STYLE);
        const LONG_PTR ex=GetWindowLongPtrW(w,GWL_EXSTYLE);
        if (!IsWindowVisible(w) || IsIconic(w) || !(style & WS_THICKFRAME) ||
            !(style & WS_CAPTION) || (style & WS_CHILD) || (ex & (WS_EX_TOPMOST|WS_EX_NOACTIVATE)) ||
            MonitorFromWindow(w,MONITOR_DEFAULTTONULL)!=monitor) continue;
        wchar_t cls[128]{};
        GetClassNameW(w,cls,128);
        if (wcscmp(cls,L"#32770")==0 || wcscmp(cls,L"Windows.UI.Core.CoreWindow")==0) continue;
        next << w;
    }
    if (next!=clients || available!=work || suspended!=fullscreen) {
        clients=next; work=available; suspended=fullscreen;
        if (!clients.isEmpty()) dpi=int(GetDpiForWindow(clients.first()));
        schedule();
    }
}

void Tiling::apply() {
    QList<HWND> active;
    for (auto w : clients) {
        DWORD cloaked=0;
        DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
        if (!floating(w) && !cloaked && !IsIconic(w) && IsWindowVisible(w)) active << w;
    }
    if (active.isEmpty()) return;
    int gap=MulDiv(padding,dpi,96);
    auto cells=arrange(work,int(active.size()),mode,gap,ratio);
    if (mode != Monocle && std::any_of(cells.cbegin(),cells.cend(),[](const QRect &cell) {
            return cell.width()<220 || cell.height()<120;
        })) cells=arrange(work,int(active.size()),Grid,gap,ratio);
    for (int i=0;i<active.size();++i) {
        HWND w=active[i];
        WINDOWPLACEMENT pos{sizeof(pos)};
        if (!GetWindowPlacement(w,&pos)) continue;
        if (!saved.contains(w)) saved.insert(w,{pos,owner(w)});
        if (IsZoomed(w)) {
            pos.showCmd=SW_SHOWNOACTIVATE;
            pos.flags=WPF_ASYNCWINDOWPLACEMENT;
            SetWindowPlacement(w,&pos);
        }
        auto box=cells[i];
        RECT outer{}, frame{};
        if (!IsZoomed(w) && GetWindowRect(w,&outer) &&
            SUCCEEDED(DwmGetWindowAttribute(w,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame)))) {
            box.adjust(outer.left-frame.left,outer.top-frame.top,outer.right-frame.right,outer.bottom-frame.bottom);
        }
        SetWindowPos(w,nullptr,box.x(),box.y(),box.width(),box.height(),
                     SWP_NOZORDER|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
    }
    if (mode == Monocle && focusedWindow && active.contains(focusedWindow)) {
        SetWindowPos(focusedWindow, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

bool Tiling::test() {
    const QRect area(52,0,1868,1022);
    // Test MasterStack (0), Grid (1), Columns (2), Dwindle (3) for non-overlapping containment.
    for (int layout=0;layout<4;layout++) for(int count=1;count<10;count++) for(int gap : {0,12,32}) {
        const auto cells=arrange(area,count,layout,gap,0.55);
        if (cells.size()!=count) return false;
        for(int i=0;i<count;i++) {
            if (!cells[i].isValid() || !area.contains(cells[i])) return false;
            for(int j=0;j<i;j++) if(cells[i].intersects(cells[j])) return false;
        }
    }
    // Test Monocle (4): every window gets the full inner work area.
    const auto monocle = arrange(area, 4, Monocle, 12, 0.55);
    if (monocle.size() != 4 || monocle[0] != area.adjusted(12, 12, -12, -12) || monocle[0] != monocle[3]) return false;
    // Test master ratio bounds.
    const auto wide = arrange(area, 2, MasterStack, 12, 0.70);
    const auto narrow = arrange(area, 2, MasterStack, 12, 0.35);
    if (wide.size() != 2 || narrow.size() != 2 || wide[0].width() <= narrow[0].width()) return false;

    // Exercise the real debounced path exclusively with our own temporary windows.
    struct Fixtures {
        QList<HWND> windows;
        ~Fixtures() { for (auto w : windows) DestroyWindow(w); }
    } fixtures;
    Tiling tiles(true);
    tiles.demo=false;
    tiles.automatic=true;
    tiles.appRules.clear();
    tiles.settle.setInterval(30);
    auto wait=[] {
        QEventLoop loop;
        QTimer::singleShot(100,&loop,&QEventLoop::quit);
        loop.exec();
    };
    auto rect=[](HWND w) {
        RECT r{};
        GetWindowRect(w,&r);
        return QRect(r.left,r.top,r.right-r.left,r.bottom-r.top);
    };
    QList<QRect> initial;
    for (int i=0;i<3;i++) {
        auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"Caelestia layout test",
            WS_OVERLAPPEDWINDOW,80+40*i,70+30*i,400,270,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!w) return false;
        fixtures.windows << w;
        ShowWindow(w,SW_SHOWNOACTIVATE);
        initial << rect(w);
    }
    const auto windows=fixtures.windows;
    tiles.update(windows);
    wait();
    if (tiles.saved.size()!=3 || rect(windows[0])==initial[0]) return false;
    auto first=rect(windows[0]);
    auto second=rect(windows[1]);
    ShowWindow(windows[2],SW_MINIMIZE);
    tiles.update(windows);
    wait();
    if (!IsIconic(windows[2]) || rect(windows[1])==second) return false;
    tiles.toggle(windows[1]);
    wait();
    if (rect(windows[1])!=initial[1] || rect(windows[0]).width()<=first.width()) return false;
    // Test rule matching without modifying user Layout.ini
    tiles.demo = true;
    tiles.addRule("Caelestia layout test", "float");
    if (!tiles.floating(windows[0])) return false;
    tiles.removeRule("Caelestia layout test");
    if (tiles.floating(windows[0])) return false;
    tiles.demo = false;
    tiles.restore();
    wait();
    return rect(windows[0])==initial[0] && IsIconic(windows[2]);
}
