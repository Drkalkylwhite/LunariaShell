#include "WorkspaceTransition.h"
#include <QGuiApplication>
#include <QWindow>
#include <QBackingStore>
#include <QExposeEvent>
#include <QPainter>
#include <QRegion>
#include <QImageReader>
#include <QString>
#include <QScreen>
#include <QPointer>
#include <QPixmap>
#include <QDebug>
#include <QEventLoop>
#include <QColor>
#include <windows.h>
#include <dwmapi.h>

namespace {
constexpr int kDuration = 500; // Caelestia default Hyprland workspaces animation
constexpr qint64 kMaxPixels = 16'000'000; // cap two snapshots plus temporary backing store
QEasingCurve workspaceCurve() {
    QEasingCurve curve(QEasingCurve::BezierSpline);
    curve.addCubicBezierSegment(QPointF(.2, 0), QPointF(0, 1), QPointF(1, 1));
    return curve;
}

struct WindowLayer {
    HWND hwnd=nullptr;
    QRect rect,framePixels,nativePixels;
    bool opaque=true,maximized=false;
};
struct WindowAreas {
    bool known=false;
    QRegion region;
    std::vector<WindowLayer> windows; // topmost first
};

// Convert physical DWM bounds to local Qt monitor coordinates. Exclude shell
// chrome, desktops, tool windows and cloaked windows on other desktops.
WindowAreas visibleWindows(QScreen *screen, QRect content) {
    if (!screen) return {};
    struct MonitorSearch { QString name; RECT rect{}; bool found = false; } search{screen->name()};
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR monitor,HDC,LPRECT,LPARAM data)->BOOL {
        auto &s=*reinterpret_cast<MonitorSearch*>(data);
        MONITORINFOEXW info{}; info.cbSize=sizeof(info);
        if (GetMonitorInfoW(monitor,&info) && QString::fromWCharArray(info.szDevice).compare(s.name,Qt::CaseInsensitive)==0) {
            s.rect=info.rcMonitor; s.found=true; return FALSE;
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&search));
    if (!search.found && screen==QGuiApplication::primaryScreen()) {
        MONITORINFO info{sizeof(info)};
        if (GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&info)) {
            search.rect=info.rcMonitor; search.found=true;
        }
    }
    if (!search.found) return {};
    const auto full=screen->geometry();
    const qreal sx=qreal(full.width())/(search.rect.right-search.rect.left);
    const qreal sy=qreal(full.height())/(search.rect.bottom-search.rect.top);
    struct WindowSearch { RECT monitor; qreal sx,sy; QPoint offset; QRect bounds; QRegion region; std::vector<WindowLayer> windows; };
    WindowSearch ctx{search.rect,sx,sy,content.topLeft()-full.topLeft(),QRect(QPoint(0,0),content.size()),{}, {}};
    const BOOL enumerated=EnumWindows([](HWND w,LPARAM data)->BOOL {
        auto &s=*reinterpret_cast<WindowSearch*>(data);
        DWORD pid=0, cloak=0;
        GetWindowThreadProcessId(w,&pid);
        if (pid==GetCurrentProcessId() || !IsWindowVisible(w) || IsIconic(w) ||
            w==GetShellWindow() || !GetWindowTextLengthW(w) ||
            (GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)) return TRUE;
        if (SUCCEEDED(DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloak,sizeof(cloak))) && cloak) return TRUE;
        wchar_t cls[128]{}; GetClassNameW(w,cls,128);
        if (!wcscmp(cls,L"Progman") || !wcscmp(cls,L"WorkerW") ||
            !wcscmp(cls,L"Shell_TrayWnd") || !wcscmp(cls,L"Shell_SecondaryTrayWnd")) return TRUE;
        RECT r{};
        if (FAILED(DwmGetWindowAttribute(w,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r))) && !GetWindowRect(w,&r))
            return TRUE;
        const QRect local(QPoint(qRound((r.left-s.monitor.left)*s.sx),qRound((r.top-s.monitor.top)*s.sy)),
                         QPoint(qRound((r.right-s.monitor.left)*s.sx)-1,qRound((r.bottom-s.monitor.top)*s.sy)-1));
        auto relative=local.translated(-s.offset);
        const bool maximized=IsZoomed(w)!=FALSE;
        // A maximized window's visible frame may differ from the work area
        // by the invisible Windows resize border. Treat it as full coverage
        // when all edges agree within that border, avoiding a moving seam.
        const bool fullMax=maximized && relative.adjusted(-10,-10,10,10).contains(s.bounds);
        const auto clipped=relative.intersected(s.bounds);
        if (!clipped.isEmpty()) {
            // Cover the tiny outer border with the actual old frame, but keep
            // the live thumbnail's exact visible geometry. Stretching a
            // 1078px frame to 1080px causes a visible snap on handoff.
            s.region|=fullMax ? s.bounds : clipped;
            RECT native=r; GetWindowRect(w,&native);
            const QRect framePixels(r.left,r.top,r.right-r.left,r.bottom-r.top);
            const QRect nativePixels(native.left,native.top,native.right-native.left,native.bottom-native.top);
            const bool opaque=!(GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_LAYERED);
            s.windows.push_back({w,relative,framePixels,nativePixels,opaque,maximized});
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&ctx));
    return {enumerated!=FALSE,ctx.region,std::move(ctx.windows)};
}

// Render a temporary approximation of the Windows wallpaper only when both
// workspaces cover the same region. Copy all unobscured pixels from the live
// snapshots over it, so desktop icons and the shell clock stay stationary.
QImage wallpaperBackdrop(QSize pixels) {
    if (QGuiApplication::screens().size()!=1 || pixels.isEmpty()) return {};
    wchar_t file[4096]{};
    if (!SystemParametersInfoW(SPI_GETDESKWALLPAPER,4096,file,0) || !*file) return {};
    auto setting=[](const wchar_t *key) {
        wchar_t value[32]{}; DWORD size=sizeof(value);
        RegGetValueW(HKEY_CURRENT_USER,L"Control Panel\\Desktop",key,RRF_RT_REG_SZ,nullptr,value,&size);
        return QString::fromWCharArray(value).toInt();
    };
    const int style=setting(L"WallpaperStyle");
    const bool tile=setting(L"TileWallpaper")==1;
    QImageReader reader(QString::fromWCharArray(file));
    reader.setAutoTransform(true);
    const QSize source=reader.size();
    if (!source.isValid() || qint64(source.width())*source.height()>80'000'000) return {};
    QSize scaled=source;
    if (style==2) scaled=pixels;
    else if (style==6) scaled=source.scaled(pixels,Qt::KeepAspectRatio);
    else if (style==10 || style==22) scaled=source.scaled(pixels,Qt::KeepAspectRatioByExpanding);
    if (qint64(scaled.width())*scaled.height()>kMaxPixels*2) return {};
    if (scaled!=source) reader.setScaledSize(scaled);
    QImage image=reader.read();
    if (image.isNull()) return {};
    const auto rgb=GetSysColor(COLOR_BACKGROUND);
    QImage out(pixels,QImage::Format_RGB32);
    out.fill(QColor(GetRValue(rgb),GetGValue(rgb),GetBValue(rgb)));
    QPainter painter(&out);
    if (tile && style==0) {
        painter.drawTiledPixmap(out.rect(),QPixmap::fromImage(image));
    } else {
        const QRect target(QPoint((pixels.width()-scaled.width())/2,(pixels.height()-scaled.height())/2),scaled);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target,image);
    }
    return out;
}

// The animation window covers only the work area: the real Lunaria bar
// stays visible and updates its workspace indicator immediately.
class SlideWindow final : public QWindow {
public:
    explicit SlideWindow(QImage frame, WindowAreas oldAreas={})
        : outgoing(std::move(frame)), outgoingAreas(std::move(oldAreas)), backing(this) {
        setSurfaceType(QSurface::RasterSurface);
    }
    const WindowAreas &areas() const { return outgoingAreas; }
    void prepareReveal() { mode=Mode::Reveal; fullPaint=true; }
    void prepareLive(QImage background) { mode=Mode::Live; backdrop=std::move(background); fullPaint=true; }
    void position(qreal value,int sign) {
        progress=value;
        direction=sign;
        if (mode==Mode::Reveal) {
            const QRect rect(QPoint(0,0),size());
            const auto moving=outgoingAreas.region.translated(qRound(-direction*progress*width()),0).intersected(rect);
            if (moving.isEmpty()) { if(isVisible()) hide(); return; }
            // setMask can synchronously deliver an expose event on Windows.
            // Never mutate the region from the paint/expose callback itself.
            if (moving!=appliedMask) { appliedMask=moving; setMask(appliedMask); }
        }
        render();
    }
    bool firstFrame=false;
protected:
    void exposeEvent(QExposeEvent *) override { render(true); }
private:
    enum class Mode { Frozen, Reveal, Live };
    void render(bool force=false) {
        if (!isExposed() || size().isEmpty()) return;
        const QRect rect(QPoint(0,0),size());
        const int offset=qRound(-direction*progress*width());
        const auto moving=outgoingAreas.region.translated(offset,0).intersected(rect);
        if (mode==Mode::Reveal && moving.isEmpty()) return;
        if (bufferSize!=size()) { backing.resize(size());bufferSize=size();fullPaint=true; }
        if (!force && !fullPaint && firstFrame && (offset==lastOffset ||
            (mode==Mode::Live && outgoingAreas.region.isEmpty()))) return;
        QRegion dirty;
        if (mode==Mode::Reveal) dirty=moving;
        else if (force || fullPaint || !firstFrame || mode==Mode::Frozen) dirty=QRegion(rect);
        else dirty=moving.united(previousMoving);
        if (dirty.isEmpty()) return;
        backing.beginPaint(dirty);
        QPainter painter(backing.paintDevice());
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.setClipRegion(dirty);
        if (mode==Mode::Frozen) painter.drawImage(rect,outgoing);
        else {
            if (mode==Mode::Live) painter.drawImage(rect,backdrop);
            painter.setClipRegion(moving,Qt::IntersectClip);
            painter.drawImage(rect.translated(offset,0),outgoing);
        }
        painter.end();
        backing.endPaint();
        backing.flush(dirty);
        firstFrame=true;
        fullPaint=false;
        previousMoving=moving;
        lastOffset=offset;
    }
    QImage outgoing,backdrop;
    WindowAreas outgoingAreas;
    QRegion appliedMask,previousMoving;
    QSize bufferSize;
    int lastOffset=0;
    bool fullPaint=true;
    QBackingStore backing;
    Mode mode=Mode::Frozen;
    qreal progress=0;
    int direction=1;
};

// Native live thumbnails are composed by DWM over our temporary window.
// No screenshot of the incoming desktop and no capture-affinity toggle.
struct LiveThumbnail {
    HTHUMBNAIL handle=nullptr;
    QRect destination;
    SIZE source{};
    QRect sourceCrop;
    QRect lastDest,lastSource;
    bool lastVisible=false,updated=false;
    LiveThumbnail()=default;
    LiveThumbnail(const LiveThumbnail&)=delete;
    LiveThumbnail& operator=(const LiveThumbnail&)=delete;
    ~LiveThumbnail() { if (handle) DwmUnregisterThumbnail(handle); }
    bool create(HWND overlay, const WindowLayer &layer) {
        DWORD affinity=0;
        if (GetWindowDisplayAffinity(layer.hwnd,&affinity) && affinity!=WDA_NONE) return false;
        if (FAILED(DwmRegisterThumbnail(overlay,layer.hwnd,&handle)) || !handle) return false;
        if (FAILED(DwmQueryThumbnailSourceSize(handle,&source)) || source.cx<=0 || source.cy<=0)
            return false;
        destination=layer.rect;
        sourceCrop=QRect(0,0,source.cx,source.cy);
        // Some DWM thumbnails include the invisible Win32 resize border.
        // Match the exact visible extended frame instead of stretching it.
        if (layer.nativePixels.isValid() && layer.framePixels.isValid() &&
            qAbs(source.cx-layer.nativePixels.width())<=2 &&
            qAbs(source.cy-layer.nativePixels.height())<=2) {
            const auto crop=layer.framePixels.translated(-layer.nativePixels.topLeft());
            if (sourceCrop.contains(crop)) sourceCrop=crop;
        }
        if (layer.maximized)
            qInfo()<<"Workspace maximized bounds"<<destination.size()<<"source"<<source.cx<<source.cy
                   <<"crop"<<sourceCrop;
        return true;
    }
    bool update(qreal progress,int direction,QSize viewport,qreal scale) {
        // Use the same rounded displacement for incoming and outgoing edges.
        const int logicalShift=viewport.width()-qRound(progress*viewport.width());
        const int shift=qRound(direction*logicalShift*scale);
        const QRect dest(qRound(destination.x()*scale)+shift,qRound(destination.y()*scale),
                         qRound(destination.width()*scale),qRound(destination.height()*scale));
        const QRect visible=dest.intersected(QRect(0,0,qRound(viewport.width()*scale),
                                                    qRound(viewport.height()*scale)));
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags=DWM_TNP_VISIBLE;
        props.fVisible=!visible.isEmpty();
        if (props.fVisible) {
            props.dwFlags|=DWM_TNP_RECTDESTINATION|DWM_TNP_RECTSOURCE|DWM_TNP_OPACITY|DWM_TNP_SOURCECLIENTAREAONLY;
            props.opacity=255;
            props.fSourceClientAreaOnly=FALSE;
            props.rcDestination={visible.x(),visible.y(),visible.x()+visible.width(),visible.y()+visible.height()};
            const qreal sx=qreal(sourceCrop.width())/dest.width(),sy=qreal(sourceCrop.height())/dest.height();
            props.rcSource={sourceCrop.left()+qRound((visible.left()-dest.left())*sx),
                            sourceCrop.top()+qRound((visible.top()-dest.top())*sy),
                            sourceCrop.left()+qRound((visible.right()+1-dest.left())*sx),
                            sourceCrop.top()+qRound((visible.bottom()+1-dest.top())*sy)};
        }
        const QRect src(props.rcSource.left,props.rcSource.top,
                        props.rcSource.right-props.rcSource.left,props.rcSource.bottom-props.rcSource.top);
        if (updated && lastVisible==bool(props.fVisible) &&
            (!props.fVisible || (visible==lastDest && src==lastSource))) return true;
        if (FAILED(DwmUpdateThumbnailProperties(handle,&props))) return false;
        updated=true;lastVisible=props.fVisible;lastDest=visible;lastSource=src;
        return true;
    }
};

// Construct only the portion of the background hidden under an outgoing
// window. The exposed pixels, including widgets/icons, are the real ones.
QImage fixedBackdrop(QScreen *screen,QRect work,const QImage &old,const WindowAreas &areas) {
    if (areas.region.isEmpty()) return old;
    const auto full=screen->geometry();
    const qreal sx=qreal(old.width())/work.width(), sy=qreal(old.height())/work.height();
    auto base=wallpaperBackdrop(QSize(qRound(full.width()*sx),qRound(full.height()*sy)));
    const QPoint local=work.topLeft()-full.topLeft();
    QRect crop(qRound(local.x()*sx),qRound(local.y()*sy),old.width(),old.height());
    if (base.isNull() || !base.rect().contains(crop)) return {};
    base=base.copy(crop);
    QPainter paint(&base);
    paint.scale(sx,sy);
    const QRect rect(QPoint(0,0),work.size());
    paint.setClipRegion(QRegion(rect).subtracted(areas.region));
    paint.drawImage(rect,old);
    return base;
}

QImage captureArea(QScreen *screen, QRect work) {
    if (!screen || !work.isValid()) return {};
    const auto full = screen->grabWindow(0);
    if (full.isNull()) return {};
    const qreal scale = full.devicePixelRatio();
    const auto p = work.topLeft() - screen->geometry().topLeft();
    QRect rect(qRound(p.x()*scale), qRound(p.y()*scale),
               qRound(work.width()*scale), qRound(work.height()*scale));
    if (!full.rect().contains(rect)) return {};
    auto img = full.toImage().copy(rect).convertToFormat(QImage::Format_RGB32);
    img.setDevicePixelRatio(1);
    return img;
}

bool almostBlack(const QImage &image) {
    if (image.isNull()) return true;
    int dark=0,total=0;
    for (int y=0;y<image.height();y+=qMax(1,image.height()/32))
        for (int x=0;x<image.width();x+=qMax(1,image.width()/48)) {
            const QRgb v=image.pixel(x,y);
            ++total;
            if (qRed(v)<5 && qGreen(v)<5 && qBlue(v)<5) ++dark;
        }
    return total && dark*100>total*96;
}

bool windowAnimationsEnabled() {
    ANIMATIONINFO info{sizeof(info), 0};
    return !SystemParametersInfoW(SPI_GETANIMATION, sizeof(info), &info, 0) || info.iMinAnimate;
}

bool cloaked(QWindow *window) {
    DWORD value = 0;
    return SUCCEEDED(DwmGetWindowAttribute(reinterpret_cast<HWND>(window->winId()),
                   DWMWA_CLOAKED, &value, sizeof(value))) && value;
}
}

struct WorkspaceTransition::Surface {
    QPointer<QScreen> screen;
    QRect full,work;
    QImage oldFrame;
    std::unique_ptr<SlideWindow> window;
    std::vector<std::unique_ptr<LiveThumbnail>> thumbnails;
    bool skipped=false;
    QElapsedTimer frameClock;
    int updates=0;
    qint64 lastFrame=0,worstFrame=0;
    Surface(QScreen *s,QRect area,QRect content,QImage old,WindowAreas oldAreas)
        : screen(s),full(area),work(content),oldFrame(old),
          window(std::make_unique<SlideWindow>(std::move(old),std::move(oldAreas))) {
        window->setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                         Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
        window->setScreen(s);
        window->setGeometry(content);
    }
    bool valid() const { return screen && screen->geometry()==full && screen->availableGeometry()==work; }
    bool prepare(const WindowAreas &target,int sign) {
        const auto &old=window->areas();
        if (!old.known || !target.known) return false;
        if (target.region.isEmpty()) {
            if (old.region.isEmpty()) {
                skipped=true; window->hide();
                qInfo()<<"Workspace transition: empty to empty, indicator only";
            } else {
                window->prepareReveal();
                window->position(0.,sign);
                qInfo()<<"Workspace transition: reveal real desktop";
            }
            return true;
        }
        const QRegion viewport(QRect(QPoint(0,0),work.size()));
        const bool covered=viewport.subtracted(old.region).isEmpty() &&
                           viewport.subtracted(target.region).isEmpty();
        // Full-to-full never needs a wallpaper layer (nor a disk image decode).
        // Each pixel belongs to one of the two maximized surfaces.
        auto background=covered ? oldFrame : fixedBackdrop(screen,work,oldFrame,old);
        if (background.isNull()) return false;
        const HWND dst=reinterpret_cast<HWND>(window->winId());
        // Remove windows fully occluded by an opaque maximized target.
        // In the common full-screen case nine copies reduce to one.
        std::vector<WindowLayer> visible;
        QRegion coveredByOpaque;
        for(const auto &layer:target.windows) {
            const auto clipped=QRegion(layer.rect).intersected(viewport);
            if (clipped.subtracted(coveredByOpaque).isEmpty()) continue;
            visible.push_back(layer);
            if (layer.opaque && layer.maximized)
                coveredByOpaque|=layer.rect.adjusted(-10,-10,10,10).contains(viewport.boundingRect()) ? viewport : clipped;
        }
        // EnumWindows gives topmost first: insert bottom-to-top.
        for(auto it=visible.rbegin();it!=visible.rend();++it) {
            auto thumbnail=std::make_unique<LiveThumbnail>();
            if (!thumbnail->create(dst,*it)) return false;
            if (!thumbnail->update(0.,sign,work.size(),window->devicePixelRatio())) return false;
            thumbnails.push_back(std::move(thumbnail));
        }
        if (thumbnails.empty()) return false;
        window->prepareLive(std::move(background));
        window->position(0.,sign);
        qInfo()<<"Workspace transition: live destination thumbnails"<<thumbnails.size()
               <<"of"<<target.windows.size()<<"full coverage"<<covered;
        return true;
    }
    bool position(qreal progress,int sign) {
        if (skipped) return true;
        if (!frameClock.isValid()) frameClock.start();
        const auto now=frameClock.elapsed();
        if (updates) worstFrame=qMax(worstFrame,now-lastFrame);
        lastFrame=now;++updates;
        window->position(progress,sign);
        for(auto &thumb:thumbnails)
            if(!thumb->update(progress,sign,work.size(),window->devicePixelRatio())) return false;
        return true;
    }
};

WorkspaceTransition::WorkspaceTransition(QObject *parent) : QObject(parent), easing(workspaceCurve()) {
    poll.setTimerType(Qt::PreciseTimer);
    poll.setInterval(16);
    connect(&poll,&QTimer::timeout,this,&WorkspaceTransition::tick);
}

WorkspaceTransition::~WorkspaceTransition() { finish(false); }

bool WorkspaceTransition::start(int sign, std::function<void()> action,
                                std::function<bool()> confirmation) {
    // When interrupted, the original desktop request has already been sent
    // (or must be sent now). Never consume a workspace selection on failure.
    cancel();
    if (!windowAnimationsEnabled() || sign == 0 || !action || !confirmation) return false;
    QElapsedTimer preparation; preparation.start();
    qint64 pixels = 0;
    for (auto *s : QGuiApplication::screens()) {
        const auto full=s->geometry();
        const auto scale=s->devicePixelRatio();
        pixels += qint64(full.width()*scale)*qint64(full.height()*scale);
        if (pixels>kMaxPixels || !full.isValid() || !s->availableGeometry().isValid()) return false;
    }
    for (auto *s : QGuiApplication::screens()) {
        auto image=captureArea(s,s->availableGeometry());
        if (almostBlack(image)) { finish(false); return false; }
        surfaces.push_back(std::make_unique<Surface>(s,s->geometry(),s->availableGeometry(),std::move(image),
                           visibleWindows(s,s->availableGeometry())));
    }
    if (surfaces.empty()) return false;
    poll.setInterval(16);
    qInfo() << "Workspace transition: captured outgoing and created windows" << preparation.elapsed() << "ms";
    direction = sign > 0 ? 1 : -1;
    switchDesktop = std::move(action);
    targetReached = std::move(confirmation);
    phase = Phase::Preparing;
    confirmedAt = -1;
    clock.start();
    for (auto &surface : surfaces) surface->window->show();
    poll.start();
    return true;
}

void WorkspaceTransition::tick() {
    if (phase == Phase::Idle) return;
    if (phase == Phase::Animating) {
        if (!targetReached || !targetReached() || (GetAsyncKeyState(VK_LBUTTON) & 0x8000) ||
            (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) { cancel(); return; }
        for (const auto &surface : surfaces)
            if (!surface->valid() || (!surface->skipped && cloaked(surface->window.get()))) { cancel(); return; }
        const qreal linear = qMin(1., clock.elapsed()/qreal(kDuration));
        for (auto &surface : surfaces)
            if (!surface->position(easing.valueForProgress(linear),direction)) { finish(false); return; }
        if (linear >= 1.) finish(true);
        return;
    }
    for (const auto &surface : surfaces)
        if (!surface->valid()) { cancel(); return; }
    const auto elapsed = clock.elapsed();
    if (phase == Phase::Preparing) {
        bool ready = true;
        for (const auto &s : surfaces) ready &= s->window->firstFrame;
        if (!ready && elapsed < 180) return;
        // A missing first frame must not delay the standard Windows switch.
        auto action = std::move(switchDesktop);
        if (!ready) { qInfo() << "Workspace transition: first frame unavailable" << elapsed << "ms"; finish(false); action(); return; }
        qInfo() << "Workspace transition: first frame" << elapsed << "ms";
        phase = Phase::Waiting;
        clock.restart();
        action();
        return;
    }
    if (elapsed > 1100) { qInfo() << "Workspace transition: switch confirmation timeout"; finish(false); return; }
    if (!targetReached || !targetReached()) { confirmedAt = -1; return; }
    if (confirmedAt < 0) { confirmedAt = elapsed; qInfo() << "Workspace transition: target confirmed" << elapsed << "ms"; }
    // The verified no-animation native switch has already completed.
    // Wait two compositor frames, not a second Windows slide.
    if (elapsed - confirmedAt < 35) return;
    beginAnimation();
}

void WorkspaceTransition::beginAnimation() {
    QElapsedTimer captureTime; captureTime.start();
    for (auto &surface : surfaces) {
        if (!surface->valid() || cloaked(surface->window.get())) {
            qInfo() << "Workspace transition: overlay unavailable on target desktop";
            finish(false); return;
        }
    }
    // Never hide the overlay or capture the destination desktop. DWM's
    // native live thumbnails provide each incoming window directly.
    for (auto &surface : surfaces) {
        if (!surface->prepare(visibleWindows(surface->screen,surface->work),direction)) {
            qWarning()<<"Workspace transition: unsupported live layer, native fallback";
            finish(false); return;
        }
    }
    qInfo()<<"Workspace transition: live layers prepared"<<captureTime.elapsed()<<"ms, switch age"<<clock.elapsed();
    bool allSkipped=true;
    for (const auto &surface:surfaces) allSkipped &= surface->skipped;
    if (allSkipped) { finish(true); return; }
    phase=Phase::Animating;
    qreal refresh=60.;
    for (const auto &surface:surfaces) if(surface->screen) refresh=qMax(refresh,surface->screen->refreshRate());
    poll.setInterval(qBound(4,qRound(1000./refresh),16));
    qInfo()<<"Workspace transition: refresh"<<refresh<<"Hz interval"<<poll.interval()<<"ms";
    clock.restart();
}

void WorkspaceTransition::cancel() {
    auto action = std::move(switchDesktop);
    finish(false);
    if (action) action();
}

void WorkspaceTransition::finish(bool ok) {
    phase = Phase::Idle;
    poll.stop();
    for (auto &surface : surfaces) {
        if (ok && surface->updates>1)
            qInfo()<<"Workspace transition: updates"<<surface->updates
                   <<"rate"<<qRound((surface->updates-1)*1000./qMax<qint64>(1,surface->lastFrame))
                   <<"worst gap"<<surface->worstFrame<<"ms";
        surface->window->hide();
    }
    surfaces.clear();
    switchDesktop = {};
    targetReached = {};
    if (ok) { ++completedCount; qInfo() << "Workspace transition: completed" << clock.elapsed() << "ms"; }
}

bool WorkspaceTransition::test() {
    const auto curve=workspaceCurve();
    qreal previous=0;
    for(int i=0;i<=100;++i) {
        const auto p=curve.valueForProgress(i/100.);
        if(p<previous || p>1.) return false;
        previous=p;
    }
    auto *screen=QGuiApplication::primaryScreen();
    if(!screen) return false;
    const QRect area(screen->availableGeometry().topLeft()+QPoint(40,40),QSize(240,120));
    auto wait=[](int ms){QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
    QImage red(240,120,QImage::Format_RGB32),green(240,120,QImage::Format_RGB32),blue(240,120,QImage::Format_RGB32);
    red.fill(QColor("#c04040")); green.fill(QColor("#20b060")); blue.fill(QColor("#4060c0"));
    SlideWindow source(blue);
    source.setFlags(Qt::Window|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus);
    source.setTitle("Lunaria thumbnail fixture");
    source.setScreen(screen); source.setGeometry(area); source.show(); wait(80);
    SlideWindow destination(red,{true,QRegion(QRect(0,0,240,120)),{}});
    destination.setFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus);
    destination.setScreen(screen);destination.setGeometry(area);destination.show();wait(80);
    LiveThumbnail thumbnail;
    if(!thumbnail.create(reinterpret_cast<HWND>(destination.winId()),
                         {reinterpret_cast<HWND>(source.winId()),QRect(0,0,240,120)})) return false;
    destination.prepareLive(green);
    auto verify=[&](qreal progress,int sign) {
        destination.position(progress,sign);
        if(!thumbnail.update(progress,sign,area.size(),destination.devicePixelRatio())) return false;
        DwmFlush();wait(60);
        const auto shot=captureArea(screen,area);
        if(shot.isNull()) return false;
        const auto left=shot.pixelColor(shot.width()/4,shot.height()/2);
        const auto right=shot.pixelColor(shot.width()*3/4,shot.height()/2);
        const auto old=QColor("#c04040"),next=QColor("#4060c0");
        if(progress==0.) return left==old && right==old;
        if(progress==1.) return left==next && right==next;
        // Pixel-by-pixel: no third-colour/wallpaper seam between maximized
        // old/new surfaces, even at their shared moving boundary.
        for(int x=0;x<shot.width();++x) {
            const auto v=shot.pixelColor(x,shot.height()/2);
            if(v==QColor("#20b060")) return false;
        }
        return sign>0 ? left==old && right==next : left==next && right==old;
    };
    bool ok=verify(0.,1)&&verify(.5,1)&&verify(1.,1)&&verify(0.,-1)&&verify(.5,-1)&&verify(1.,-1);
    qInfo()<<"Workspace live thumbnail pixel test"<<ok;
    destination.hide();
    if(!ok) return false;

    // Check overlapping target windows in their real stacking order:
    // bottom blue, top amber, no duplicate image during the final pose.
    QImage amber(120,80,QImage::Format_RGB32);amber.fill(QColor("#e0a020"));
    SlideWindow top(amber);
    top.setFlags(Qt::Window|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus);
    top.setTitle("Lunaria stacking fixture");
    top.setScreen(screen);
    top.setGeometry(QRect(area.topLeft()+QPoint(100,20),QSize(120,80)));
    top.show();wait(60);
    SlideWindow stack(red);
    stack.setFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus);
    stack.setScreen(screen);stack.setGeometry(area);stack.show();wait(60);
    LiveThumbnail bottomThumb,topThumb;
    const auto hwnd=reinterpret_cast<HWND>(stack.winId());
    if(!bottomThumb.create(hwnd,{reinterpret_cast<HWND>(source.winId()),QRect(0,0,240,120)}) ||
       !topThumb.create(hwnd,{reinterpret_cast<HWND>(top.winId()),QRect(100,20,120,80)}) ||
       !bottomThumb.update(1.,1,area.size(),stack.devicePixelRatio()) ||
       !topThumb.update(1.,1,area.size(),stack.devicePixelRatio())) return false;
    DwmFlush();wait(60);
    const auto stacked=captureArea(screen,area);
    ok=!stacked.isNull() && stacked.pixelColor(stacked.width()/5,stacked.height()/2)==QColor("#4060c0")
        && stacked.pixelColor(stacked.width()*2/3,stacked.height()/2)==QColor("#e0a020");
    qInfo()<<"Workspace overlapping windows stacking test"<<ok;
    stack.hide();top.hide();source.hide();
    if(!ok) return false;

    SlideWindow backdrop(green);
    backdrop.setFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus);
    backdrop.setScreen(screen);backdrop.setGeometry(area);backdrop.show();wait(60);
    SlideWindow reveal(red,{true,QRegion(QRect(0,0,240,120)),{}});
    reveal.setFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus);
    reveal.setScreen(screen);reveal.setGeometry(area);reveal.show();wait(60);
    reveal.prepareReveal();reveal.position(.5,1);DwmFlush();wait(60);
    const auto shot=captureArea(screen,area);
    ok=!shot.isNull() && shot.pixelColor(shot.width()/4,shot.height()/2)==QColor("#c04040")
        && shot.pixelColor(shot.width()*3/4,shot.height()/2)==QColor("#20b060");
    reveal.hide();backdrop.hide();
    qInfo()<<"Workspace reveal stationary desktop pixel test"<<ok;
    return ok;
}
