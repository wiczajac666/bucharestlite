#pragma once

#include <bl_timeline/clip.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace bl {

enum class TrackKind { Video, Audio };

// A sequence marker (Phase 3 item 4). `comment` is appended after `color` so
// existing positional constructions stay valid; the JSON reader defaults it
// to empty so projects saved by older builds still load unchanged.
struct Marker {
    Time position{};
    std::string label;
    uint32_t color{0};
    std::string comment;

    Marker() = default;
    Marker(Time pos, std::string lbl, uint32_t col = 0,
           std::string cmt = {})
        : position(pos), label(std::move(lbl)), color(col),
          comment(std::move(cmt)) {}
};

// Include the comment: undo snapshots compare whole Sequences, so a
// comment-only edit must register as a change.
inline bool operator==(const Marker& a, const Marker& b) {
    return a.position == b.position && a.label == b.label &&
           a.color == b.color && a.comment == b.comment;
}

template <typename ClipType>
class Track {
public:
    explicit Track(std::string trackName = "",
                   TrackKind kind = TrackKind::Video)
        : name_(std::move(trackName)), kind_(kind) {}

    const std::string& name() const noexcept { return name_; }
    TrackKind kind() const noexcept { return kind_; }
    bool muted() const noexcept { return muted_; }
    bool soloed() const noexcept { return soloed_; }
    bool locked() const noexcept { return locked_; }
    bool hidden() const noexcept { return hidden_; }
    bool compositingEnabled() const noexcept { return compositingEnabled_; }
    bool effectsEnabled() const noexcept { return effectsEnabled_; }
    double gain() const noexcept { return gain_; }
    double pan() const noexcept { return pan_; }
    int32_t height() const noexcept { return height_; }
    // False until setHeight() is called. Legacy projects carry the model's
    // old generic default (60) for every track; the UI must treat those as
    // "unset" and fall back to per-kind lane heights.
    bool hasCustomHeight() const noexcept { return heightCustom_; }

    void setName(std::string n) { name_ = std::move(n); }
    void setMuted(bool m) { muted_ = m; }
    void setSoloed(bool s) { soloed_ = s; }
    void setLocked(bool l) { locked_ = l; }
    void setHidden(bool h) { hidden_ = h; }
    void setCompositingEnabled(bool e) { compositingEnabled_ = e; }
    void setEffectsEnabled(bool e) { effectsEnabled_ = e; }
    void setGain(double g) { gain_ = g; }
    void setPan(double p) { pan_ = p; }
    void setHeight(int32_t h) {
        height_ = h;
        heightCustom_ = true;
    }
    void clearCustomHeight() noexcept { heightCustom_ = false; }

    const std::vector<ClipType>& clips() const noexcept { return clips_; }

    std::optional<size_t> findClipById(const ClipId& id) const {
        for (size_t i = 0; i < clips_.size(); ++i) {
            if (clips_[i].id == id) return i;
        }
        return std::nullopt;
    }

    bool addClip(const ClipType& clip) {
        if (overlapsExisting(clip)) return false;
        auto it = std::lower_bound(
            clips_.begin(), clips_.end(), clip,
            [](const ClipType& a, const ClipType& b) {
                return a.timelineStart < b.timelineStart;
            });
        clips_.insert(it, clip);
        pruneInvalidTransitions();
        return true;
    }

    bool removeClip(const ClipId& id) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_.erase(clips_.begin() + static_cast<ptrdiff_t>(*idx));
        pruneInvalidTransitions();
        return true;
    }

    bool moveClip(const ClipId& id, Time newStart) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType original = clips_[*idx];
        clips_.erase(clips_.begin() + static_cast<ptrdiff_t>(*idx));
        ClipType moved = original;
        moved.timelineStart = newStart;
        if (overlapsExisting(moved)) {
            clips_.insert(clips_.begin() + static_cast<ptrdiff_t>(*idx),
                          original);
            return false;
        }
        auto it = std::lower_bound(
            clips_.begin(), clips_.end(), moved,
            [](const ClipType& a, const ClipType& b) {
                return a.timelineStart < b.timelineStart;
            });
        clips_.insert(it, moved);
        pruneInvalidTransitions();
        return true;
    }

    std::optional<ClipType> splitClip(const ClipId& id, Time splitPoint) {
        auto idx = findClipById(id);
        if (!idx) return std::nullopt;
        ClipType& original = clips_[*idx];
        if (splitPoint <= original.timelineStart) return std::nullopt;
        Time clipEnd = original.timelineStart + original.timelineDuration;
        if (splitPoint >= clipEnd) return std::nullopt;

        ClipType right = original;
        right.id = ClipId();
        right.name = original.name + " (R)";

        Duration leftDur = splitPoint - original.timelineStart;
        Duration rightDur = clipEnd - splitPoint;

        original.timelineDuration = leftDur;
        right.timelineStart = splitPoint;
        right.timelineDuration = rightDur;
        right.source.sourceIn = advanceSourceTime(
            original.source.sourceIn, leftDur, original.speed);
        if (original.keyframes) {
            right.keyframes =
                keyframeSetSuffixRebased(*original.keyframes, leftDur);
            original.keyframes =
                keyframeSetPrefix(*original.keyframes, leftDur);
        }

        auto it = clips_.begin() + static_cast<ptrdiff_t>(*idx) + 1;
        clips_.insert(it, right);
        pruneInvalidTransitions();
        return right;
    }

    bool trimClipLeft(const ClipId& id, Time newStart) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (newStart >= c.timelineStart + c.timelineDuration) return false;
        if (newStart > c.timelineStart) {
            Time clipEnd = c.timelineStart + c.timelineDuration;
            c.source.sourceIn = advanceSourceTime(
                c.source.sourceIn, newStart - c.timelineStart, c.speed);
            c.timelineDuration = clipEnd - newStart;
            c.timelineStart = newStart;
            pruneInvalidTransitions();
            return true;
        }
        if (newStart < c.timelineStart) {
            if (idx > 0) {
                Time prevEnd = clips_[*idx - 1].timelineStart +
                               clips_[*idx - 1].timelineDuration;
                if (newStart < prevEnd) return false;
            }
            Time clipEnd = c.timelineStart + c.timelineDuration;
            Duration growDelta = c.timelineStart - newStart;
            c.source.sourceIn = advanceSourceTime(
                c.source.sourceIn, -growDelta, c.speed);
            c.timelineStart = newStart;
            c.timelineDuration = clipEnd - newStart;
            pruneInvalidTransitions();
            return true;
        }
        return false;
    }

    bool trimClipRight(const ClipId& id, Time newEnd) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (newEnd <= c.timelineStart) return false;
        if (*idx + 1 < clips_.size()) {
            Time nextStart = clips_[*idx + 1].timelineStart;
            if (newEnd > nextStart) return false;
        }
        Duration newDur = newEnd - c.timelineStart;
        if (newDur == c.timelineDuration) return false;
        Duration growDelta = newDur - c.timelineDuration;
        c.source.sourceOut = advanceSourceTime(
            c.source.sourceOut, growDelta, c.speed);
        c.timelineDuration = newDur;
        pruneInvalidTransitions();
        return true;
    }

    bool rippleDelete(const ClipId& id) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType removed = clips_[*idx];
        clips_.erase(clips_.begin() + static_cast<ptrdiff_t>(*idx));
        for (size_t i = *idx; i < clips_.size(); ++i) {
            clips_[i].timelineStart = clips_[i].timelineStart - removed.timelineDuration;
        }
        pruneInvalidTransitions();
        return true;
    }

    bool rippleTrimLeft(const ClipId& id, Time newStart) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (newStart >= c.timelineStart + c.timelineDuration) return false;
        if (newStart == c.timelineStart) return false;
        Duration delta = newStart - c.timelineStart;
        c.source.sourceIn = advanceSourceTime(
            c.source.sourceIn, delta, c.speed);
        Time clipEnd = c.timelineStart + c.timelineDuration;
        c.timelineStart = newStart;
        c.timelineDuration = clipEnd - newStart;
        for (size_t i = 0; i < *idx; ++i) {
            clips_[i].timelineStart = clips_[i].timelineStart + delta;
        }
        pruneInvalidTransitions();
        return true;
    }

    bool rippleTrimRight(const ClipId& id, Time newEnd) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (newEnd <= c.timelineStart) return false;
        if (newEnd == c.timelineStart + c.timelineDuration) return false;
        Duration newDur = newEnd - c.timelineStart;
        Duration delta = newDur - c.timelineDuration;
        c.source.sourceOut = advanceSourceTime(
            c.source.sourceOut, delta, c.speed);
        c.timelineDuration = newDur;
        for (size_t i = *idx + 1; i < clips_.size(); ++i) {
            clips_[i].timelineStart = clips_[i].timelineStart + delta;
        }
        pruneInvalidTransitions();
        return true;
    }

    std::optional<ClipType> insertClip(const ClipType& incoming, Time at) {
        if (incoming.timelineDuration <= Duration{}) return std::nullopt;
        size_t first = 0;
        while (first < clips_.size() && clips_[first].timelineStart < at) {
            ++first;
        }
        if (first > 0) {
            ClipType& prev = clips_[first - 1];
            Time prevEnd = prev.timelineStart + prev.timelineDuration;
            if (prevEnd > at) {
                ClipType right = prev;
                right.id = ClipId();
                right.name = prev.name + " (R)";
                right.source.sourceIn = advanceSourceTime(
                    prev.source.sourceIn, at - prev.timelineStart, prev.speed);
                right.timelineStart = at;
                right.timelineDuration = prevEnd - at;
                if (prev.keyframes) {
                    right.keyframes = keyframeSetSuffixRebased(
                        *prev.keyframes, at - prev.timelineStart);
                    prev.keyframes = keyframeSetPrefix(
                        *prev.keyframes, at - prev.timelineStart);
                }
                prev.timelineDuration = at - prev.timelineStart;
                clips_.insert(clips_.begin() + static_cast<ptrdiff_t>(first),
                              right);
            }
            // `first` still points at the split-off fragment: it belongs to
            // the pushed region and must ripple with the clips after it.
        }
        for (size_t i = first; i < clips_.size(); ++i) {
            clips_[i].timelineStart =
                clips_[i].timelineStart + incoming.timelineDuration;
        }
        ClipType placed = incoming;
        placed.timelineStart = at;
        auto it = clips_.begin() + static_cast<ptrdiff_t>(first);
        it = clips_.insert(it, placed);
        pruneInvalidTransitions();
        return *it;
    }

    std::optional<ClipType> overwriteClip(const ClipType& incoming, Time at) {
        if (incoming.timelineDuration <= Duration{}) return std::nullopt;
        Time end = at + incoming.timelineDuration;
        auto existing = findClipById(incoming.id);
        if (existing) {
            clips_.erase(clips_.begin() + static_cast<ptrdiff_t>(*existing));
        }
        for (size_t i = 0; i < clips_.size();) {
            ClipType& c = clips_[i];
            Time cStart = c.timelineStart;
            Time cEnd = cStart + c.timelineDuration;
            if (at >= cEnd || end <= cStart) {
                ++i;
                continue;
            }
            bool hasLeft = cStart < at;
            bool hasRight = end < cEnd;
            if (hasLeft && hasRight) {
                // The range lands strictly inside this clip: keep remnants
                // on both sides, matching splitClip conventions.
                ClipType rightPart = c;
                rightPart.id = ClipId();
                rightPart.name = c.name + " (R)";
                rightPart.source.sourceIn = advanceSourceTime(
                    c.source.sourceIn, end - cStart, c.speed);
                rightPart.timelineStart = end;
                rightPart.timelineDuration = cEnd - end;
                if (c.keyframes) {
                    rightPart.keyframes = keyframeSetSuffixRebased(
                        *c.keyframes, end - cStart);
                    c.keyframes = keyframeSetPrefix(*c.keyframes, at - cStart);
                }
                c.timelineDuration = at - cStart;
                c.source.sourceOut = advanceSourceTime(
                    c.source.sourceOut, at - cEnd, c.speed);
                clips_.insert(
                    clips_.begin() + static_cast<ptrdiff_t>(i) + 1,
                    rightPart);
                i += 2;
                continue;
            }
            if (hasLeft) {
                if (c.keyframes) {
                    c.keyframes =
                        keyframeSetPrefix(*c.keyframes, at - cStart);
                }
                c.timelineDuration = at - cStart;
                c.source.sourceOut = advanceSourceTime(
                    c.source.sourceOut, at - cEnd, c.speed);
            } else if (hasRight) {
                if (c.keyframes) {
                    c.keyframes = keyframeSetSuffixRebased(*c.keyframes,
                                                           end - cStart);
                }
                c.source.sourceIn = advanceSourceTime(
                    c.source.sourceIn, end - cStart, c.speed);
                c.timelineStart = end;
                c.timelineDuration = cEnd - end;
            } else {
                clips_.erase(clips_.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            ++i;
        }
        ClipType placed = incoming;
        placed.timelineStart = at;
        auto it = std::lower_bound(
            clips_.begin(), clips_.end(), placed,
            [](const ClipType& a, const ClipType& b) {
                return a.timelineStart < b.timelineStart;
            });
        clips_.insert(it, placed);
        pruneInvalidTransitions();
        return placed;
    }

    std::optional<ClipType> appendClip(const ClipType& incoming) {
        if (incoming.timelineDuration <= Duration{}) return std::nullopt;
        Time at{0, incoming.timelineStart.rate};
        for (const auto& c : clips_) {
            Time cEnd = c.timelineStart + c.timelineDuration;
            if (cEnd > at) at = cEnd;
        }
        return overwriteClip(incoming, at);
    }

    std::optional<ClipType> setClipSpeed(const ClipId& id, SpeedRemap speed) {
        if (speed.rateNum <= 0 || speed.rateDen <= 0) return std::nullopt;
        auto idx = findClipById(id);
        if (!idx) return std::nullopt;
        ClipType& c = clips_[*idx];
        Duration newDur =
            retimedTimelineDuration(c.timelineDuration, c.speed, speed);
        Duration delta = newDur - c.timelineDuration;
        c.timelineDuration = newDur;
        c.speed = speed;
        for (size_t i = *idx + 1; i < clips_.size(); ++i) {
            clips_[i].timelineStart = clips_[i].timelineStart + delta;
        }
        pruneInvalidTransitions();
        return c;
    }

    bool setClipName(const ClipId& id, std::string name) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].name = std::move(name);
        return true;
    }

    // Replaces a clip's rotoscoping masks (mask editing is a whole-list,
    // one-undo-step operation).
    bool setClipMasks(const ClipId& id, std::vector<Mask> masks) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].masks = std::move(masks);
        return true;
    }

    // Reassigns a clip's id. Refuses an empty target or one that already
    // exists on this track (ids are track-local in the model). Used when
    // insert/overwrite split a clip: the fragments start id-less so the model
    // primitives stay pure, and the editing layer gives them identities.
    bool setClipId(const ClipId& id, ClipId newId) {
        if (newId.empty()) return false;
        auto idx = findClipById(id);
        if (!idx) return false;
        if (findClipById(newId)) return false;
        clips_[*idx].id = std::move(newId);
        return true;
    }

    bool setClipColorLabel(const ClipId& id, uint32_t label) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].colorLabel = label;
        return true;
    }

    // Clip-local markers (Phase 3 item 3). Mutated by index; the controller
    // resolves an offset to an index through Clip::findMarkerAt().
    bool addClipMarker(const ClipId& id, ClipMarker marker) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].markers.push_back(std::move(marker));
        return true;
    }

    bool setClipMarker(const ClipId& id, size_t index,
                       const ClipMarker& marker) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (index >= c.markers.size()) return false;
        c.markers[index] = marker;
        return true;
    }

    bool removeClipMarker(const ClipId& id, size_t index) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (index >= c.markers.size()) return false;
        c.markers.erase(c.markers.begin() + static_cast<ptrdiff_t>(index));
        return true;
    }

    // Kdenlive's "disable clip": the clip keeps its timeline slot but renders
    // neither video nor audio.
    bool setClipEnabled(const ClipId& id, bool enabled) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].enabled = enabled;
        return true;
    }

    bool setClipSourceRange(const ClipId& id, Time sourceIn, Time sourceOut) {
        auto idx = findClipById(id);
        if (!idx) return false;
        if (sourceIn > sourceOut) return false;
        clips_[*idx].source.sourceIn = sourceIn;
        clips_[*idx].source.sourceOut = sourceOut;
        return true;
    }

    bool setClipGain(const ClipId& id, double gain) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].audio.gain = gain;
        return true;
    }

    bool setClipPan(const ClipId& id, double pan) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].audio.pan = pan;
        return true;
    }

    bool addClipEffect(const ClipId& id, EffectInstance effect) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].effects.push_back(std::move(effect));
        return true;
    }

    bool removeClipEffect(const ClipId& id, size_t index) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (index >= c.effects.size()) return false;
        c.effects.erase(c.effects.begin() + static_cast<ptrdiff_t>(index));
        return true;
    }

    bool reorderClipEffect(const ClipId& id, size_t from, size_t to) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (from >= c.effects.size() || to >= c.effects.size()) return false;
        if (from == to) return false;
        EffectInstance effect = std::move(c.effects[from]);
        c.effects.erase(c.effects.begin() + static_cast<ptrdiff_t>(from));
        c.effects.insert(c.effects.begin() + static_cast<ptrdiff_t>(to),
                         std::move(effect));
        return true;
    }

    bool setEffectEnabled(const ClipId& id, size_t index, bool enabled) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (index >= c.effects.size()) return false;
        c.effects[index].enabled = enabled;
        return true;
    }

    bool setEffectParams(const ClipId& id, size_t index,
                         nlohmann::json params) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (index >= c.effects.size()) return false;
        if (!params.is_object()) return false;
        c.effects[index].params = std::move(params);
        return true;
    }

    // Track-level effect chain. Templates seed it (e.g. an identity colour
    // correction on the first track); the render pipeline applies clip effects
    // today, so this is carried and serialised alongside the track's mixer
    // state. The API mirrors the per-clip chain above.
    const std::vector<EffectInstance>& effects() const noexcept {
        return effects_;
    }

    bool addEffect(EffectInstance effect) {
        effects_.push_back(std::move(effect));
        return true;
    }

    bool removeEffect(size_t index) {
        if (index >= effects_.size()) return false;
        effects_.erase(effects_.begin() + static_cast<ptrdiff_t>(index));
        return true;
    }

    bool setEffectEnabled(size_t index, bool enabled) {
        if (index >= effects_.size()) return false;
        effects_[index].enabled = enabled;
        return true;
    }

    bool setEffectParams(size_t index, nlohmann::json params) {
        if (index >= effects_.size() || !params.is_object()) return false;
        effects_[index].params = std::move(params);
        return true;
    }

    bool addTransition(const ClipId& id, TransitionSpec spec) {
        auto idx = findClipById(id);
        if (!idx || *idx + 1 >= clips_.size()) return false;
        Time curEnd = clips_[*idx].timelineStart + clips_[*idx].timelineDuration;
        Time nextStart = clips_[*idx + 1].timelineStart;
        if (curEnd != nextStart) return false;
        if (spec.duration <= Duration{}) return false;
        Duration minDur = std::min(clips_[*idx].timelineDuration,
                                   clips_[*idx + 1].timelineDuration);
        if (spec.duration > minDur) return false;
        clips_[*idx].transitionOut = std::move(spec);
        return true;
    }

    bool removeTransition(const ClipId& id) {
        auto idx = findClipById(id);
        if (!idx) return false;
        if (!clips_[*idx].transitionOut) return false;
        clips_[*idx].transitionOut = std::nullopt;
        return true;
    }

    std::optional<TransitionSpec> transitionAfter(const ClipId& id) const {
        auto idx = findClipById(id);
        if (!idx) return std::nullopt;
        return clips_[*idx].transitionOut;
    }

    std::optional<TransitionSpec> transitionBetween(const ClipId& idA,
                                                    const ClipId& idB) const {
        auto idxA = findClipById(idA);
        if (!idxA) return std::nullopt;
        if (*idxA + 1 >= clips_.size()) return std::nullopt;
        if (clips_[*idxA + 1].id != idB) return std::nullopt;
        return clips_[*idxA].transitionOut;
    }

    bool setSubtitleText(const ClipId& id, std::string text) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].subtitleText = std::move(text);
        return true;
    }

    bool setSubtitleStyle(const ClipId& id, SubtitleStyle style) {
        auto idx = findClipById(id);
        if (!idx) return false;
        clips_[*idx].subtitleStyle = std::move(style);
        return true;
    }

    std::optional<std::string> getSubtitleText(const ClipId& id) const {
        auto idx = findClipById(id);
        if (!idx) return std::nullopt;
        return clips_[*idx].subtitleText;
    }

    std::optional<SubtitleStyle> getSubtitleStyle(const ClipId& id) const {
        auto idx = findClipById(id);
        if (!idx) return std::nullopt;
        return clips_[*idx].subtitleStyle;
    }

    bool setClipKeyframe(const ClipId& id, KeyChannel channel, Time t,
                         double value, Interpolation interp) {
        auto idx = findClipById(id);
        if (!idx) return false;
        ClipType& c = clips_[*idx];
        if (!c.keyframes) c.keyframes = KeyframeTrackSet{};
        c.keyframes->ensure(channel).set(t, value, interp);
        return true;
    }

    // Replaces the whole keyframe set for a clip (used by bulk operations such
    // as applying a motion track). Returns false when the clip is missing or
    // the set is unchanged.
    bool setClipKeyframes(const ClipId& id,
                          std::optional<KeyframeTrackSet> keyframes) {
        auto idx = findClipById(id);
        if (!idx) return false;
        if (clips_[*idx].keyframes == keyframes) return false;
        clips_[*idx].keyframes = std::move(keyframes);
        return true;
    }

    bool removeClipKeyframe(const ClipId& id, KeyChannel channel, Time t) {
        auto idx = findClipById(id);
        if (!idx) return false;
        if (!clips_[*idx].keyframes) return false;
        KeyframeTrack* tr = clips_[*idx].keyframes->track(channel);
        if (!tr) return false;
        return tr->remove(t);
    }

    std::optional<double> evaluateClipChannel(const ClipId& id,
                                              KeyChannel channel,
                                              Time t) const {
        auto idx = findClipById(id);
        if (!idx || !clips_[*idx].keyframes) return std::nullopt;
        return evaluateChannel(*clips_[*idx].keyframes, channel, t);
    }

    // Closes empty gaps between clips. When `onlyContainingAt` is true, closes
    // the single gap that contains `at` (returns 0 if `at` is inside a clip or
    // no gap exists). Otherwise closes every gap whose start is >= `at`.
    // Returns the number of gaps removed.
    int removeGaps(Time at, bool onlyContainingAt) {
        if (at < Time{}) return 0;
        if (clips_.empty()) return 0;

        struct GapSpan { Time start; Time end; };
        std::vector<GapSpan> toClose;

        if (onlyContainingAt) {
            if (at < clips_.front().timelineStart) {
                toClose.push_back({Time{}, clips_.front().timelineStart});
            } else {
                bool found = false;
                for (size_t i = 0; i < clips_.size(); ++i) {
                    const Time start = clips_[i].timelineStart;
                    const Time end = start + clips_[i].timelineDuration;
                    if (at >= start && at < end) { found = true; break; }
                    if (i + 1 < clips_.size()) {
                        const Time nextStart = clips_[i + 1].timelineStart;
                        if (at >= end && at < nextStart) {
                            toClose.push_back({end, nextStart});
                            found = true;
                            break;
                        }
                    }
                }
                if (found && toClose.empty()) return 0; // inside a clip
                if (!found) return 0; // after last clip
            }
        } else {
            if (clips_.front().timelineStart > Time{} &&
                clips_.front().timelineStart >= at) {
                toClose.push_back({Time{}, clips_.front().timelineStart});
            }
            for (size_t i = 0; i + 1 < clips_.size(); ++i) {
                const Time end = clips_[i].timelineStart + clips_[i].timelineDuration;
                const Time nextStart = clips_[i + 1].timelineStart;
                if (nextStart > end && end >= at) {
                    toClose.push_back({end, nextStart});
                }
            }
        }
        if (toClose.empty()) return 0;

        std::sort(toClose.begin(), toClose.end(),
                  [](const GapSpan& a, const GapSpan& b) { return a.start < b.start; });

        Duration removed{};
        size_t gapIdx = 0;
        for (auto& clip : clips_) {
            while (gapIdx < toClose.size() && clip.timelineStart >= toClose[gapIdx].end) {
                removed = removed + (toClose[gapIdx].end - toClose[gapIdx].start);
                ++gapIdx;
            }
            if (removed > Duration{}) {
                clip.timelineStart = clip.timelineStart - removed;
            }
        }
        while (gapIdx < toClose.size()) {
            ++gapIdx;
        }
        pruneInvalidTransitions();
        return static_cast<int>(toClose.size());
    }

private:
    bool overlapsExisting(const ClipType& clip) const {
        Time clipEnd = clip.timelineStart + clip.timelineDuration;
        for (const auto& c : clips_) {
            Time cEnd = c.timelineStart + c.timelineDuration;
            if (clip.timelineStart < cEnd && clipEnd > c.timelineStart) {
                return true;
            }
        }
        return false;
    }

    std::string name_;
    TrackKind kind_{TrackKind::Video};
    bool muted_{false};
    bool soloed_{false};
    bool locked_{false};
    bool hidden_{false};
    bool compositingEnabled_{true};
    bool effectsEnabled_{true};
    double gain_{1.0};
    double pan_{0.0};
    int32_t height_{60};
    bool heightCustom_{false};
    std::vector<ClipType> clips_;
    std::vector<EffectInstance> effects_;

    void pruneInvalidTransitions() {
        for (size_t i = 0; i + 1 < clips_.size(); ++i) {
            ClipType& cur = clips_[i];
            if (!cur.transitionOut) continue;
            const ClipType& next = clips_[i + 1];
            Time curEnd = cur.timelineStart + cur.timelineDuration;
            if (curEnd != next.timelineStart ||
                cur.transitionOut->duration <= Duration{} ||
                cur.transitionOut->duration >
                    std::min(cur.timelineDuration, next.timelineDuration)) {
                cur.transitionOut = std::nullopt;
            }
        }
        if (!clips_.empty() && clips_.back().transitionOut) {
            clips_.back().transitionOut = std::nullopt;
        }
    }
};

template <typename ClipType>
inline bool operator==(const Track<ClipType>& a, const Track<ClipType>& b) {
    return a.name() == b.name() && a.kind() == b.kind() &&
           a.muted() == b.muted() && a.soloed() == b.soloed() &&
           a.locked() == b.locked() && a.hidden() == b.hidden() &&
           a.compositingEnabled() == b.compositingEnabled() &&
           a.effectsEnabled() == b.effectsEnabled() && a.gain() == b.gain() &&
           a.pan() == b.pan() && a.height() == b.height() &&
           a.hasCustomHeight() == b.hasCustomHeight() &&
           a.clips() == b.clips() && a.effects() == b.effects();
}

using VideoTrack = Track<Clip>;
using AudioTrack = Track<Clip>;

void to_json(nlohmann::json& j, const VideoTrack& t);
void from_json(const nlohmann::json& j, VideoTrack& t);
void to_json(nlohmann::json& j, const Marker& m);
void from_json(const nlohmann::json& j, Marker& m);

} // namespace bl
