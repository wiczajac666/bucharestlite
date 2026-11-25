#include <bl_timeline/nested_sequence.hpp>

#include <nlohmann/json.hpp>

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

} // namespace bl