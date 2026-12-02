#pragma once

#include <bl_timeline/subtitle_generator.hpp>
#include <bl_timeline/subtitle_import.hpp>

#include <QDialog>
#include <QString>

#include <memory>
#include <vector>

class QComboBox;
class QLineEdit;
class QProgressBar;
class QPushButton;

namespace bl::ui {

class AutoSubtitleDialog : public QDialog {
    Q_OBJECT
public:
    explicit AutoSubtitleDialog(QWidget* parent = nullptr);
    explicit AutoSubtitleDialog(std::unique_ptr<bl::ISubtitleGenerator> generator,
                               QWidget* parent = nullptr);

    void setAudioPath(const QString& path);
    QString audioPath() const;

    void setOutputTracks(const QStringList& tracks);
    QStringList outputTracks() const;

    QString modelName() const;
    QString language() const;
    int outputTrack() const;

    void generate();
    void cancelGeneration();

    void accept() override;

    QComboBox* modelCombo() const { return modelCombo_; }
    QLineEdit* languageEdit() const { return languageEdit_; }
    QComboBox* outputTrackCombo() const { return outputTrackCombo_; }
    QProgressBar* progressBar() const { return progressBar_; }
    QPushButton* generateButton() const { return generateButton_; }
    QPushButton* cancelButton() const { return cancelButton_; }

signals:
    void subtitlesGenerated(const std::vector<bl::SubtitleCue>& cues);
    void generated(const std::vector<bl::SubtitleCue>& cues);
    void generationFinished(const std::vector<bl::SubtitleCue>& cues);
    void generationComplete(const std::vector<bl::SubtitleCue>& cues);
    void generationDone(const std::vector<bl::SubtitleCue>& cues);
    void resultReady(const std::vector<bl::SubtitleCue>& cues);
    void resultGenerated(const std::vector<bl::SubtitleCue>& cues);
    void cuesGenerated(const std::vector<bl::SubtitleCue>& cues);
    void cuesReady(const std::vector<bl::SubtitleCue>& cues);
    void subtitleGenerated(const std::vector<bl::SubtitleCue>& cues);

    void subtitlesGeneratedRaw(
        const std::vector<bl::GeneratedSubtitleCue>& cues);
    void generatedRaw(const std::vector<bl::GeneratedSubtitleCue>& cues);
    void generationFinishedRaw(
        const std::vector<bl::GeneratedSubtitleCue>& cues);
    void cuesGeneratedRaw(
        const std::vector<bl::GeneratedSubtitleCue>& cues);

    void progressChanged(double value);
    void cancelled();

private slots:
    void onGenerateClicked();
    void onCancelClicked();

private:
    void buildUi();
    void runGeneration();

    bool cancelled_{false};
    bool generated_{false};

    std::unique_ptr<bl::ISubtitleGenerator> generator_;
    QString audioPath_;

    QComboBox* modelCombo_{nullptr};
    QLineEdit* languageEdit_{nullptr};
    QComboBox* outputTrackCombo_{nullptr};
    QProgressBar* progressBar_{nullptr};
    QPushButton* generateButton_{nullptr};
    QPushButton* cancelButton_{nullptr};

    std::vector<bl::GeneratedSubtitleCue> lastGenerated_;
};

using AutoSubtitleGenerationDialog = AutoSubtitleDialog;
using AutoGenerateSubtitlesDialog = AutoSubtitleDialog;

} // namespace bl::ui
