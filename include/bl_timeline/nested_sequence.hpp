#pragma once

#include <bl_timeline/sequence.hpp>

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <vector>

namespace bl {

// A sub-sequence that can be referenced by a Clip via Clip::nestedSequenceId.
// Stored in ProjectData::extensions["sequences"] as an array of these.
struct NestedSequence {
    std::string id;
    Sequence sequence;
};

void to_json(nlohmann::json& j, const NestedSequence& ns);
void from_json(const nlohmann::json& j, NestedSequence& ns);

// Load/save the sub-sequence registry from a project's extensions object.
// Missing/malformed entries are skipped; an empty registry round-trips.
std::vector<NestedSequence> loadNestedSequences(const nlohmann::json& extensions);
void storeNestedSequences(nlohmann::json& extensions,
                          const std::vector<NestedSequence>& seqs);

// --- Nested-sequence authoring + flattening (v2) ---------------------------

// Creates a sub-sequence from the selected clips. Clips are removed from
// `seq`, their relative offsets are preserved (shifted so the earliest clip
// starts at 0), and a single nested clip referencing `nsId` spanning the
// selection extent is inserted on the track of the earliest selected clip
// (or the first track when nothing is selected on it). Clip ids inside the
// sub-sequence are kept. `nestedClipId` names the new nested clip. Returns
// the created NestedSequence, or nullopt when no selected clip is found.
std::optional<NestedSequence> nestSelectedClips(
    Sequence& seq, const std::vector<ClipId>& ids, std::string nsId,
    std::string name, ClipId nestedClipId = {});

// Unnests a nested clip: removes it from its track and inlines the referenced
// sub-sequence's clips at the nested clip's position (see
// flattenNestedSequences semantics applied to a single clip). Returns false
// when the clip is not a nested clip or the id is unknown in `registry`.
bool unnestClip(Sequence& seq, const ClipId& id,
                const std::vector<NestedSequence>& registry,
                int depthLimit = 4);

// Returns a copy of `seq` with every nested clip inlined. Sub-sequence video
// track k inlines onto output video track (nested track index + k); audio
// track k onto output audio track (nested audio track index + k); output
// tracks are added as needed. Inlined clip times are offset by the nested
// clip's timelineStart, scaled by 1/speed, and the parent clip's effects are
// appended to each inlined clip. Nesting deeper than `depthLimit` renders
// nothing (matches compositor behavior); cycles are broken the same way.
// Non-nested clips pass through unchanged.
Sequence flattenNestedSequences(const Sequence& seq,
                                const std::vector<NestedSequence>& registry,
                                int depthLimit = 4);

} // namespace bl
