#include "Desktop.h"
#include "Radios.h"
#include "Capture.h"
#include "Services.h"
#include "Tray.h"
#include "Taskbar.h"
#include "Inbox.h"
#include "WinKeys.h"
#include "WorkspaceTransition.h"
#include <QGuiApplication>
#include <QFontDatabase>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickItem>
#include <QPointer>
#include <QFile>
#include <QDir>
#include <QScreen>
#include <QStandardPaths>
#include <QSharedMemory>
#include <QIcon>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <psapi.h>
#include <objbase.h>

namespace {
// Hidden overlays can retain their entire scene graph and D3D resources.
// Keep them warm during rapid page switching, then release on the GUI thread.
// The persistent bar, frame rims and visible desktop clock are never touched.
constexpr int hiddenGraphicsDelayMs = 3000;
void manageHiddenGraphics(QQuickWindow *bar) {
    for (auto *window : bar->findChildren<QQuickWindow *>()) {
        const auto name = window->objectName();
        if (name != "panel" && name != "captureOverlay" &&
            name != "toastStack" && name != "levelPanel" && name != "lockScreen" && name != "persistentDock")
            continue;
        auto *timer = new QTimer(window);
        timer->setSingleShot(true);
        timer->setInterval(hiddenGraphicsDelayMs);
        const bool graphics = window->isPersistentGraphics();
        const bool sceneGraph = window->isPersistentSceneGraph();
        QObject::connect(timer, &QTimer::timeout, window, [window] {
            if (window->isVisible()) return;
            window->setPersistentGraphics(false);
            window->setPersistentSceneGraph(false);
            window->releaseResources();
        });
        QObject::connect(window, &QWindow::visibleChanged, timer,
            [window, timer, graphics, sceneGraph](bool visible) {
                if (visible) {
                    timer->stop();
                    window->setPersistentGraphics(graphics);
                    window->setPersistentSceneGraph(sceneGraph);
                } else {
                    timer->start();
                }
            });
    }
}
void logGraphicsMemory(const char *phase, QQuickWindow *window, qint64 elapsed) {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
    qInfo() << "Graphics memory" << phase << "elapsed" << elapsed
            << "sceneGraph" << window->isSceneGraphInitialized()
            << "persistent" << window->isPersistentGraphics() << window->isPersistentSceneGraph()
            << "rss" << memory.WorkingSetSize << "private" << memory.PrivateUsage;
}
LONG WINAPI crashRestoreFilter(EXCEPTION_POINTERS *) {
    WinKeys::emergencyStop();   // stop swallowing Win shortcuts immediately (hook dies with the process)
    if (HANDLE stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\CaelestiaWin.RestoreTaskbar")) {
        SetEvent(stop);
        CloseHandle(stop);
    }
    for (auto cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND w = nullptr;
        while ((w = FindWindowExW(nullptr, w, cls, nullptr)))
            ShowWindowAsync(w, SW_SHOWNOACTIVATE);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
}

int main(int argc, char **argv) {
    SetUnhandledExceptionFilter(crashRestoreFilter);
    QGuiApplication app(argc, argv);
    app.setApplicationName("CaelestiaWin");
    app.setApplicationVersion("0.7.3");
    const auto args = app.arguments();
    const bool workspaceTest = args.contains("--workspace-transition-test");
    const bool workspaceLiveTest = args.contains("--workspace-transition-live-test");
    const bool workspaceNativeTest = args.contains("--workspace-native-switch-test");
    const bool mediaEventTest = args.contains("--media-event-test");
    const bool dockToggleTest = args.contains("--dock-toggle-test");
    const bool quietTrayTest = args.contains("--tray-quiet-test");
    const bool workspaceWheelTest = args.contains("--workspace-wheel-test");
    const bool graphicsTest = args.contains("--graphics-memory-test");
    const bool retainGraphics = graphicsTest && args.contains("--retain-hidden-graphics");
    const bool preview = args.contains("--preview") || graphicsTest || workspaceTest || workspaceLiveTest || workspaceWheelTest || workspaceNativeTest || dockToggleTest;
    const bool smoke = args.contains("--smoke");
    QSharedMemory instance("CaelestiaWin-v1");
    if (!preview && !args.contains("--package-assets") && !args.contains("--radio-test") && !args.contains("--layout-test") && !args.contains("--tray-test") && !quietTrayTest && !mediaEventTest && !args.contains("--winkeys-test") && !instance.create(1)) return 2;
    const auto folder = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(folder);
    static QFile log((workspaceTest || workspaceLiveTest || workspaceWheelTest || workspaceNativeTest) ? QDir::current().filePath("workspace-transition-test.log") : mediaEventTest ? QDir::current().filePath("media-event-test.log") : graphicsTest ? QDir::current().filePath("graphics-memory-test.log") : folder + "/shell.log");
    if (log.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &msg) {
            log.write(msg.toUtf8() + '\n');
            log.flush();
        });
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto load = [](const QString &file) {
        return QFontDatabase::applicationFontFamilies(
            QFontDatabase::addApplicationFont(":/assets/" + file)).value(0);
    };
    auto font = load("Sans.ttf");
    auto symbols = load("MaterialSymbolsRounded.ttf");
    if (font.isEmpty() || symbols.isEmpty()) return 3;
    app.setFont(QFont(font));
    app.setWindowIcon(QIcon(":/assets/logo.svg"));
    if (args.contains("--package-assets")) {
        QImage logo(":/assets/logo.svg");
        for (auto size : {44,50,150}) {
            if (!logo.scaled(size,size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
                .save("Logo"+QString::number(size)+".png")) return 16;
        }
        return 0;
    }
    if (mediaEventTest) return Services::liveMediaTest();
    if (workspaceNativeTest) return Services::nativeWorkspaceSwitchTest();
    if (workspaceLiveTest) return Services::liveWorkspaceTest();
    if (workspaceTest) {
        const bool ok = WorkspaceTransition::test();
        qInfo() << "Workspace transition render test" << ok;
        return ok ? 0 : 51;
    }
    if (args.contains("--radio-test")) {
        Radios probe(false);
        int phase=0;
        QObject::connect(&probe,&Radios::changed,&app,[&] {
            if (probe.busy()) return;
            const auto result=probe.property(phase==0 ? "wifi" : "bluetooth").toMap();
            qInfo() << "Radio probe" << phase << result["rows"].toList().size() << result["status"].toString();
            if (!result.contains("rows")) return app.exit(31);
            if (++phase==2) return app.exit(0);
            QTimer::singleShot(0,&probe,[&]{probe.request(true,{},{});});
        });
        QTimer::singleShot(0,&probe,[&]{probe.request(false,{},{});});
        return app.exec();
    }
    if (args.contains("--layout-test")) {
        const bool dOk = Desktop::test();
        const bool sOk = Services::test();
        qInfo() << "Layout test:" << "desktop" << dOk << "services" << sOk;
        return (dOk && sOk) ? 0 : 13;
    }
    Radios radios(preview || smoke);
    Tray tray(preview);
    Inbox inbox(preview || smoke);
    if (args.contains("--tray-test") || quietTrayTest) {
        auto nativeVisible=[] {
            for(const auto *cls:{L"Shell_TrayWnd",L"TopLevelWindowForOverflowXamlIsland",L"NotifyIconOverflowWindow"})
                if(auto hwnd=FindWindowW(cls,nullptr); hwnd && IsWindowVisible(hwnd)) return true;
            return false;
        };
        const bool initiallyVisible=nativeVisible();
        bool revealed=false;
        QTimer sampler;
        QObject::connect(&sampler,&QTimer::timeout,&app,[&]{if(nativeVisible() && !initiallyVisible) revealed=true;});
        if(quietTrayTest) sampler.start(10);
        QObject::connect(&tray,&Tray::ready,&app,[&]{
            const auto items=tray.property("items").toList();
            int hidden=0,images=0;
            for (const auto &entry : items) {
                hidden+=entry.toMap()["hidden"].toBool();
                images+=!entry.toMap()["image"].toString().isEmpty();
            }
            qInfo() << "Tray count" << items.size() << "hidden" << hidden << "icons" << images;
            if(quietTrayTest) {
                const bool ok=!revealed && (initiallyVisible || !nativeVisible());
                qInfo()<<"Tray quiet no native reveal"<<ok<<"cache incomplete"<<tray.incomplete();
                app.exit(ok && !items.isEmpty() ? 0 : 14);
            } else app.exit(items.isEmpty() ? 14 : 0);
        });
        QTimer::singleShot(0,&tray,[&]{if(quietTrayTest) tray.refresh(true);else tray.refreshInteractive(true);});
        QTimer::singleShot(15000,&app,[&]{app.exit(15);});
        return app.exec();
    }
    if (args.contains("--winkeys-test")) {
        const int code = WinKeys::liveTest();
        qInfo() << "Win key hook live test exit code" << code;
        return code;
    }
    Taskbar taskbar(preview || smoke);
    Desktop desktop(preview);
    Services services(preview);
    Capture capture(preview);

    // Win-key remapping: the low-level hook is only installed on a real desktop session.
    WinKeys winKeys(preview || smoke);
    winKeys.setFullscreenProbe([&desktop] { return desktop.foregroundFullscreen(); });
    QObject::connect(&winKeys, &WinKeys::triggered, &desktop, &Desktop::toggle);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &winKeys, &WinKeys::stop);
    if (!preview && !smoke && !args.contains("--no-winkeys") && winKeys.enabled()) winKeys.start();

    // Sync state changes from Services to Desktop (bar position, Game Mode, clipboard privacy)
    auto syncServiceState = [&] {
        const auto st = services.property("state").toMap();
        desktop.setBarPosition(st.value("barPosition", "left").toString());
        desktop.setGameMode(st.value("gameMode", false).toBool());
        desktop.setClipboardConfig(st.value("clipboardHistory", true).toBool(),
                                   st.value("clipboardPersist", false).toBool());
    };
    QObject::connect(&services, &Services::changed, &desktop, syncServiceState);
    syncServiceState();

    int qmlWarnings = 0;
    QQmlApplicationEngine engine;
    if (preview || smoke) {
        QObject::connect(&engine,&QQmlEngine::warnings,&app,[&](const QList<QQmlError> &warnings){
            qmlWarnings += int(warnings.size());
        });
    }
    engine.addImageProvider("windows",new Icons(desktop.appPaths()));
    engine.addImageProvider("capture",new CaptureProvider(&capture));
    engine.rootContext()->setContextProperty("radios",&radios);
    engine.rootContext()->setContextProperty("taskbar",&taskbar);
    engine.rootContext()->setContextProperty("services",&services);
    engine.rootContext()->setContextProperty("systemBridge", &desktop);
    engine.rootContext()->setContextProperty("captureBridge", &capture);
    engine.rootContext()->setContextProperty("trayBridge", &tray);
    engine.rootContext()->setContextProperty("winKeys", &winKeys);
    engine.rootContext()->setContextProperty("inbox", &inbox);
    engine.rootContext()->setContextProperty("symbolFamily", symbols);
    engine.load(QUrl("qrc:/qml/Main.qml"));
    auto bar = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    if (!bar) return 4;
    if (dockToggleTest) {
        auto *dock=bar->findChild<QQuickWindow *>("persistentDock");
        auto *drawer=bar->findChild<QQuickWindow *>("panel");
        if(!dock || !drawer || dock->isVisible()) return 58;
        auto pump=[](int ms){QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
        emit desktop.toggle("dock-toggle"); pump(450);
        if(!dock->isVisible() || !bar->property("dockPinned").toBool()) return 59;
        emit desktop.pointerSample(QPoint(250,220),true);
        emit desktop.pointerSample(QPoint(250,220),false);pump(80);
        if(!dock->isVisible()) return 60;
        emit desktop.toggle("apps");pump(450);
        if(!drawer->isVisible() || drawer->property("page").toString()!="apps" || !dock->isVisible()) return 61;
        drawer->hide();pump(100);
        if(!dock->isVisible()) return 62;
        emit desktop.toggle("dock-toggle");pump(450);
        const bool ok=!dock->isVisible() && !bar->property("dockPinned").toBool() && qmlWarnings==0;
        qInfo()<<"Persistent dock toggle test"<<ok;
        return ok ? 0 : 63;
    }
    if (workspaceWheelTest) {
        QQuickItem *indicator = nullptr;
        for (auto *item : bar->findChildren<QQuickItem *>("workspaceIndicator"))
            if (item->isVisible()) { indicator = item; break; }
        if (!indicator) return 54;
        auto event = [indicator](int angle, int pixels) {
            return QMetaObject::invokeMethod(indicator, "scrollDelta",
                Q_ARG(QVariant,QVariant(angle)), Q_ARG(QVariant,QVariant(pixels)));
        };
        bool ok = services.currentDesktop()==1 && event(0,0) && services.currentDesktop()==1
            && event(60,0) && services.currentDesktop()==1
            && event(60,0) && services.currentDesktop()==0
            && event(120,0) && services.currentDesktop()==0
            && event(-120,0) && services.currentDesktop()==1
            && event(0,0) && services.currentDesktop()==1
            && event(0,-24) && services.currentDesktop()==1
            && event(0,-24) && services.currentDesktop()==2
            && event(0,0) && services.currentDesktop()==2
            && event(-120,0) && services.currentDesktop()==2
            && event(240,0) && services.currentDesktop()==0;
        qInfo() << "Workspace wheel test" << ok << "desktop" << services.currentDesktop();
        return ok ? 0 : 55;
    }
    if (!retainGraphics) manageHiddenGraphics(bar);
    if (!preview && !desktop.attach(bar)) return 5;
    QQmlComponent secondaryComponent(&engine,QUrl("qrc:/qml/Main.qml"));
    QMap<QScreen*,QPointer<QQuickWindow>> secondary;
    auto syncScreens=[&] {
        auto screens=app.screens();
        auto primary=app.primaryScreen();
        for (auto screen:secondary.keys()) {
            if (screens.contains(screen) && screen!=primary) continue;
            if (auto window=secondary.take(screen)) {
                desktop.dropBar(window);
                window->hide();
                window->deleteLater();
            }
        }
        if (primary && bar->screen()!=primary) bar->setScreen(primary);
        for (auto screen:screens) {
            if (screen==primary || secondary.contains(screen)) continue;
            auto window=qobject_cast<QQuickWindow*>(secondaryComponent.createWithInitialProperties(
                {{"secondary",true}}));
            if (!window) continue;
            window->QObject::setParent(&engine);
            manageHiddenGraphics(window);
            window->setScreen(screen);
            window->setPosition(screen->geometry().topLeft());
            window->show();
            secondary[screen]=window;
            desktop.addBar(window);
        }
    };
    if (!preview && !smoke) {
        syncScreens();
        QObject::connect(&app,&QGuiApplication::screenAdded,&engine,syncScreens);
        QObject::connect(&app,&QGuiApplication::screenRemoved,&engine,syncScreens);
        QObject::connect(&app,&QGuiApplication::primaryScreenChanged,&engine,syncScreens);
        auto restorePins=[&] {
            if (!services.property("state").toMap()["pins"].toStringList().isEmpty())
                QTimer::singleShot(1500,&tray,[&]{tray.refresh(true);});
        };
        QObject::connect(&desktop,&Desktop::explorerRestarted,&tray,restorePins);
        restorePins();
    }
    taskbar.start();
    if (graphicsTest) {
        auto *panel = bar->findChild<QQuickWindow *>("panel");
        if (!panel) return 6;
        auto *test = new QTimer(&app);
        QElapsedTimer elapsed;
        elapsed.start();
        auto open = [&] { emit desktop.toggle("dash"); };
        // Open, briefly hide, reopen warm, hide past the grace period,
        // then reopen cold and verify rendering (not just QML visibility).
        QObject::connect(test, &QTimer::timeout, &app,
            [&, panel, test, phase = 0, phaseStart = qint64(0)]() mutable {
                const auto now = elapsed.elapsed();
                const auto age = now - phaseStart;
                auto advance = [&] { ++phase; phaseStart = now; };
                const auto ready = [&] {
                    return panel->isVisible() && panel->property("opened").toBool()
                        && panel->isSceneGraphInitialized();
                };
                if (age > 12000) { qWarning() << "Graphics test timed out" << phase; app.exit(41); return; }
                switch (phase) {
                case 0:
                    if (age < 2000) return;
                    logGraphicsMemory("idle", panel, now);
                    open(); advance(); return;
                case 1:
                    if (!ready() || age < 1000) return;
                    if (panel->grabWindow().isNull()) { app.exit(42); return; }
                    logGraphicsMemory("open", panel, age);
                    panel->hide(); advance(); return;
                case 2:
                    if (age < 350) return;
                    if (!panel->isPersistentSceneGraph() || !panel->isPersistentGraphics()) { app.exit(43); return; }
                    open(); advance(); return;
                case 3:
                    if (!ready()) return;
                    logGraphicsMemory("warm-reopen", panel, age);
                    panel->hide(); advance(); return;
                case 4:
                    if (age < hiddenGraphicsDelayMs + 1500) return;
                    logGraphicsMemory("hidden", panel, age);
                    if (!retainGraphics && (panel->isPersistentGraphics() || panel->isPersistentSceneGraph()
                                            || panel->isSceneGraphInitialized())) { app.exit(44); return; }
                    if (!bar->isSceneGraphInitialized()) { app.exit(45); return; }
                    open(); advance(); return;
                case 5:
                    if (!ready()) return;
                    logGraphicsMemory("cold-reopen", panel, age);
                    if (!panel->isPersistentGraphics() || !panel->isPersistentSceneGraph()
                        || !panel->grabWindow().save("reopened.png")) { app.exit(46); return; }
                    panel->hide(); advance(); return;
                case 6:
                    if (age < hiddenGraphicsDelayMs + 1500) return;
                    logGraphicsMemory("final-hidden", panel, age);
                    if (!retainGraphics && panel->isSceneGraphInitialized()) { app.exit(47); return; }
                    test->stop();
                    app.exit(qmlWarnings ? 18 : 0); return;
                }
            });
        test->start(50);
        const int result = app.exec();
        if (SUCCEEDED(com)) CoUninitialize();
        return result;
    }
    int resizeFrames = 0;
    if (preview || smoke) {
        auto panel = bar->findChild<QQuickWindow *>("panel");
        if (!panel) return 6;
        if (smoke) {
            const auto clock = bar->findChild<QQuickWindow *>("desktopClock");
            if (!clock || clock->transientParent() || panel->transientParent()) return 26;
        }
        auto work = app.primaryScreen()->availableGeometry();
        qInfo() << "Bar" << bar->geometry() << "work area" << work
                << "shortcuts" << desktop.search("").size();
        if (smoke && desktop.search("").isEmpty()) return 7;
        qInfo() << "Desktops" << services.desktopCount() << "active" << services.currentDesktop()+1;
        if (smoke && services.currentDesktop() < 0) return 12;
        auto sequence = QStringList{"dash", "music", "resources", "weather", "apps", "audio", "session", "utilities", "windows","controls","style","settings","dock","notifications","tray"};
        const QStringList sections{"settings","wifi","bluetooth","keys","monitors","system"};
        if (preview) {
            int insert=int(sequence.indexOf("settings"))+1;
            for (auto section:sections.mid(1)) sequence.insert(insert++,section);
            if (desktop.bindKey(0,'N',int(Qt::ControlModifier|Qt::AltModifier)).isEmpty() ||
                !desktop.bindKey(0,'J',int(Qt::ControlModifier|Qt::ShiftModifier)).isEmpty() ||
                !desktop.bindKey(0,0,0).isEmpty()) return 28;
            auto clone=qobject_cast<QQuickWindow*>(secondaryComponent.createWithInitialProperties({{"secondary",true}}));
            if (!clone || clone==bar || !clone->findChild<QQuickWindow*>("panel")) return 29;
            delete clone;
            for (const QString &key: QStringList{"Сеть","Часы"})
                QMetaObject::invokeMethod(bar,"togglePin",Q_ARG(QVariant,QVariant(key)));
            QMetaObject::invokeMethod(bar,"movePin",Q_ARG(QVariant,QVariant("Часы")),Q_ARG(QVariant,QVariant(-1)));
            if (services.property("state").toMap()["pins"].toStringList()!=QStringList{"Часы","Сеть"}) return 32;
        }
        auto test = new QTimer(&app);
        if (preview) {
            desktop.refreshAudio();
            if (desktop.selectOutput("missing") || !desktop.selectOutput("demo-2") ||
                !desktop.audioDevices().last().toMap()["active"].toBool()) return 19;
            if (desktop.selectInput("missing") || !desktop.selectInput("mic-2") ||
                !desktop.audioInputs().last().toMap()["active"].toBool()) return 19;
            desktop.toggleMic();
            if (!desktop.stats()["micMuted"].toBool()) return 19;
            desktop.toggleMic();
        }
        QObject::connect(test, &QTimer::timeout, &app, [&, sequence, sections, panel, test, attempts = 0, step = 0]() mutable {
            if (step > 0) {
                if (!panel->isVisible()) return app.exit(8);
                if (!panel->property("opened").toBool()) {
                    if (++attempts > 20) return app.exit(11);
                    return;
                }
                attempts = 0;
                if (panel->property("visiblePages").toInt()!=1 || panel->property("page").toString()!=(sections.contains(sequence[step-1]) ? QString("settings") : sequence[step-1])) {
                    qWarning() << "Unexpected page overlap" << sequence[step-1] << panel->property("visiblePages");
                    return app.exit(17);
                }
                if (smoke && app.primaryScreen()->availableGeometry().left() <= bar->geometry().right())
                    return app.exit(10);
                if (preview) {
                    const auto name = sequence[step-1];
                    if (name=="windows") {
                        auto overview=panel->findChild<QObject *>("windowOverview");
                        if (!overview) return app.exit(60);
                        auto check=[&](QString text,int slot) {
                            overview->setProperty("query",text);
                            return overview->property("selectedSlot").toInt()==slot;
                        };
                        if (!check("  НОТ  блок ",2) || !check("missing-window",-1) ||
                            !check("провод",0) || !check("о",0)) return app.exit(61);
                        if (!QMetaObject::invokeMethod(overview,"choose",Q_ARG(QVariant,QVariant(1))) ||
                            overview->property("selectedSlot").toInt()!=2) return app.exit(62);
                        overview->setProperty("query",QString());
                        overview->setProperty("deskFilter",1);
                        if (overview->property("selectedSlot").toInt()!=1) return app.exit(64);
                        overview->setProperty("deskFilter",2);
                        if (!check("блок",2) || !check("параметры",-1)) return app.exit(65);
                        overview->setProperty("deskFilter",0);
                        overview->setProperty("query",QString("параметры"));
                        if (!desktop.moveWindowToDesktop(1,2)) return app.exit(66);
                        overview->setProperty("deskFilter",2);
                        if (overview->property("selectedSlot").toInt()!=1) return app.exit(67);
                        if (!desktop.moveWindowToDesktop(1,1)) return app.exit(68);
                        overview->setProperty("deskFilter",0);
                        overview->setProperty("query",QString());
                        qInfo() << "Window overview desktop filters and transfer refresh passed";
                    }
                    if (sections.contains(name)) {
                        auto view=panel->findChild<QObject *>("settingsView");
                        if (!view || view->property("current").toInt()!=sections.indexOf(name)) return app.exit(30);
                    }
                    auto shot = panel->grabWindow();
                    const auto clip = panel->property("captureRect").toRect();
                    if (clip.isValid() && !clip.isEmpty()) {
                        const qreal dpr = panel->effectiveDevicePixelRatio();
                        QRect scaled(qRound(clip.x()*dpr), qRound(clip.y()*dpr),
                                     qRound(clip.width()*dpr), qRound(clip.height()*dpr));
                        scaled = scaled.intersected(shot.rect());
                        if (!scaled.isEmpty()) shot = shot.copy(scaled);
                    }
                    if (!shot.save(name + ".png") ||
                        !bar->grabWindow().save("bar.png")) return app.exit(9);
                }
            }
            if (step == sequence.size()) {
                test->stop();
                panel->hide();
                if (smoke) {
                    const auto screen = bar->screen()->geometry();
                    const auto center = (screen.width() + bar->width()) / 2;
                    struct Edge { QString name; QPoint point; int hotkey; };
                    QList<Edge> edges{
                        {"dash", {center, bar->y()}, 3},
                        {"session", {screen.right(), bar->geometry().center().y()}, 4},
                        {"utilities", {screen.right(), bar->geometry().bottom()-64}, 6}
                    };
                    if (services.property("state").toMap()["dock"].toBool())
                        edges.append(Edge{"dock", {center, bar->geometry().bottom()}, 5});
                    auto check = new QTimer(&app);
                    check->setInterval(100);
                    QObject::connect(check, &QTimer::timeout, &app, [&, panel, edges, index=0, ticks=0, phase=0]() mutable {
                        const QPoint outside(bar->width()+8, bar->y()+32);
                        if (index == edges.size()) {
                            qInfo() << "Hover and keyboard checks complete. QML warnings" << qmlWarnings;
                            return app.exit(qmlWarnings ? 18 : 0);
                        }
                        const auto &edge = edges[index];
                        if (++ticks > 45) {
                            qWarning() << "Panel timeout" << edge.name << phase;
                            return app.exit(22);
                        }
                        const bool opened = panel->isVisible() && panel->property("opened").toBool();
                        if (opened && (panel->property("page").toString() != edge.name ||
                                       panel->property("visiblePages").toInt() != 1)) return app.exit(21);
                        switch (phase) {
                        case 0:
                            emit desktop.pointerSample(edge.point, false);
                            if (!opened) return;
                            if (!panel->property("hoveredOpen").toBool()) return app.exit(20);
                            qInfo() << "Hover" << edge.name << panel->geometry();
                            break;
                        case 1: {
                            emit desktop.pointerSample(ticks < 5 ? panel->geometry().center() : outside, false);
                            if (!opened) return app.exit(23);
                            if (ticks < 30) return;
                            const HWND drawer = reinterpret_cast<HWND>(panel->winId());
                            RECT bounds{};
                            GetWindowRect(drawer, &bounds);
                            const POINT point{(bounds.left + bounds.right)/2, (bounds.top + bounds.bottom)/2};
                            if (!(GetWindowLongPtrW(drawer, GWL_EXSTYLE) & WS_EX_TOPMOST) ||
                                WindowFromPoint(point) != drawer) {
                                qWarning() << "Drawer obscured" << edge.name;
                                return app.exit(27);
                            }
                            emit desktop.pointerSample(outside, true);
                            break;
                        }
                        case 2:
                            emit desktop.pointerSample(outside, false);
                            if (panel->isVisible()) return;
                            PostMessageW(reinterpret_cast<HWND>(bar->winId()), WM_HOTKEY, edge.hotkey, 0);
                            break;
                        case 3:
                            if (!opened) return;
                            if (panel->property("hoveredOpen").toBool()) return app.exit(24);
                            break;
                        case 4:
                            emit desktop.pointerSample(outside, false);
                            if (!opened) return app.exit(25);
                            if (ticks < 12) return;
                            emit desktop.pointerSample(outside, true);
                            break;
                        case 5:
                            emit desktop.pointerSample(outside, false);
                            if (panel->isVisible()) return;
                            ++index;
                            phase = -1;
                            break;
                        }
                        ++phase;
                        ticks = 0;
                    });
                    check->start();
                    return;
                }
                auto lockWin = bar->findChild<QQuickWindow *>("lockScreen");
                if (!lockWin) return app.exit(6);
                bar->setProperty("locked", true);
                auto waitForLock = new QTimer(&app);
                QObject::connect(waitForLock, &QTimer::timeout, &app, [&, lockWin, panel, tries=0]() mutable {
                    if (!lockWin->property("opened").toBool()) {
                        if (++tries > 80) app.exit(11);
                        return;
                    }
                    if (!lockWin->grabWindow().save("lock.png")) return app.exit(9);
                    bar->setProperty("locked", false);
                    resizeFrames = panel->property("resizeSteps").toInt();
                    qInfo() << "Dashboard resize steps" << resizeFrames << "QML warnings" << qmlWarnings;
                    app.exit(qmlWarnings ? 18 : 0);
                });
                waitForLock->start(100);
                return;
            }
            if (sections.contains(sequence[step])) {
                QMetaObject::invokeMethod(bar,"showPage",Q_ARG(QVariant,QVariant(sequence[step])));
                ++step;
            } else emit desktop.toggle(sequence[step++]);
            if (preview && sequence[step-1] == "audio") {
                auto audio = panel->findChild<QObject *>("audioPanel");
                if (!audio || !audio->setProperty("expanded", true)) return app.exit(19);
            }
        });
        test->start(400);
    }
    int result = app.exec();
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}
