#include <objbase.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Playback.h>
#include "Services.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <winrt/Windows.Storage.Streams.h>
#include <QVariantList>
#include <QVariantMap>
#include <QImage>
#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <atomic>
#include <memory>
#include <vector>
#include <algorithm>

namespace {
QString cleanAppLabel(const QString &aumid) {
    QString s = aumid;
    if (s.contains('!')) s = s.section('!', 0, 0);
    if (s.contains('\\')) s = s.section('\\', -1);
    if (s.endsWith(".exe", Qt::CaseInsensitive)) s.chop(4);
    if (s.contains('.')) s = s.section('.', -1);
    if (!s.isEmpty()) s[0] = s[0].toUpper();
    return s.isEmpty() ? QStringLiteral("Плеер") : s;
}
}

// Only the serialized media worker accesses WinRT objects. Event callbacks
// retain just an atomic flag, never Services or a GUI-thread object.
using namespace winrt::Windows::Media::Control;
struct MediaMonitor {
    using Manager = GlobalSystemMediaTransportControlsSessionManager;
    using Session = GlobalSystemMediaTransportControlsSession;
    struct Subscription {
        Session session;
        Session::MediaPropertiesChanged_revoker metadata;
        Session::PlaybackInfoChanged_revoker playback;
        Session::TimelinePropertiesChanged_revoker timeline;
    };
    std::shared_ptr<std::atomic_bool> dirty = std::make_shared<std::atomic_bool>(false);
    Manager manager{nullptr};
    CO_MTA_USAGE_COOKIE mtaCookie=nullptr;
    ~MediaMonitor() {
        reset();
        if (mtaCookie) CoDecrementMTAUsage(mtaCookie);
    }
    Manager::SessionsChanged_revoker sessionsChanged;
    Manager::CurrentSessionChanged_revoker currentChanged;
    std::vector<Subscription> subscriptions;

    auto callback() const {
        return [flag=dirty](auto const &, auto const &) noexcept {
            flag->store(true, std::memory_order_relaxed);
        };
    }
    void reset() {
        subscriptions.clear();
        sessionsChanged.revoke();
        currentChanged.revoke();
        manager=nullptr;
    }
    auto sessions() {
        if (!manager) {
            if (!mtaCookie) winrt::check_hresult(CoIncrementMTAUsage(&mtaCookie));
            manager=Manager::RequestAsync().get();
            sessionsChanged=manager.SessionsChanged(winrt::auto_revoke, callback());
            currentChanged=manager.CurrentSessionChanged(winrt::auto_revoke, callback());
        }
        auto all=manager.GetSessions();
        std::erase_if(subscriptions, [&](auto const &sub) {
            for (auto const &session : all)
                if (session==sub.session) return false;
            return true;
        });
        for (auto const &session : all) {
            if (std::any_of(subscriptions.begin(),subscriptions.end(),[&](auto const &sub) {
                return session==sub.session;
            })) continue;
            subscriptions.push_back({session,
                session.MediaPropertiesChanged(winrt::auto_revoke,callback()),
                session.PlaybackInfoChanged(winrt::auto_revoke,callback()),
                session.TimelinePropertiesChanged(winrt::auto_revoke,callback())});
        }
        return all;
    }
};
std::shared_ptr<MediaMonitor> createMediaMonitor() { return std::make_shared<MediaMonitor>(); }
bool consumeMediaEvent(const std::shared_ptr<MediaMonitor> &monitor) {
    return monitor && monitor->dirty->exchange(false, std::memory_order_relaxed);
}

QVariantMap readTrack(const QString &command, const QVariantMap &previous, const QString &preferredId,
                      const std::shared_ptr<MediaMonitor> &monitor) {
    using namespace winrt::Windows::Media::Control;
    QVariantMap result;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
        auto allSessions = monitor->sessions();
        auto manager = monitor->manager;
        QVariantList players;
        GlobalSystemMediaTransportControlsSession session{nullptr};
        for (uint32_t i = 0; i < allSessions.Size(); ++i) {
            auto s = allSessions.GetAt(i);
            const auto sid = QString::fromWCharArray(s.SourceAppUserModelId().c_str());
            const bool isPlaying = s.GetPlaybackInfo().PlaybackStatus() ==
                GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            players << QVariantMap{{"id", sid}, {"label", cleanAppLabel(sid)}, {"playing", isPlaying}};
            if (!preferredId.isEmpty() && sid == preferredId) session = s;
        }
        if (!session) session = manager.GetCurrentSession();
        if (!session && allSessions.Size() > 0) session = allSessions.GetAt(0);
        if (!session) return {};

        QVariant confirmedSeek;
        if (command == "play") session.TryTogglePlayPauseAsync().get();
        else if (command == "next") session.TrySkipNextAsync().get();
        else if (command == "previous") session.TrySkipPreviousAsync().get();
        else if (command.startsWith("seek:")) {
            const double sec = command.mid(5).toDouble();
            auto line = session.GetTimelineProperties();
            const int64_t targetTicks = line.StartTime().count() + int64_t(sec * 10000000.0);
            if (session.TryChangePlaybackPositionAsync(targetTicks).get()) confirmedSeek=sec;
        }

        auto details = session.TryGetMediaPropertiesAsync().get();
        auto line = session.GetTimelineProperties();
        auto pb = session.GetPlaybackInfo();
        const auto sid = QString::fromWCharArray(session.SourceAppUserModelId().c_str());
        result["sessionId"] = sid;
        result["playerLabel"] = cleanAppLabel(sid);
        result["players"] = players;
        result["title"] = QString::fromWCharArray(details.Title().c_str());
        result["album"] = QString::fromWCharArray(details.AlbumTitle().c_str());
        result["artist"] = QString::fromWCharArray(details.Artist().c_str());
        result["playing"] = pb.PlaybackStatus() ==
            GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        result["canSeek"] = pb.Controls() ? pb.Controls().IsPlaybackPositionEnabled() : false;
        result["position"] = double((line.Position()-line.StartTime()).count())/10000000.0;
        result["duration"] = qMax(0.0,double((line.EndTime()-line.StartTime()).count())/10000000.0);
        result["timelineStamp"] = qint64(std::chrono::duration_cast<std::chrono::milliseconds>(
            winrt::clock::to_sys(line.LastUpdatedTime()).time_since_epoch()).count());
        auto rate=pb.PlaybackRate();
        result["playbackRate"]=rate ? rate.Value() : 1.0;
        if (confirmedSeek.isValid()) result["confirmedSeek"]=confirmedSeek;
        if (previous["title"] == result["title"] && previous["artist"] == result["artist"] &&
            previous["sessionId"] == result["sessionId"] && previous["album"] == result["album"]) {
            result["cover"] = previous.value("cover");
        } else if (auto thumbnail = details.Thumbnail()) {
            try {
                using namespace winrt::Windows::Storage::Streams;
                auto stream = thumbnail.OpenReadAsync().get();
                if (stream.Size() > 0 && stream.Size() <= 5000000) {
                    const auto size = uint32_t(stream.Size());
                    DataReader reader(stream);
                    auto length = reader.LoadAsync(size).get();
                    QByteArray bytes(int(length),Qt::Uninitialized);
                    auto ptr = reinterpret_cast<uint8_t *>(bytes.data());
                    reader.ReadBytes(winrt::array_view<uint8_t>(ptr, ptr+length));
                    QBuffer input(&bytes);
                    input.open(QIODevice::ReadOnly);
                    QImageReader decoder(&input);
                    const QSize dimensions = decoder.size();
                    const int sourceSide = qMin(dimensions.width(), dimensions.height());
                    // The existing 360 px disc cannot benefit from a full-size
                    // multi-megapixel thumbnail. Crop/scale during decode where
                    // supported; QImageReader also handles plugin fallbacks.
                    if (sourceSide > 720) {
                        decoder.setClipRect(QRect((dimensions.width()-sourceSide)/2,
                                                  (dimensions.height()-sourceSide)/2,
                                                  sourceSide, sourceSide));
                        decoder.setScaledSize(QSize(720, 720));
                    }
                    const QImage image = decoder.read();
                    if (!image.isNull()) {
                        QByteArray jpg;
                        QBuffer buffer(&jpg);
                        buffer.open(QIODevice::WriteOnly);
                        QImage disc(360,360,QImage::Format_ARGB32_Premultiplied);
                        disc.fill(Qt::transparent);
                        QPainter paint(&disc);
                        paint.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
                        QPainterPath edge;
                        edge.addEllipse(QRectF(0,0,360,360));
                        paint.setClipPath(edge);
                        const int side=qMin(image.width(),image.height());
                        paint.drawImage(disc.rect(),image,QRect((image.width()-side)/2,(image.height()-side)/2,side,side));
                        paint.end();
                        disc.save(&buffer,"PNG");
                        result["cover"] = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(jpg.toBase64());
                    }
                }
            } catch (const winrt::hresult_error &) { /* Metadata works without a thumbnail. */ }
        }
    } catch (const winrt::hresult_error &) {
        // Revoke while an apartment is active, even on a failed request.
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            monitor->reset();
            winrt::uninit_apartment();
        } catch (...) {}
        result["error"] = true;
    }
    return result;
}

// Publish a silent test-only Windows media session. No audio is played,
// and the normal 1.4 s fallback is disabled to prove event-driven updates.
int Services::liveMediaTest() {
    using namespace winrt::Windows::Media;
    using namespace winrt::Windows::Media::Playback;
    try {
        MediaPlayer player;
        player.CommandManager().IsEnabled(false);
        auto controls=player.SystemMediaTransportControls();
        controls.IsEnabled(true);
        controls.IsPlayEnabled(true);
        controls.IsPauseEnabled(true);
        controls.PlaybackStatus(MediaPlaybackStatus::Paused);
        auto display=controls.DisplayUpdater();
        display.Type(MediaPlaybackType::Music);
        auto setTitle=[&](const wchar_t *title) {
            display.MusicProperties().Title(title);
            display.MusicProperties().Artist(L"Lunaria QA");
            display.Update();
        };
        setTitle(L"Lunaria QA A");
        Services svc(false);
        svc.poll.stop();
        int notices=0;
        QObject::connect(&svc,&Services::notice,&svc,[&](const QString &) { ++notices; });
        auto wait=[&](auto condition, int ms) {
            QElapsedTimer clock; clock.start();
            while (!condition() && clock.elapsed()<ms) {
                QCoreApplication::processEvents(QEventLoop::AllEvents,20);
                QThread::msleep(10);
            }
            return condition();
        };
        // Identify the synthetic session from the returned player roster.
        if (!wait([&]{return !svc.media.value("players").toList().isEmpty();},6000)) {
            qInfo()<<"Media test: no media sessions"; return 61;
        }
        QString id;
        for (auto const &entry : svc.media.value("players").toList()) {
            auto candidate=entry.toMap()["id"].toString();
            if (candidate.contains("CaelestiaWin",Qt::CaseInsensitive) ||
                candidate.contains("Lunaria",Qt::CaseInsensitive)) { id=candidate; break; }
        }
        if (!id.isEmpty()) svc.selectPlayer(id);
        if (!wait([&]{return svc.media.value("title").toString()=="Lunaria QA A";},6000)) {
            qInfo()<<"Media test: synthetic session not selected"; return 62;
        }
        QElapsedTimer delay; delay.start();
        setTitle(L"Lunaria QA B");
        bool changed=wait([&]{return svc.media.value("title").toString()=="Lunaria QA B";},3000);
        const auto elapsed=delay.elapsed();
        qInfo()<<"Media event test: metadata updated"<<changed<<"ms"<<elapsed<<"notices"<<notices;
        if (!changed || notices!=0) return 63;
        // Set one timeline snapshot, then leave it untouched. The same
        // Services property bound to the QML progress bar must keep moving.
        SystemMediaTransportControlsTimelineProperties props;
        props.StartTime(std::chrono::seconds(0));
        props.EndTime(std::chrono::seconds(120));
        props.MinSeekTime(std::chrono::seconds(0));
        props.MaxSeekTime(std::chrono::seconds(120));
        props.Position(std::chrono::seconds(10));
        controls.UpdateTimelineProperties(props);
        controls.PlaybackStatus(MediaPlaybackStatus::Playing);
        if (!wait([&]{return svc.media.value("playing").toBool() &&
                             svc.media.value("duration").toDouble()==120;},5000)) {
            qInfo()<<"Media timeline test: synthetic playing state not received"; return 65;
        }
        int ticks=0;
        QObject::connect(&svc,&Services::mediaPositionChanged,&svc,[&]{++ticks;});
        const double start=svc.mediaPosition();
        wait([]{return false;},6500);
        const double delta=svc.mediaPosition()-start;
        const double raw=svc.media.value("position").toDouble();
        bool clockOk=delta>=6.3 && delta<=6.8 && ticks>=25 && std::abs(raw-10.0)<0.001;
        qInfo()<<"Media timeline: static source"<<raw<<"progressed"<<delta<<"seconds, UI ticks"<<ticks;
        controls.PlaybackStatus(MediaPlaybackStatus::Paused);
        const bool gotPaused=wait([&]{return !svc.media.value("playing").toBool();},3000);
        const double frozen=svc.mediaPosition();
        wait([]{return false;},1200);
        const bool pauseOk=gotPaused && std::abs(svc.mediaPosition()-frozen)<0.05;
        props.Position(std::chrono::seconds(42));
        controls.UpdateTimelineProperties(props);
        const bool seekOk=wait([&]{return std::abs(svc.mediaPosition()-42)<0.1;},3000);
        controls.PlaybackStatus(MediaPlaybackStatus::Playing);
        const bool resumeOk=wait([&]{return svc.media.value("playing").toBool()&&svc.mediaPosition()>43;},3000);
        qInfo()<<"Media timeline: paused"<<pauseOk<<"external seek"<<seekOk<<"resumed"<<resumeOk<<"notices"<<notices;
        controls.IsEnabled(false);
        return clockOk && pauseOk && seekOk && resumeOk && notices==0 ? 0 : 66;
    } catch (const winrt::hresult_error &e) {
        qInfo()<<"Media test: Windows error"<<QString::fromWCharArray(e.message().c_str()); return 64;
    }
}
