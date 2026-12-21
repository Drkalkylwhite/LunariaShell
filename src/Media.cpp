#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include <QVariantMap>
#include <QImage>
#include <QBuffer>
#include <QPainter>
#include <QPainterPath>

QVariantMap readTrack(const QString &command, const QVariantMap &previous) {
    using namespace winrt::Windows::Media::Control;
    QVariantMap result;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
        auto manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        auto session = manager.GetCurrentSession();
        if (!session) return {};
        if (command == "play") session.TryTogglePlayPauseAsync().get();
        if (command == "next") session.TrySkipNextAsync().get();
        if (command == "previous") session.TrySkipPreviousAsync().get();
        auto details = session.TryGetMediaPropertiesAsync().get();
        auto line = session.GetTimelineProperties();
        result["title"] = QString::fromWCharArray(details.Title().c_str());
        result["album"] = QString::fromWCharArray(details.AlbumTitle().c_str());
        result["artist"] = QString::fromWCharArray(details.Artist().c_str());
        result["playing"] = session.GetPlaybackInfo().PlaybackStatus() ==
            GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        result["position"] = int((line.Position()-line.StartTime()).count()/10000000);
        result["duration"] = int((line.EndTime()-line.StartTime()).count()/10000000);
        if (previous["title"] == result["title"] && previous["artist"] == result["artist"]) {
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
                    auto image = QImage::fromData(bytes);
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
