#include <bl_timeline/multi_cam.hpp>

#include <algorithm>

namespace bl {

std::optional<size_t> MultiCamClip::angleAt(const Time& t) const {
    for (const auto& seg : segments) {
        if (t >= seg.start && t < seg.end) {
            if (seg.angleIndex < angles.size()) return seg.angleIndex;
            return std::nullopt;
        }
    }
    // Default to first angle if no segment covers t.
    if (!angles.empty()) return 0;
    return std::nullopt;
}

bool MultiCamClip::switchAngle(const Time& t, size_t angleIndex) {
    if (angleIndex >= angles.size()) return false;
    if (segments.empty()) {
        // Create initial segment covering the whole duration.
        if (duration.ticks <= 0) return false;
        MultiCamSegment seg;
        seg.start = Time{0, duration.rate};
        seg.end = Time{duration.ticks, duration.rate};
        seg.angleIndex = 0;
        segments.push_back(seg);
    }
    // Find the segment containing t (allow the right boundary to attach to
    // the following segment instead of creating a zero-length piece).
    for (size_t i = 0; i < segments.size(); ++i) {
        if (t > segments[i].start && t < segments[i].end) {
            if (segments[i].angleIndex == angleIndex) return true; // no change
            // Split the segment at t.
            MultiCamSegment right = segments[i];
            right.start = t;
            right.angleIndex = angleIndex;
            segments[i].end = t;
            segments.insert(segments.begin() + static_cast<ptrdiff_t>(i + 1), right);
            // Drop any zero-length segments that may have resulted.
            segments.erase(std::remove_if(segments.begin(), segments.end(),
                [](const MultiCamSegment& s) { return s.start.ticks >= s.end.ticks; }),
                segments.end());
            return true;
        }
        if (t == segments[i].start && i > 0) {
            // At an existing boundary: just change the angle of the segment
            // starting here, if different.
            if (segments[i].angleIndex == angleIndex) return true;
            segments[i].angleIndex = angleIndex;
            return true;
        }
    }
    // t at or beyond the last segment's end: append if within duration.
    if (!segments.empty() && t >= segments.back().end && t < Time{duration.ticks, duration.rate}) {
        MultiCamSegment seg;
        seg.start = t;
        seg.end = Time{duration.ticks, duration.rate};
        seg.angleIndex = angleIndex;
        segments.push_back(seg);
        return true;
    }
    return false;
}

Sequence MultiCamClip::flatten() const {
    Sequence seq;
    seq.name = name;
    seq.addVideoTrack("V1");
    seq.addAudioTrack("A1");

    // Create a clip for each segment.
    for (const auto& seg : segments) {
        if (seg.angleIndex >= angles.size()) continue;
        if (seg.end.ticks <= seg.start.ticks) continue;
        const auto& angle = angles[seg.angleIndex];
        Clip c;
        c.id = "mc_" + std::to_string(seg.angleIndex) + "_" +
               std::to_string(seg.start.ticks);
        c.source.mediaItemId = angle.mediaItemId;
        c.timelineStart = seg.start;
        c.timelineDuration = seg.end - seg.start;
        c.hasVideo = true;
        c.hasAudio = false;
        seq.videoTracks[0].addClip(c);
    }
    return seq;
}

// --- JSON serialization ---

void to_json(nlohmann::json& j, const MultiCamAngle& a) {
    j = nlohmann::json{
        {"mediaItemId", a.mediaItemId},
        {"label", a.label}
    };
}

void from_json(const nlohmann::json& j, MultiCamAngle& a) {
    a.mediaItemId = j.value("mediaItemId", std::string());
    a.label = j.value("label", std::string());
}

void to_json(nlohmann::json& j, const MultiCamSegment& s) {
    j = nlohmann::json{
        {"start", {{"ticks", s.start.ticks}, {"rate", {{"num", s.start.rate.num}, {"den", s.start.rate.den}}}}},
        {"end", {{"ticks", s.end.ticks}, {"rate", {{"num", s.end.rate.num}, {"den", s.end.rate.den}}}}},
        {"angleIndex", s.angleIndex}
    };
}

void from_json(const nlohmann::json& j, MultiCamSegment& s) {
    if (j.contains("start")) {
        const auto& st = j.at("start");
        s.start = Time{st.value("ticks", int64_t(0)),
                       Rational{st.at("rate").value("num", int32_t(1)),
                                static_cast<uint32_t>(st.at("rate").value("den", uint32_t(1)))}};
    }
    if (j.contains("end")) {
        const auto& en = j.at("end");
        s.end = Time{en.value("ticks", int64_t(0)),
                     Rational{en.at("rate").value("num", int32_t(1)),
                              static_cast<uint32_t>(en.at("rate").value("den", uint32_t(1)))}};
    }
    s.angleIndex = j.value("angleIndex", size_t(0));
}

void to_json(nlohmann::json& j, const MultiCamClip& c) {
    j = nlohmann::json{
        {"id", c.id},
        {"name", c.name},
        {"angles", c.angles},
        {"segments", c.segments},
        {"referenceAudioItemId", c.referenceAudioItemId},
        {"syncOffsets", c.syncOffsets},
        {"duration", {{"ticks", c.duration.ticks}, {"rate", {{"num", c.duration.rate.num}, {"den", c.duration.rate.den}}}}}
    };
}

void from_json(const nlohmann::json& j, MultiCamClip& c) {
    c.id = j.value("id", std::string());
    c.name = j.value("name", std::string());
    if (j.contains("angles")) {
        for (const auto& a : j.at("angles")) {
            MultiCamAngle ma;
            from_json(a, ma);
            c.angles.push_back(ma);
        }
    }
    if (j.contains("segments")) {
        for (const auto& s : j.at("segments")) {
            MultiCamSegment ms;
            from_json(s, ms);
            c.segments.push_back(ms);
        }
    }
    c.referenceAudioItemId = j.value("referenceAudioItemId", std::string());
    if (j.contains("syncOffsets")) {
        for (const auto& o : j.at("syncOffsets")) {
            c.syncOffsets.push_back(o.get<int64_t>());
        }
    }
    if (j.contains("duration")) {
        const auto& d = j.at("duration");
        c.duration = Duration{d.value("ticks", int64_t(0)),
                             Rational{d.at("rate").value("num", int32_t(1)),
                                      static_cast<uint32_t>(d.at("rate").value("den", uint32_t(1)))}};
    }
}

} // namespace bl