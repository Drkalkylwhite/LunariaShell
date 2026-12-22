#pragma once
#include <QVariantMap>
#include <QtGlobal>
#include <cmath>

// SMTC publishes position snapshots, not a continuous clock. Keep the last
// authoritative sample and advance from it using a monotonic clock.
class MediaTimeline {
public:
    double position(qint64 now) const {
        const double elapsed=playing ? qMax<qint64>(0, now-anchorMs)/1000.0*rate : 0;
        return qBound(0.0,base+elapsed,duration);
    }
    bool advancing(qint64 now) const { return playing && rate>0 && position(now)<duration; }
    void sync(const QVariantMap &old, const QVariantMap &next, qint64 now, qint64 wallNow) {
        const double prior=position(now);
        const double raw=qMax(0.0,next.value("position").toDouble());
        const double nextDuration=qMax(0.0,next.value("duration").toDouble());
        const auto stamp=next.value("timelineStamp").toLongLong();
        const bool sameTrack=!next.value("sessionId").toString().isEmpty() &&
            old.value("sessionId")==next.value("sessionId") &&
            old.value("title")==next.value("title") && old.value("artist")==next.value("artist") &&
            old.value("album")==next.value("album");
        const bool newSample=old.value("position")!=next.value("position") ||
                             old.value("timelineStamp")!=next.value("timelineStamp");
        const bool nextPlaying=next.value("playing").toBool() && nextDuration>0;
        double nextRate=next.value("playbackRate",1.0).toDouble();
        if (!std::isfinite(nextRate) || nextRate<=0 || nextRate>16) nextRate=1;
        double suggested=raw;
        // LastUpdatedTime is wall-clock time; only use it for the initial
        // sample correction. All onward extrapolation is monotonic.
        if (nextPlaying && stamp>0 && stamp<=wallNow && (!sameTrack || playing))
            suggested+=qMin<double>(nextDuration, (wallNow-stamp)/1000.0*nextRate);
        if (next.contains("confirmedSeek")) {
            base=next.value("confirmedSeek").toDouble();
        } else if (!sameTrack) {
            // Metadata often arrives before the new track's timeline.
            base=(!old.isEmpty() && !newSample && old.value("sessionId")==next.value("sessionId")) ? 0 : suggested;
        } else if (newSample) {
            // Avoid tiny visible jumps when a player periodically resyncs.
            base=playing && nextPlaying && std::abs(prior-suggested)<0.35 ? prior : suggested;
        } else {
            // Identical old snapshots must never rewind a moving clock.
            // Pause/resume also freezes/restarts the current position.
            base=prior;
        }
        duration=nextDuration;
        base=qBound(0.0,base,duration);
        anchorMs=now;
        playing=nextPlaying;
        rate=nextRate;
    }
private:
    double base=0,duration=0,rate=1;
    qint64 anchorMs=0;
    bool playing=false;
};
