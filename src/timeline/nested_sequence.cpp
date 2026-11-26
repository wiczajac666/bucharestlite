#include <bl_timeline/nested_sequence.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace bl {

void to_json(nlohmann::json& j, const NestedSequence& ns) {
    j = nlohmann::json::object();
    j["id"] = ns.id;
    j["sequence"] = ns.sequence;
}

void from_json(const nlohmann::json& j, NestedSequence& ns) {
    ns.id = j.value("id", std::string{});
    if (j.contains("sequence")) {
        from_json(j.at("sequence"), ns.sequence);
    }
}

std::vector<NestedSequence> loadNestedSequences(const nlohmann::json& extensions) {
    std::vector<NestedSequence> out;
    if (!extensions.is_object() || !extensions.contains("sequences")) return out;
    const auto& arr = extensions.at("sequences");
    if (!arr.is_array()) return out;
    for (const auto& e : arr) {
        try {
            NestedSequence ns;
            from_json(e, ns);
            if (!ns.id.empty()) out.push_back(std::move(ns));
        } catch (...) {
            // skip malformed entries
        }
    }
    return out;
}

void storeNestedSequences(nlohmann::json& extensions,
                          const std::vector<NestedSequence>& seqs) {
    if (!extensions.is_object()) extensions = nlohmann::json::object();
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& ns : seqs) {
        nlohmann::json j;
        to_json(j, ns);
        arr.push_back(std::move(j));
    }
    if (arr.empty()) {
        extensions.erase("sequences");
    } else {
        extensions["sequences"] = std::move(arr);
    }
}

// --- helpers --------------------------------------------------------------

static SpeedRemap composeSpeed(const SpeedRemap& a, const SpeedRemap& b) {
    SpeedRemap r;
    r.rateNum = static_cast<int32_t>(
        static_cast<int64_t>(a.rateNum) * b.rateNum);
    r.rateDen = static_cast<int32_t>(
        static_cast<int64_t>(a.rateDen) * b.rateDen);
    r.reversed = a.reversed ^ b.reversed;
    if (r.rateNum <= 0) r.rateNum = 1;
    if (r.rateDen <= 0) r.rateDen = 1;
    return r;
}

static const NestedSequence* findNested(
    const std::vector<NestedSequence>& registry,
    const std::string& id) {
    for (const auto& ns : registry) {
        if (ns.id == id) return &ns;
    }
    return nullptr;
}

static VideoTrack cloneVideoTrackShell(const VideoTrack& src) {
    VideoTrack t(src.name(), src.kind());
    t.setMuted(src.muted());
    t.setSoloed(src.soloed());
    t.setLocked(src.locked());
    t.setHidden(src.hidden());
    t.setGain(src.gain());
    t.setPan(src.pan());
    if (src.hasCustomHeight()) t.setHeight(src.height());
    for (const auto& e : src.effects()) t.addEffect(e);
    return t;
}

static AudioTrack cloneAudioTrackShell(const AudioTrack& src) {
    AudioTrack t(src.name(), src.kind());
    t.setMuted(src.muted());
    t.setSoloed(src.soloed());
    t.setLocked(src.locked());
    t.setHidden(src.hidden());
    t.setGain(src.gain());
    t.setPan(src.pan());
    if (src.hasCustomHeight()) t.setHeight(src.height());
    for (const auto& e : src.effects()) t.addEffect(e);
    return t;
}

static Sequence flattenSequence(const Sequence& seq,
                               const std::vector<NestedSequence>& registry,
                               int depthLimit, int depth);

// --- nestSelectedClips -----------------------------------------------------

std::optional<NestedSequence> nestSelectedClips(
    Sequence& seq, const std::vector<ClipId>& ids, std::string nsId,
    std::string name, ClipId nestedClipId) {
    // Collect selected clips.
    struct Sel {
        ClipId id;
        bool video;
        size_t track;
        size_t index;
        Clip clip;
    };
    std::vector<Sel> selected;
    for (size_t t = 0; t < seq.videoTracks.size(); ++t) {
        for (size_t i = 0; i < seq.videoTracks[t].clips().size(); ++i) {
            const Clip& c = seq.videoTracks[t].clips()[i];
            if (std::find(ids.begin(), ids.end(), c.id) != ids.end()) {
                selected.push_back({c.id, true, t, i, c});
            }
        }
    }
    for (size_t t = 0; t < seq.audioTracks.size(); ++t) {
        for (size_t i = 0; i < seq.audioTracks[t].clips().size(); ++i) {
            const Clip& c = seq.audioTracks[t].clips()[i];
            if (std::find(ids.begin(), ids.end(), c.id) != ids.end()) {
                selected.push_back({c.id, false, t, i, c});
            }
        }
    }
    if (selected.empty()) return std::nullopt;

    // Earliest selected clip by timeline start.
    size_t ei = 0;
    for (size_t i = 1; i < selected.size(); ++i) {
        const Clip& a = selected[i].clip;
        const Clip& b = selected[ei].clip;
        if (a.timelineStart < b.timelineStart) {
            ei = i;
        } else if (a.timelineStart == b.timelineStart) {
            if (selected[i].video && !selected[ei].video) {
                ei = i;
            } else if (selected[i].video == selected[ei].video) {
                if (selected[i].track < selected[ei].track) {
                    ei = i;
                } else if (selected[i].track == selected[ei].track &&
                           selected[i].index < selected[ei].index) {
                    ei = i;
                }
            }
        }
    }

    // Extent.
    Time minStart = selected[0].clip.timelineStart;
    Time maxEnd = selected[0].clip.timelineStart +
                  selected[0].clip.timelineDuration;
    for (const auto& s : selected) {
        if (s.clip.timelineStart < minStart) minStart = s.clip.timelineStart;
        Time end = s.clip.timelineStart + s.clip.timelineDuration;
        if (end > maxEnd) maxEnd = end;
    }
    Duration extent = maxEnd - minStart;

    // Remove selected clips from seq.
    for (const auto& s : selected) {
        if (s.video) {
            if (s.track < seq.videoTracks.size())
                seq.videoTracks[s.track].removeClip(s.id);
        } else {
            if (s.track < seq.audioTracks.size())
                seq.audioTracks[s.track].removeClip(s.id);
        }
    }

    // Build sub-sequence.
    NestedSequence ns;
    ns.id = nsId;
    ns.sequence.name = name;
    ns.sequence.settings = seq.settings;

    // Video tracks in sub-sequence.
    bool hasVideoSel = false;
    size_t minVideoTrack = 0, maxVideoTrack = 0;
    for (const auto& s : selected) {
        if (!s.video) continue;
        if (!hasVideoSel) {
            minVideoTrack = maxVideoTrack = s.track;
            hasVideoSel = true;
        } else {
            if (s.track < minVideoTrack) minVideoTrack = s.track;
            if (s.track > maxVideoTrack) maxVideoTrack = s.track;
        }
    }
    if (hasVideoSel) {
        size_t nTracks = maxVideoTrack - minVideoTrack + 1;
        ns.sequence.videoTracks.resize(nTracks);
        for (size_t i = minVideoTrack; i <= maxVideoTrack; ++i) {
            size_t sub = i - minVideoTrack;
            if (i < seq.videoTracks.size()) {
                ns.sequence.videoTracks[sub] = cloneVideoTrackShell(seq.videoTracks[i]);
            }
        }
    }

    // Audio tracks in sub-sequence.
    bool hasAudioSel = false;
    size_t minAudioTrack = 0, maxAudioTrack = 0;
    for (const auto& s : selected) {
        if (s.video) continue;
        if (!hasAudioSel) {
            minAudioTrack = maxAudioTrack = s.track;
            hasAudioSel = true;
        } else {
            if (s.track < minAudioTrack) minAudioTrack = s.track;
            if (s.track > maxAudioTrack) maxAudioTrack = s.track;
        }
    }
    if (hasAudioSel) {
        size_t nTracks = maxAudioTrack - minAudioTrack + 1;
        ns.sequence.audioTracks.resize(nTracks);
        for (size_t i = minAudioTrack; i <= maxAudioTrack; ++i) {
            size_t sub = i - minAudioTrack;
            if (i < seq.audioTracks.size()) {
                ns.sequence.audioTracks[sub] = cloneAudioTrackShell(seq.audioTracks[i]);
            }
        }
    }

    // Place selected clips (shifted) into sub-sequence.
    for (const auto& s : selected) {
        Clip c = s.clip;
        c.timelineStart = c.timelineStart - minStart.asDuration();
        if (s.video) {
            size_t sub = s.track - minVideoTrack;
            if (sub < ns.sequence.videoTracks.size()) {
                ns.sequence.videoTracks[sub].addClip(c);
            }
        } else {
            size_t sub = s.track - minAudioTrack;
            if (sub < ns.sequence.audioTracks.size()) {
                ns.sequence.audioTracks[sub].addClip(c);
            }
        }
    }

    // Nested clip.
    Clip nested;
    nested.id = nestedClipId;
    nested.name = name;
    nested.nestedSequenceId = nsId;
    nested.timelineStart = minStart;
    nested.timelineDuration = extent;
    Rational r = extent.rate;
    if (r.num == 0) r = Rational{1000000, 1};
    nested.source.sourceIn = Time{0, r};
    nested.source.sourceOut = Time{extent.ticks, r};
    nested.hasVideo = true;
    nested.hasAudio = true;

    // Insert on track of earliest selected clip.
    const Sel& es = selected[ei];
    if (es.video) {
        size_t ti = es.track;
        if (seq.videoTracks.empty()) seq.addVideoTrack();
        if (ti >= seq.videoTracks.size()) ti = seq.videoTracks.size() - 1;
        seq.videoTracks[ti].addClip(nested);
    } else {
        size_t ti = es.track;
        if (seq.audioTracks.empty()) seq.addAudioTrack();
        if (ti >= seq.audioTracks.size()) ti = seq.audioTracks.size() - 1;
        seq.audioTracks[ti].addClip(nested);
    }

    return ns;
}

// --- flattenSequence --------------------------------------------------------

static Sequence flattenSequence(const Sequence& seq,
                               const std::vector<NestedSequence>& registry,
                               int depthLimit, int depth) {
    Sequence out = seq;

    // Remove all clips from output tracks (keep shells).
    for (size_t t = 0; t < out.videoTracks.size(); ++t) {
        for (const auto& c : seq.videoTracks[t].clips()) {
            out.videoTracks[t].removeClip(c.id);
        }
    }
    for (size_t t = 0; t < out.audioTracks.size(); ++t) {
        for (const auto& c : seq.audioTracks[t].clips()) {
            out.audioTracks[t].removeClip(c.id);
        }
    }

    // Video tracks.
    for (size_t ti = 0; ti < seq.videoTracks.size(); ++ti) {
        for (const Clip& c : seq.videoTracks[ti].clips()) {
            if (!c.nestedSequenceId) {
                out.videoTracks[ti].addClip(c);
                continue;
            }
            if (depth + 1 > depthLimit) continue;
            const NestedSequence* ns = findNested(registry, *c.nestedSequenceId);
            if (!ns) {
                out.videoTracks[ti].addClip(c);
                continue;
            }
            Sequence sub = flattenSequence(ns->sequence, registry, depthLimit,
                                          depth + 1);
            // video sub-tracks
            for (size_t k = 0; k < sub.videoTracks.size(); ++k) {
                size_t outIdx = ti + k;
                while (out.videoTracks.size() <= outIdx) out.addVideoTrack();
                for (const Clip& sc : sub.videoTracks[k].clips()) {
                    Clip nc = sc;
                    Duration off = nc.timelineStart.asDuration();
                    Duration scaledOff = retimedTimelineDuration(
                        off, SpeedRemap{}, c.speed);
                    nc.timelineStart = c.timelineStart + scaledOff;
                    nc.timelineDuration = retimedTimelineDuration(
                        nc.timelineDuration, SpeedRemap{}, c.speed);
                    nc.speed = composeSpeed(c.speed, nc.speed);
                    for (const auto& e : c.effects) nc.effects.push_back(e);
                    out.videoTracks[outIdx].addClip(nc);
                }
            }
            // audio sub-tracks
            for (size_t k = 0; k < sub.audioTracks.size(); ++k) {
                size_t outIdx = ti + k;
                while (out.audioTracks.size() <= outIdx) out.addAudioTrack();
                for (const Clip& sc : sub.audioTracks[k].clips()) {
                    Clip nc = sc;
                    Duration off = nc.timelineStart.asDuration();
                    Duration scaledOff = retimedTimelineDuration(
                        off, SpeedRemap{}, c.speed);
                    nc.timelineStart = c.timelineStart + scaledOff;
                    nc.timelineDuration = retimedTimelineDuration(
                        nc.timelineDuration, SpeedRemap{}, c.speed);
                    nc.speed = composeSpeed(c.speed, nc.speed);
                    for (const auto& e : c.effects) nc.effects.push_back(e);
                    out.audioTracks[outIdx].addClip(nc);
                }
            }
        }
    }

    // Audio tracks.
    for (size_t ti = 0; ti < seq.audioTracks.size(); ++ti) {
        for (const Clip& c : seq.audioTracks[ti].clips()) {
            if (!c.nestedSequenceId) {
                out.audioTracks[ti].addClip(c);
                continue;
            }
            if (depth + 1 > depthLimit) continue;
            const NestedSequence* ns = findNested(registry, *c.nestedSequenceId);
            if (!ns) {
                out.audioTracks[ti].addClip(c);
                continue;
            }
            Sequence sub = flattenSequence(ns->sequence, registry, depthLimit,
                                          depth + 1);
            // video sub-tracks
            for (size_t k = 0; k < sub.videoTracks.size(); ++k) {
                size_t outIdx = ti + k;
                while (out.videoTracks.size() <= outIdx) out.addVideoTrack();
                for (const Clip& sc : sub.videoTracks[k].clips()) {
                    Clip nc = sc;
                    Duration off = nc.timelineStart.asDuration();
                    Duration scaledOff = retimedTimelineDuration(
                        off, SpeedRemap{}, c.speed);
                    nc.timelineStart = c.timelineStart + scaledOff;
                    nc.timelineDuration = retimedTimelineDuration(
                        nc.timelineDuration, SpeedRemap{}, c.speed);
                    nc.speed = composeSpeed(c.speed, nc.speed);
                    for (const auto& e : c.effects) nc.effects.push_back(e);
                    out.videoTracks[outIdx].addClip(nc);
                }
            }
            // audio sub-tracks
            for (size_t k = 0; k < sub.audioTracks.size(); ++k) {
                size_t outIdx = ti + k;
                while (out.audioTracks.size() <= outIdx) out.addAudioTrack();
                for (const Clip& sc : sub.audioTracks[k].clips()) {
                    Clip nc = sc;
                    Duration off = nc.timelineStart.asDuration();
                    Duration scaledOff = retimedTimelineDuration(
                        off, SpeedRemap{}, c.speed);
                    nc.timelineStart = c.timelineStart + scaledOff;
                    nc.timelineDuration = retimedTimelineDuration(
                        nc.timelineDuration, SpeedRemap{}, c.speed);
                    nc.speed = composeSpeed(c.speed, nc.speed);
                    for (const auto& e : c.effects) nc.effects.push_back(e);
                    out.audioTracks[outIdx].addClip(nc);
                }
            }
        }
    }

    return out;
}

Sequence flattenNestedSequences(const Sequence& seq,
                               const std::vector<NestedSequence>& registry,
                               int depthLimit) {
    return flattenSequence(seq, registry, depthLimit, 0);
}

// --- unnestClip ------------------------------------------------------------

bool unnestClip(Sequence& seq, const ClipId& id,
                const std::vector<NestedSequence>& registry,
                int depthLimit) {
    // Locate nested clip.
    bool isVideo = false;
    size_t track = 0;
    Clip nested;
    bool found = false;
    for (size_t t = 0; t < seq.videoTracks.size(); ++t) {
        auto idx = seq.videoTracks[t].findClipById(id);
        if (idx) {
            const Clip& c = seq.videoTracks[t].clips()[*idx];
            if (c.nestedSequenceId) {
                isVideo = true;
                track = t;
                nested = c;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        for (size_t t = 0; t < seq.audioTracks.size(); ++t) {
            auto idx = seq.audioTracks[t].findClipById(id);
            if (idx) {
                const Clip& c = seq.audioTracks[t].clips()[*idx];
                if (c.nestedSequenceId) {
                    isVideo = false;
                    track = t;
                    nested = c;
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found || !nested.nestedSequenceId) return false;

    const NestedSequence* ns =
        findNested(registry, *nested.nestedSequenceId);
    if (!ns) return false;

    // Remove nested clip.
    if (isVideo) {
        seq.videoTracks[track].removeClip(id);
    } else {
        seq.audioTracks[track].removeClip(id);
    }

    if (depthLimit < 1) return true;

    Sequence sub = flattenSequence(ns->sequence, registry, depthLimit, 1);

    size_t baseVideo = track;
    size_t baseAudio = track;

    // Inline video sub-tracks.
    for (size_t k = 0; k < sub.videoTracks.size(); ++k) {
        size_t outIdx = baseVideo + k;
        if (isVideo) {
            // ensure video tracks
            while (seq.videoTracks.size() <= outIdx) seq.addVideoTrack();
        } else {
            while (seq.videoTracks.size() <= outIdx) seq.addVideoTrack();
        }
        for (const Clip& sc : sub.videoTracks[k].clips()) {
            Clip nc = sc;
            Duration off = nc.timelineStart.asDuration();
            Duration scaledOff = retimedTimelineDuration(
                off, SpeedRemap{}, nested.speed);
            nc.timelineStart = nested.timelineStart + scaledOff;
            nc.timelineDuration = retimedTimelineDuration(
                nc.timelineDuration, SpeedRemap{}, nested.speed);
            nc.speed = composeSpeed(nested.speed, nc.speed);
            for (const auto& e : nested.effects) nc.effects.push_back(e);
            seq.videoTracks[outIdx].addClip(nc);
        }
    }

    // Inline audio sub-tracks.
    for (size_t k = 0; k < sub.audioTracks.size(); ++k) {
        size_t outIdx = baseAudio + k;
        while (seq.audioTracks.size() <= outIdx) seq.addAudioTrack();
        for (const Clip& sc : sub.audioTracks[k].clips()) {
            Clip nc = sc;
            Duration off = nc.timelineStart.asDuration();
            Duration scaledOff = retimedTimelineDuration(
                off, SpeedRemap{}, nested.speed);
            nc.timelineStart = nested.timelineStart + scaledOff;
            nc.timelineDuration = retimedTimelineDuration(
                nc.timelineDuration, SpeedRemap{}, nested.speed);
            nc.speed = composeSpeed(nested.speed, nc.speed);
            for (const auto& e : nested.effects) nc.effects.push_back(e);
            seq.audioTracks[outIdx].addClip(nc);
        }
    }

    return true;
}

} // namespace bl