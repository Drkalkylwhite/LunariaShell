#include "Desktop.h"
#include "Capture.h"
#include "Services.h"
#include "Tray.h"
#include "Taskbar.h"
#include "Inbox.h"
#include <QGuiApplication>
#include <QFontDatabase>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QFile>
#include <QDir>
#include <QScreen>
#include <QStandardPaths>
#include <QSharedMemory>
#include <QIcon>
#include <QMouseEvent>
#include <objbase.h>

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("CaelestiaWin");
    const auto args = app.arguments();
    const bool preview = args.contains("--preview");
    const bool smoke = args.contains("--smoke");
    QSharedMemory instance("CaelestiaWin-v1");
    if (!preview && !args.contains("--package-assets") && !args.contains("--layout-test") && !args.contains("--tray-test") && !instance.create(1)) return 2;
    const auto folder = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(folder);
    static QFile log(folder + "/shell.log");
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
    if (args.contains("--layout-test")) return (Tiling::test() && Desktop::test() && Services::test()) ? 0 : 13;
    Tray tray(preview);
    Inbox inbox(preview || smoke);
    if (args.contains("--tray-test")) {
        QObject::connect(&tray,&Tray::ready,&app,[&]{
            const auto items=tray.property("items").toList();
            int hidden=0,images=0;
            for (const auto &entry : items) {
                hidden+=entry.toMap()["hidden"].toBool();
                images+=!entry.toMap()["image"].toString().isEmpty();
            }
            qInfo() << "Tray count" << items.size() << "hidden" << hidden << "icons" << images;
            app.exit(items.isEmpty() ? 14 : 0);
        });
        QTimer::singleShot(0,&tray,[&]{tray.refresh(true);});
        QTimer::singleShot(10000,&app,[&]{app.exit(15);});
        return app.exec();
    }
    Taskbar taskbar(preview || smoke);
    Desktop desktop(preview);
    Services services(preview);
    Capture capture(preview);
    int qmlWarnings = 0;
    QQmlApplicationEngine engine;
    if (preview || smoke) {
        QObject::connect(&engine,&QQmlEngine::warnings,&app,[&](const QList<QQmlError> &warnings){
            qmlWarnings += int(warnings.size());
        });
    }
    engine.addImageProvider("windows",new Icons(desktop.shortcuts()));
    engine.addImageProvider("capture",new CaptureProvider(&capture));
    engine.rootContext()->setContextProperty("taskbar",&taskbar);
    engine.rootContext()->setContextProperty("services",&services);
    engine.rootContext()->setContextProperty("systemBridge", &desktop);
    engine.rootContext()->setContextProperty("captureBridge", &capture);
    engine.rootContext()->setContextProperty("tiler", &desktop.tiling);
    engine.rootContext()->setContextProperty("trayBridge", &tray);
    engine.rootContext()->setContextProperty("inbox", &inbox);
    engine.rootContext()->setContextProperty("symbolFamily", symbols);
    engine.load(QUrl("qrc:/qml/Main.qml"));
    auto bar = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    if (!bar) return 4;
    if (!preview && !desktop.attach(bar)) return 5;
    taskbar.start();
    int resizeFrames = 0;
    if (preview || smoke) {
        auto panel = bar->findChild<QQuickWindow *>("panel");
        if (!panel) return 6;
        auto work = app.primaryScreen()->availableGeometry();
        qInfo() << "Bar" << bar->geometry() << "work area" << work
                << "shortcuts" << desktop.search("").size();
        if (smoke && desktop.search("").isEmpty()) return 7;
        qInfo() << "Desktops" << services.desktopCount() << "active" << services.currentDesktop()+1;
        if (smoke && services.currentDesktop() < 0) return 12;
        auto sequence = QStringList{"dash", "music", "resources", "weather", "apps", "audio", "session", "utilities", "windows","controls","style","dock","notifications","tray"};
        auto test = new QTimer(&app);
        if (preview) {
            desktop.refreshAudio();
            if (desktop.selectOutput("missing") || !desktop.selectOutput("demo-2") ||
                !desktop.audioDevices().last().toMap()["active"].toBool()) return 19;
            desktop.toggleMic();
            if (!desktop.stats()["micMuted"].toBool()) return 19;
            desktop.toggleMic();
        }
        QObject::connect(test, &QTimer::timeout, &app, [&, sequence, panel, test, attempts = 0, step = 0]() mutable {
            if (step > 0) {
                if (!panel->isVisible()) return app.exit(8);
                if (!panel->property("opened").toBool()) {
                    if (++attempts > 20) return app.exit(11);
                    return;
                }
                attempts = 0;
                if (panel->property("visiblePages").toInt()!=1 || panel->property("page").toString()!=sequence[step-1]) {
                    qWarning() << "Unexpected page overlap" << sequence[step-1] << panel->property("visiblePages");
                    return app.exit(17);
                }
                if (smoke && app.primaryScreen()->availableGeometry().left() <= bar->geometry().right())
                    return app.exit(10);
                if (preview) {
                    const auto name = sequence[step-1];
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
                    auto edges = QStringList{"dash", "session", "utilities", "dock"};
                    auto check = new QTimer(&app);
                    check->setInterval(100);
                    QObject::connect(check, &QTimer::timeout, &app, [&, panel, edges, index=0, ticks=0]() mutable {
                        if (index == edges.size()) {
                            qInfo() << "Hover checks complete. QML warnings" << qmlWarnings;
                            return app.exit(qmlWarnings ? 18 : 0);
                        }
                        auto name = edges[index];
                        auto sensor = bar->findChild<QQuickWindow *>("edge-" + name);
                        if (!sensor) return app.exit(20);
                        if (!ticks) {
                            if (!sensor->isVisible()) {
                                qInfo() << "Disabled sensor" << name;
                                if (name != "dock") return app.exit(20);
                                ++index;
                                return;
                            }
                            QPointF pt(sensor->width()/2., sensor->height()/2.);
                            QMouseEvent move(QEvent::MouseMove, pt, sensor->mapToGlobal(pt),
                                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                            QCoreApplication::sendEvent(sensor, &move);
                        }
                        ++ticks;
                        if (panel->isVisible() && panel->property("opened").toBool()) {
                            qInfo() << "Hover" << name << panel->geometry();
                            if (panel->property("page").toString() != name ||
                                panel->property("visiblePages").toInt() != 1 || sensor->isVisible()) return app.exit(21);
                            panel->hide();
                            ticks = 0;
                            ++index;
                        } else if (ticks > 24) {
                            qWarning() << "Hover timeout" << name;
                            return app.exit(22);
                        }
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
            emit desktop.toggle(sequence[step++]);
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
