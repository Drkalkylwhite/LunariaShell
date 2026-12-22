#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include <QVariantList>
#include <QVariantMap>
#include <QImage>
#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>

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

QVariantMap readTrack(const QString &command, const QVariantMap &previous, const QString &preferredId) {
    using namespace winrt::Windows::Media::Control;
    QVariantMap result;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
        auto manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        auto allSessions = manager.GetSessions();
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

        if (command == "play") session.TryTogglePlayPauseAsync().get();
        else if (command == "next") session.TrySkipNextAsync().get();
        else if (command == "previous") session.TrySkipPreviousAsync().get();
        else if (command.startsWith("seek:")) {
            const double sec = command.mid(5).toDouble();
            auto line = session.GetTimelineProperties();
            const int64_t targetTicks = line.StartTime().count() + int64_t(sec * 10000000.0);
            session.TryChangePlaybackPositionAsync(targetTicks).get();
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
        result["position"] = int((line.Position()-line.StartTime()).count()/10000000);
        result["duration"] = int((line.EndTime()-line.StartTime()).count()/10000000);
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
        result["error"] = true;
    }
    return result;
}
