#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <windows.h>
#include <appmodel.h>
#include "Inbox.h"
#include <QSettings>
#include <QDateTime>
#include <QSet>
#include <QtConcurrentRun>

namespace {
using namespace winrt::Windows::UI::Notifications;
using namespace winrt::Windows::UI::Notifications::Management;
using Access=UserNotificationListenerAccessStatus;

QSettings prefs() {
    return QSettings(QSettings::IniFormat,QSettings::UserScope,"CaelestiaWin","Inbox");
}
QString text(const winrt::hstring &value) { return QString::fromWCharArray(value.c_str()); }

QVariantMap fetch(const QStringList &remove) {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Guard { ~Guard(){winrt::uninit_apartment();} } guard;
        auto listener=UserNotificationListener::Current();
        if (listener.GetAccessStatus()!=Access::Allowed) return {{"denied",true}};
        QVariantList result;
        auto notifications=listener.GetNotificationsAsync(NotificationKinds::Toast).get();
        for (auto const &n : notifications) {
            try {
                auto when=winrt::clock::to_sys(n.CreationTime());
                qint64 ms=std::chrono::duration_cast<std::chrono::milliseconds>(when.time_since_epoch()).count();
                auto key=QString::number(n.Id())+"-"+QString::number(ms);
                if (remove.contains(key)) { listener.RemoveNotification(n.Id()); continue; }
                auto binding=n.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric());
                if (!binding) continue;
                QStringList lines;
                for (auto const &line : binding.GetTextElements()) {
                    auto s=text(line.Text()).trimmed();
                    if (!s.isEmpty()) lines << s;
                }
                if (lines.isEmpty()) continue;
                QString app="Windows";
                try { app=text(n.AppInfo().DisplayInfo().DisplayName()); } catch (...) {}
                const auto title=lines.takeFirst();
                result << QVariantMap{{"app",app},{"title",title},{"detail",lines.join("\n")},
                                     {"key",key},{"stamp",ms},{"system",true}};
            } catch (const winrt::hresult_error &) { /* A toast may disappear mid-read. */ }
        }
        return {{"items",result}};
    } catch (const winrt::hresult_error &) { return {{"error",true}}; }
}
}

Inbox::Inbox(bool preview) : demo(preview) {
    UINT32 length=0;
    packaged=GetCurrentPackageFullName(&length,nullptr)==ERROR_INSUFFICIENT_BUFFER;
    timer.setInterval(2000);
    connect(&timer,&QTimer::timeout,this,&Inbox::refresh);
    connect(&job,&QFutureWatcher<QVariantMap>::finished,this,[this] {
        if (!connected) return;
        auto response=job.result();
        if (response.contains("denied")) {
            disconnectListener();
            status="Доступ отозван в Windows";
            emit changed();
            return;
        }
        if (response.contains("error")) {
            status="Не удалось обновить уведомления";
            emit changed();
            return;
        }
        auto next=response["items"].toList();
        QVariantMap newest;
        bool arrived=false;
        if (!initial) {
            QSet<QString> previous;
            for (const auto &row : std::as_const(items)) previous.insert(row.toMap()["key"].toString());
            for (const auto &row : std::as_const(next)) {
                const auto m = row.toMap();
                if (!previous.contains(m["key"].toString())) {
                    arrived = true;
                    newest = m;
                    break;
                }
            }
        }
        initial=false;
        if (next!=items || !status.isEmpty()) {
            items=next; status.clear(); emit changed();
        }
        if (arrived) {
            emit received();
            if (!newest.isEmpty())
                emit toastArrived(newest["app"].toString(), newest["title"].toString(), newest["detail"].toString());
        }
        if (!pending.isEmpty()) load();
    });
    if (demo) {
        const auto now=QDateTime::currentMSecsSinceEpoch();
        auto sample=[this,now](QString app,QString title,QString detail,int ago) {
            items << QVariantMap{{"app",app},{"title",title},{"detail",detail},
                {"key",QString::number(ago)},{"stamp",now-ago*60000},{"system",true}};
        };
        sample("Календарь","Встреча через 15 минут","Обсуждение нового макета",1);
        sample("Музыка","Плейлист доступен офлайн","Вечерняя подборка",8);
        sample("Календарь","Событие добавлено","Завтра в 10:00",24);
        connected=true;
        return;
    }
    if (!packaged) status="Для уведомлений других приложений Windows используйте пакет MSIX (или откройте Центр Windows)";
    else if (prefs().value("enabled",false).toBool()) {
        try {
            if (UserNotificationListener::Current().GetAccessStatus()==Access::Allowed) enable();
        } catch (...) { status="Служба Windows недоступна"; }
    }
}

void Inbox::request() {
    if (demo || !packaged || connected) return;
    try {
        auto operation=UserNotificationListener::Current().RequestAccessAsync();
        status="Ожидание разрешения Windows"; emit changed();
        auto wait=new QTimer(this);
        connect(wait,&QTimer::timeout,this,[this,wait,operation] {
            try {
                if (operation.Status()==winrt::Windows::Foundation::AsyncStatus::Started) return;
                wait->stop(); wait->deleteLater();
                if (operation.GetResults()==Access::Allowed) { enable(); return; }
                status="Нет доступа. Проверьте конфиденциальность уведомлений";
            } catch (...) {
                wait->stop(); wait->deleteLater();
                status="Windows не предоставила доступ";
            }
            emit changed();
        });
        wait->start(200);
    } catch (...) {
        status="Не удалось открыть запрос доступа Windows";
        emit changed();
    }
}
void Inbox::enable() {
    prefs().setValue("enabled",true);
    connected=true; initial=true; status.clear();
    emit changed(); timer.start(); load();
}
void Inbox::disconnectListener() {
    if (demo) return;
    prefs().setValue("enabled",false);
    connected=false; timer.stop(); pending.clear(); items.clear(); status.clear();
    emit changed();
}
void Inbox::remove(QString key) {
    if (!connected || demo) return;
    pending << key;
    load();
}
void Inbox::clear() {
    if (!connected || demo) return;
    for (const auto &row : std::as_const(items)) pending << row.toMap()["key"].toString();
    load();
}
void Inbox::refresh() { if (connected && !demo) load(); }
void Inbox::load() {
    if (job.isRunning()) return;
    job.setFuture(QtConcurrent::run(fetch,std::exchange(pending,QStringList{})));
}
