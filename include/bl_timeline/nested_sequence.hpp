#pragma once

#include <bl_timeline/sequence.hpp>

#include <nlohmann/json.hpp>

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

} // namespace bl