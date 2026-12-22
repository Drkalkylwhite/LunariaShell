#include "Taskbar.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <windows.h>

namespace {
constexpr auto guardName=L"Local\\CaelestiaWin.RestoreTaskbar";
bool running() {
    HANDLE stop=OpenEventW(SYNCHRONIZE,FALSE,guardName);
    if (!stop) return false;
    bool live=WaitForSingleObject(stop,0)==WAIT_TIMEOUT;
    CloseHandle(stop);
    return live;
}
QSettings config() {
    return QSettings(QSettings::IniFormat,QSettings::UserScope,"CaelestiaWin","Shell");
}
}

Taskbar::Taskbar(bool testing) : testing(testing) {
    connect(&poll,&QTimer::timeout,this,&Taskbar::sync);
}
void Taskbar::start() {
    if (testing) return;
    poll.setInterval(400);
    active=running();
    emit changed();
    if (QCoreApplication::arguments().contains("--hide-taskbar") ||
        config().value("hideTaskbar",false).toBool()) setHidden(true);
    if (!poll.isActive()) poll.start();
}

void Taskbar::sync() {
    const bool live=running();
    if (!pending && live==active) return;
    if (pending && !live && --pending) return;
    if (pending && live) {
        config().setValue("hideTaskbar",true);
        pending=0;
    } else if (!live && !active && !pending && poll.interval()==100) {
        emit failed("Не удалось запустить скрытие панели");
    }
    poll.setInterval(400);
    if (active==live) return;
    active=live;
    if (!live) config().setValue("hideTaskbar",false);
    emit changed();
}

void Taskbar::setHidden(bool hide) {
    if (testing || pending) return;
    if (!hide) {
        HANDLE stop=OpenEventW(EVENT_MODIFY_STATE,FALSE,guardName);
        if (stop) { SetEvent(stop); CloseHandle(stop); }
        config().setValue("hideTaskbar",false);
        sync();
        return;
    }
    if (running()) {
        config().setValue("hideTaskbar",true);
        sync();
        return;
    }
    auto exe=QCoreApplication::applicationDirPath()+"/CaelestiaOnly.exe";
    if (!QFileInfo::exists(exe) || !QProcess::startDetached(exe,{"--watch",QString::number(GetCurrentProcessId())})) {
        emit failed("Не найден или не запускается CaelestiaOnly.exe");
        return;
    }
    // Save the requested mode even if the shell exits before the first poll.
    config().setValue("hideTaskbar",true);
    pending=30;
    poll.start(100);
}
