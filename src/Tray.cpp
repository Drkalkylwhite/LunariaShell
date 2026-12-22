#include "Tray.h"
#include <QImage>
#include <QBuffer>
#include <QFile>
#include <QSaveFile>
#include <QJsonDocument>
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <QtConcurrentRun>
#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <oleauto.h>

namespace {
using Microsoft::WRL::ComPtr;
using Element = ComPtr<IUIAutomationElement>;

QString property(IUIAutomationElement *item, bool name) {
    BSTR str=nullptr;
    if (name) item->get_CurrentName(&str);
    else item->get_CurrentAutomationId(&str);
    auto value=QString::fromWCharArray(str ? str : L"").simplified();
    SysFreeString(str);
    return value;
}

bool invoke(IUIAutomationElement *item) {
    ComPtr<IUIAutomationInvokePattern> command;
    return item && SUCCEEDED(item->GetCurrentPatternAs(UIA_InvokePatternId,IID_PPV_ARGS(&command))) &&
           command && SUCCEEDED(command->Invoke());
}

QList<Element> readButtons(IUIAutomation *uia, HWND host) {
    QList<Element> out;
    Element root;
    ComPtr<IUIAutomationCondition> match;
    ComPtr<IUIAutomationElementArray> found;
    VARIANT type{};
    type.vt=VT_I4; type.lVal=UIA_ButtonControlTypeId;
    if (!host || FAILED(uia->ElementFromHandle(host,&root)) || !root ||
        FAILED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId,type,&match)) ||
        FAILED(root->FindAll(TreeScope_Descendants,match.Get(),&found)) || !found) return out;
    int count=0;
    found->get_Length(&count);
    for (int i=0;i<count;++i) {
        Element item;
        if (FAILED(found->GetElement(i,&item)) || !item) continue;
        auto id=property(item.Get(),false);
        if (id=="NotifyItemIcon" || id=="SystemTrayIcon") out << item;
    }
    return out;
}

QList<Element> buttons(IUIAutomation *uia, HWND host) {
    if (!host || !IsWindowVisible(host)) return {};
    auto result = readButtons(uia, host);
    // Explorer can expose the XAML island as a separate UIA root on Windows 11.
    // Keep host for hit tests and use the bridge only for enumeration.
    if (result.isEmpty()) {
        HWND child = nullptr;
        while ((child = FindWindowExW(host, child, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr))) {
            result = readButtons(uia, child);
            if (!result.isEmpty()) break;
        }
    }
    return result;
}

HWND overflowWindow() {
    for (auto cls : {L"TopLevelWindowForOverflowXamlIsland",L"NotifyIconOverflowWindow"}) {
        HWND w=FindWindowW(cls,nullptr);
        if (w && IsWindowVisible(w)) return w;
    }
    return nullptr;
}

bool bounds(IUIAutomationElement *item,HWND host,RECT &rc,POINT &p) {
    if (FAILED(item->get_CurrentBoundingRectangle(&rc)) || IsRectEmpty(&rc)) return false;
    p={(rc.left+rc.right)/2,(rc.top+rc.bottom)/2};
    return GetAncestor(WindowFromPoint(p),GA_ROOT)==host;
}

// Only the icon-sized centre of a visible Explorer button is used, in memory.
QString picture(IUIAutomationElement *item, HWND host) {
    RECT rc{}; POINT p{};
    if (!bounds(item,host,rc,p)) return {};
    int n=qMin<int>(qMin(rc.right-rc.left,rc.bottom-rc.top),MulDiv(20,GetDpiForWindow(host),96));
    if(n<8 || n>96) return {};
    HDC screen=GetDC(nullptr), mem=CreateCompatibleDC(screen);
    HBITMAP bmp=CreateCompatibleBitmap(screen,n,n);
    auto old=SelectObject(mem,bmp);
    bool ok=BitBlt(mem,0,0,n,n,screen,p.x-n/2,p.y-n/2,SRCCOPY);
    SelectObject(mem,old);
    QImage icon=ok ? QImage::fromHBITMAP(bmp) : QImage();
    DeleteObject(bmp); DeleteDC(mem); ReleaseDC(nullptr,screen);
    if (icon.isNull()) return {};
    QByteArray bytes;
    QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
    icon.convertToFormat(QImage::Format_RGB32).save(&buffer,"PNG");
    return "data:image/png;base64,"+QString::fromLatin1(bytes.toBase64());
}

bool menu(IUIAutomationElement *item, HWND host) {
    ComPtr<IUIAutomationElement3> el;
    if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&el))) && el && el->ShowContextMenu()==S_OK) {
        Sleep(120);
        return true;
    }
    RECT rc{}; POINT point{}, before{};
    if (!bounds(item,host,rc,point) || !GetCursorPos(&before)) return false;
    if (!SetCursorPos(point.x,point.y)) return false;
    INPUT keys[2]{};
    keys[0].type=keys[1].type=INPUT_MOUSE;
    keys[0].mi.dwFlags=MOUSEEVENTF_RIGHTDOWN;
    keys[1].mi.dwFlags=MOUSEEVENTF_RIGHTUP;
    const bool success=GetAncestor(WindowFromPoint(point),GA_ROOT)==host && SendInput(2,keys,sizeof(INPUT))==2;
    Sleep(60);
    POINT now{};
    if (GetCursorPos(&now) && now.x==point.x && now.y==point.y) SetCursorPos(before.x,before.y);
    return success;
}

// Explorer exposes no automation tree while its taskbar window is hidden.
// Only lift our own guard during a user-requested tray operation.
struct TrayAccess {
    HANDLE guard=nullptr, access=nullptr;
    HWND host=nullptr;
    explicit TrayAccess(HWND hwnd) : host(hwnd) {
        if (!host) return;
        guard=OpenEventW(SYNCHRONIZE,FALSE,L"Local\\CaelestiaWin.RestoreTaskbar");
        if (!guard || WaitForSingleObject(guard,0)!=WAIT_TIMEOUT) return;
        access=CreateEventW(nullptr,TRUE,TRUE,L"Local\\CaelestiaWin.ReadTray");
        if (!access) return;
        SetEvent(access);
        Sleep(25);
        if (!IsWindowVisible(host)) {
            ShowWindowAsync(host,SW_SHOWNOACTIVATE);
            for (int i=0;i<20 && !IsWindowVisible(host);++i) Sleep(15);
            Sleep(180);
            if (!IsWindowVisible(host)) {
                ShowWindowAsync(host,SW_SHOWNOACTIVATE);
                Sleep(80);
            }
        }
    }
    ~TrayAccess() {
        if (access) {
            if (WaitForSingleObject(guard,0)==WAIT_TIMEOUT) ShowWindowAsync(host,SW_HIDE);
            CloseHandle(access);
        }
        if (guard) CloseHandle(guard);
    }
};

QVariantMap enumerate(bool expand, QVariantMap target, bool context, bool interactive) {
    const HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    struct Guard { HRESULT hr; ~Guard(){if (SUCCEEDED(hr)) CoUninitialize();} } guard{hr};
    ComPtr<IUIAutomation> uia;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&uia)))) return {};
    const HWND task=FindWindowW(L"Shell_TrayWnd",nullptr);
    if (!task) { qWarning("Shell_TrayWnd not found on current desktop"); return {}; }
    // Never reveal Explorer from a normal Lunaria tray open. The supported UIA
    // tree may be empty when Explorer is hidden, in which case retain cache.
    TrayAccess access(interactive ? task : nullptr);
    auto visible=buttons(uia.Get(),task);
    Element chevron;
    for (auto &item : visible) {
        const auto text=property(item.Get(),true).toLower();
        if (property(item.Get(),false)=="SystemTrayIcon" &&
            (text.contains("скрытые значки") || text.contains("hidden icons") || text.contains("скрытые знач"))) {
            chevron=item;
            break;
        }
    }
    HWND flyout=overflowWindow();
    bool opened=false;
    if (interactive && expand && !flyout && chevron && invoke(chevron.Get())) {
        for(int i=0;i<20 && !flyout;i++){Sleep(35); flyout=overflowWindow();}
        opened=flyout!=nullptr;
        if (opened) Sleep(230);
    }
    QVariantList result;
    for (auto host : {task,flyout}) {
        if (!host) continue;
        const bool hidden=host!=task;
        if (!target.isEmpty() && hidden!=target["hidden"].toBool()) continue;
        auto elements=hidden ? buttons(uia.Get(),host) : visible;
        QMap<QString,int> occurrences;
        for (auto &button : elements) {
            if (button.Get()==chevron.Get()) continue;
            const auto id=property(button.Get(),false);
            const auto name=property(button.Get(),true);
            if (name.isEmpty() || name.startsWith("Показать рабочий стол") || name.startsWith("Show desktop")) continue;
            // Explorer includes live values such as volume and clock time in accessible names.
            const auto identity=id=="SystemTrayIcon" ? name.section(' ',0,0) : name;
            const auto key=id+"/"+identity+"/"+QString::number(occurrences[identity]++);
            if (!target.isEmpty()) {
                if (key!=target["key"].toString()) continue;
                if (context ? menu(button.Get(),host) : invoke(button.Get()))
                    return {{"success",true}};
                break;
            }
            result << QVariantMap{{"key",key},{"title",name},{"hidden",hidden},
                                  {"image",picture(button.Get(),host)}};
        }
    }
    if (opened && overflowWindow()==flyout) invoke(chevron.Get());
    if (!target.isEmpty()) return {};
    const bool visibleKnown = !visible.isEmpty();
    const bool hiddenKnown = expand && ((visibleKnown && !chevron) || flyout!=nullptr);
    // If chevron had a flyout but UIA could not retrieve its items, don't
    // interpret failure as an empty list. Keep the last known hidden icons.
    bool sawHidden=false;
    for (const auto &row : result) sawHidden |= row.toMap()["hidden"].toBool();
    return {{"items",result}, {"visibleKnown",visibleKnown},
            {"hiddenKnown",hiddenKnown && (!flyout || sawHidden)}};
}

// Local snapshot only: keep the actual last successful icon list across an
// app restart. Never treat a cached list as a live Explorer enumeration.
QString cachePath() {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/tray-cache.json";
}
QVariantList loadCache() {
    QFile f(cachePath());
    if (!f.open(QIODevice::ReadOnly) || f.size()>512*1024) return {};
    const auto doc=QJsonDocument::fromJson(f.readAll()).toVariant().toMap();
    const auto timestamp=doc["timestamp"].toLongLong(), now=QDateTime::currentMSecsSinceEpoch();
    if (timestamp<=0 || now<timestamp || now-timestamp>7LL*24*60*60*1000) return {};
    QVariantList result;
    for(const auto &row:doc["items"].toList()) {
        const auto m=row.toMap();
        if (result.size()>=128) break;
        if (m["key"].toString().isEmpty() || m["title"].toString().isEmpty()) continue;
        result << m;
    }
    return result;
}
void saveCache(const QVariantList &items) {
    const auto bytes=QJsonDocument::fromVariant(QVariantMap{
        {"timestamp",QDateTime::currentMSecsSinceEpoch()},{"items",items.mid(0,128)}}).toJson(QJsonDocument::Compact);
    if(bytes.size()>512*1024) return;
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    QSaveFile f(cachePath());
    if(f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size()) f.commit();
}
}

Tray::Tray(bool preview) : demo(preview) {
    connect(&job,&QFutureWatcher<QVariantList>::finished,this,[this] {
        busy=false;
        const auto result=job.result();
        if (!action) {
            const bool visibleKnown=result.value("visibleKnown").toBool();
            const bool hiddenKnown=result.value("hiddenKnown").toBool();
            // Store only the latest successfully enumerated group. Reading a
            // hidden or not-yet-created native window is not proof of no icons.
            const auto fresh=result.value("items").toList();
            QVariantList merged;
            for (const bool hidden : {false,true}) {
                const auto &source=(hidden ? hiddenKnown : visibleKnown) ? fresh : items;
                for (const auto &row : source)
                    if (row.toMap()["hidden"].toBool()==hidden) merged << row;
            }
            items=std::move(merged);
            incompleteSnapshot=!(visibleKnown && hiddenKnown);
            if (visibleKnown || hiddenKnown) saveCache(items);
        }
        emit changed();
        if (action) {
            if (!result.value("success").toBool()) emit failed();
        } else emit ready();
    });
    if (!demo) items=loadCache();
    if (demo) {
        incompleteSnapshot=false;
        for (const auto name : {"CaelestiaWin","Сеть","Громкость","Часы"})
            items << QVariantMap{{"key",name},{"title",name},{"hidden",false},{"image",""}};
    }
}
void Tray::refresh(bool overflow) { startRefresh(overflow,false); }
void Tray::refreshInteractive(bool overflow) { startRefresh(overflow,true); }
void Tray::startRefresh(bool overflow, bool interactive) {
    if (demo || busy) return;
    busy=true; action=false; emit changed();
    job.setFuture(QtConcurrent::run(enumerate,overflow,QVariantMap{},false,interactive));
}
void Tray::activate(int index, bool context) {
    if (demo || busy || index<0 || index>=items.size()) return;
    const auto selected=items[index].toMap();
    busy=true; action=true; emit changed();
    job.setFuture(QtConcurrent::run(enumerate,selected["hidden"].toBool(),selected,context,true));
}
