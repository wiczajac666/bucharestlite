#include <bl_timeline/subtitle_generator.hpp>

#include <algorithm>

namespace bl {

namespace {

// Stub generator that returns no cues (whisper/vosk not available).
class StubSubtitleGenerator : public ISubtitleGenerator {
public:
    explicit StubSubtitleGenerator(SubtitleGeneratorBackend backend)
        : backend_(backend) {}

    std::vector<GeneratedSubtitleCue> generate(
        const std::string& /*audioPath*/,
        const SubtitleGeneratorConfig& /*config*/,
        std::function<void(double)> /*progress*/) override {
        return {};
    }

    bool isAvailable() const override { return false; }

    std::string backendName() const override {
        return backend_ == SubtitleGeneratorBackend::Whisper ? "Whisper" : "VOSK";
    }

private:
    SubtitleGeneratorBackend backend_;
};

} // namespace

std::unique_ptr<ISubtitleGenerator> createSubtitleGenerator(
    SubtitleGeneratorBackend backend) {
    // TODO: Implement actual whisper/vosk backends when libraries are available.
    // For now, return a stub that reports unavailable.
    return std::make_unique<StubSubtitleGenerator>(backend);
}

std::vector<SubtitleGeneratorBackend> availableSubtitleBackends() {
    // No backends available without whisper/vosk libraries.
    return {};
}

} // namespace bl