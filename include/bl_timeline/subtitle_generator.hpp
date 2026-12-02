#pragma once

#include <bl_timeline/subtitle_import.hpp>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace bl {

// Backend for auto-subtitle generation.
enum class SubtitleGeneratorBackend { Whisper, VOSK };

// Configuration for subtitle generation.
struct SubtitleGeneratorConfig {
    SubtitleGeneratorBackend backend{SubtitleGeneratorBackend::Whisper};
    std::string modelPath;       // path to model file
    std::string language{"en"};  // language code
    bool translate{false};       // translate to English
};

// A generated subtitle cue with confidence score.
struct GeneratedSubtitleCue {
    SubtitleCue cue;
    double confidence{1.0};     // 0.0-1.0
};

// Interface for subtitle generators.
class ISubtitleGenerator {
public:
    virtual ~ISubtitleGenerator() = default;

    // Generate subtitles from an audio file.
    // Returns cues on success, empty on failure.
    // `progress` callback receives 0.0-1.0 progress.
    virtual std::vector<GeneratedSubtitleCue> generate(
        const std::string& audioPath,
        const SubtitleGeneratorConfig& config,
        std::function<void(double)> progress = nullptr) = 0;

    // Returns true if the backend is available (model files present).
    virtual bool isAvailable() const = 0;

    // Returns the backend name.
    virtual std::string backendName() const = 0;
};

// Factory: creates a generator for the given backend.
// Returns nullptr if the backend is not available.
std::unique_ptr<ISubtitleGenerator> createSubtitleGenerator(
    SubtitleGeneratorBackend backend);

// Lists available backends.
std::vector<SubtitleGeneratorBackend> availableSubtitleBackends();

} // namespace bl