#pragma once

#include <bl_timeline/clip.hpp>
#include <bl_timeline/sequence.hpp>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bl {

// A multi-cam clip wraps N video angles plus a reference audio track.
// Each angle is a media item id; the reference audio provides the sync
// baseline. Angle switches are recorded as segments so the clip can be
// flattened to a single video track on commit.
struct MultiCamAngle {
    std::string mediaItemId;   // source media for this angle
    std::string label;         // display label (e.g. "Cam 1")
};

// A segment records which angle is active over a time range.
struct MultiCamSegment {
    Time start;       // timeline start of this segment
    Time end;         // timeline end (exclusive)
    size_t angleIndex{0}; // which angle is active
};

inline bool operator==(const MultiCamSegment& a, const MultiCamSegment& b) {
    return a.start == b.start && a.end == b.end &&
           a.angleIndex == b.angleIndex;
}

struct MultiCamClip {
    std::string id;
    std::string name;
    std::vector<MultiCamAngle> angles;
    std::vector<MultiCamSegment> segments;
    // Reference audio media item (for sync).
    std::string referenceAudioItemId;
    // Sync offset per angle (in timeline ticks) relative to reference audio.
    std::vector<int64_t> syncOffsets;
    // Overall timeline duration.
    Duration duration{};

    // Returns the active angle index at time `t`, or nullopt if none.
    std::optional<size_t> angleAt(const Time& t) const;

    // Switches to `angleIndex` at time `t`, creating a new segment boundary.
    // Returns false if the angle index is out of range.
    bool switchAngle(const Time& t, size_t angleIndex);

    // Flattens the multi-cam clip into a single sequence with one video track
    // containing clips for each segment using the chosen angle's media.
    Sequence flatten() const;
};

void to_json(nlohmann::json& j, const MultiCamAngle& a);
void from_json(const nlohmann::json& j, MultiCamAngle& a);
void to_json(nlohmann::json& j, const MultiCamSegment& s);
void from_json(const nlohmann::json& j, MultiCamSegment& s);
void to_json(nlohmann::json& j, const MultiCamClip& c);
void from_json(const nlohmann::json& j, MultiCamClip& c);

} // namespace bl