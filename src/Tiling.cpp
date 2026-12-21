#include "Tiling.h"
#include <QSettings>
#include <QEventLoop>
#include <QCoreApplication>
#include <QtMath>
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

// Split at integer boundaries so the final cell receives any rounding remainder.
QList<QRect> arrange(QRect area, int count, int mode, int gap) {
    QList<QRect> result;
    if (count < 1) return result;
    area.adjust(gap,gap,-gap,-gap);
    if (mode == 0 && count > 1) {
        const int first = (area.width()-gap)*(count == 2 ? 52 : 56)/100;
        result << QRect(area.topLeft(),QSize(first,area.height()));
        area.adjust(first+gap,0,0,0);
        --count;
    }
    const int columns = mode == 0 ? 1 : mode == 1 ? qCeil(qSqrt(double(count))) : count;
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
        mode = qBound(0,settings().value("layout",0).toInt(),2);
        padding = qBound(0,settings().value("gap",12).toInt(),32);
        automatic = settings().value("auto",false).toBool();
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
void Tiling::schedule() { if (automatic && !suspended && !demo) settle.start(); }
void Tiling::setEnabled(bool value) {
    if (demo || automatic == value) return;
    automatic=value;
    settings().setValue("auto",value);
    if (automatic) schedule(); else restore();
    emit changed();
}
void Tiling::setLayout(int value) {
    if (demo) return;
    mode=qBound(0,value,2);
    settings().setValue("layout",mode);
    schedule();
    emit changed();
}
void Tiling::setGap(int value) {
    if (demo) return;
    padding=qBound(0,value,32);
    settings().setValue("gap",padding);
    schedule();
    emit changed();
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
    for (auto w : windows) {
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
        if (!excluded.contains(w) && !cloaked && !IsIconic(w) && IsWindowVisible(w)) active << w;
    }
    int gap=MulDiv(padding,dpi,96);
    auto cells=arrange(work,int(active.size()),mode,gap);
    if (std::any_of(cells.cbegin(),cells.cend(),[](const QRect &cell) {
            return cell.width()<220 || cell.height()<120;
        })) cells=arrange(work,int(active.size()),1,gap);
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
}
bool Tiling::test() {
    const QRect area(52,0,1868,1022);
    for (int layout=0;layout<3;layout++) for(int count=1;count<10;count++) for(int gap : {0,12,32}) {
        const auto cells=arrange(area,count,layout,gap);
        if (cells.size()!=count) return false;
        for(int i=0;i<count;i++) {
            if (!cells[i].isValid() || !area.contains(cells[i])) return false;
            for(int j=0;j<i;j++) if(cells[i].intersects(cells[j])) return false;
        }
    }
    // Exercise the real debounced path exclusively with our own temporary windows.
    struct Fixtures {
        QList<HWND> windows;
        ~Fixtures() { for (auto w : windows) DestroyWindow(w); }
    } fixtures;
    Tiling tiles(true);
    tiles.demo=false;
    tiles.automatic=true;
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
    ShowWindow(windows[2],SW_MINIMIZE);
    tiles.update(windows);
    wait();
    if (!IsIconic(windows[2]) || rect(windows[0])==first) return false;
    tiles.toggle(windows[1]);
    wait();
    if (rect(windows[1])!=initial[1] || rect(windows[0]).width()<=first.width()) return false;
    tiles.restore();
    wait();
    return rect(windows[0])==initial[0] && IsIconic(windows[2]);
}
