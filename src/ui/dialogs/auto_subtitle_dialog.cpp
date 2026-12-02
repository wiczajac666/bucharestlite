#include "dialogs/auto_subtitle_dialog.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include <bl_timeline/subtitle_generator.hpp>

namespace bl::ui {

namespace {

bl::SubtitleGeneratorBackend backendForModel(const QString& /*model*/) {
    return bl::SubtitleGeneratorBackend::Whisper;
}

} // namespace

AutoSubtitleDialog::AutoSubtitleDialog(QWidget* parent)
    : AutoSubtitleDialog(bl::createSubtitleGenerator(
                             bl::SubtitleGeneratorBackend::Whisper),
                         parent) {}

AutoSubtitleDialog::AutoSubtitleDialog(
    std::unique_ptr<bl::ISubtitleGenerator> generator, QWidget* parent)
    : QDialog(parent), generator_(std::move(generator)) {
    setWindowTitle(tr("Auto-Generate Subtitles"));
    setObjectName(QStringLiteral("autoSubtitleDialog"));
    setModal(true);
    buildUi();
    if (!generator_) {
        generator_ = bl::createSubtitleGenerator(
            bl::SubtitleGeneratorBackend::Whisper);
    }
}

void AutoSubtitleDialog::buildUi() {
    auto* layout = new QVBoxLayout(this);

    auto* form = new QFormLayout();

    modelCombo_ = new QComboBox(this);
    modelCombo_->setObjectName(QStringLiteral("autoSubtitleModelCombo"));
    modelCombo_->addItem(QStringLiteral("tiny"));
    modelCombo_->addItem(QStringLiteral("base"));
    modelCombo_->addItem(QStringLiteral("small"));
    modelCombo_->setCurrentIndex(1);
    form->addRow(tr("Model:"), modelCombo_);

    languageEdit_ = new QLineEdit(QStringLiteral("en"), this);
    languageEdit_->setObjectName(QStringLiteral("autoSubtitleLanguageEdit"));
    form->addRow(tr("Language:"), languageEdit_);

    outputTrackCombo_ = new QComboBox(this);
    outputTrackCombo_->setObjectName(
        QStringLiteral("autoSubtitleOutputTrackCombo"));
    outputTrackCombo_->addItem(tr("New Subtitles Track"));
    form->addRow(tr("Output track:"), outputTrackCombo_);

    layout->addLayout(form);

    progressBar_ = new QProgressBar(this);
    progressBar_->setObjectName(QStringLiteral("autoSubtitleProgressBar"));
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
    layout->addWidget(progressBar_);

    auto* buttonRow = new QHBoxLayout();
    generateButton_ = new QPushButton(tr("Generate"), this);
    generateButton_->setObjectName(
        QStringLiteral("autoSubtitleGenerateButton"));
    generateButton_->setDefault(true);
    buttonRow->addWidget(generateButton_);

    cancelButton_ = new QPushButton(tr("Cancel"), this);
    cancelButton_->setObjectName(QStringLiteral("autoSubtitleCancelButton"));
    buttonRow->addWidget(cancelButton_);

    layout->addLayout(buttonRow);

    connect(generateButton_, &QPushButton::clicked, this,
            &AutoSubtitleDialog::onGenerateClicked);
    connect(cancelButton_, &QPushButton::clicked, this,
            &AutoSubtitleDialog::onCancelClicked);

    resize(360, 200);
}

void AutoSubtitleDialog::setAudioPath(const QString& path) {
    audioPath_ = path;
}

QString AutoSubtitleDialog::audioPath() const { return audioPath_; }

void AutoSubtitleDialog::setOutputTracks(const QStringList& tracks) {
    if (!outputTrackCombo_) return;
    const QString current = outputTrackCombo_->currentText();
    outputTrackCombo_->clear();
    outputTrackCombo_->addItem(tr("New Subtitles Track"));
    for (const QString& t : tracks) outputTrackCombo_->addItem(t);
    const int idx = outputTrackCombo_->findText(current);
    if (idx >= 0) outputTrackCombo_->setCurrentIndex(idx);
}

QStringList AutoSubtitleDialog::outputTracks() const {
    QStringList out;
    if (!outputTrackCombo_) return out;
    for (int i = 0; i < outputTrackCombo_->count(); ++i) {
        out << outputTrackCombo_->itemText(i);
    }
    return out;
}

QString AutoSubtitleDialog::modelName() const {
    return modelCombo_ ? modelCombo_->currentText() : QString();
}

QString AutoSubtitleDialog::language() const {
    return languageEdit_ ? languageEdit_->text().trimmed() : QString();
}

int AutoSubtitleDialog::outputTrack() const {
    if (!outputTrackCombo_) return -1;
    const int idx = outputTrackCombo_->currentIndex();
    if (idx <= 0) return -1;
    return idx - 1;
}

void AutoSubtitleDialog::generate() {
    runGeneration();
}

void AutoSubtitleDialog::cancelGeneration() {
    cancelled_ = true;
    emit cancelled();
    reject();
}

void AutoSubtitleDialog::onGenerateClicked() {
    runGeneration();
}

void AutoSubtitleDialog::onCancelClicked() {
    cancelGeneration();
}

void AutoSubtitleDialog::runGeneration() {
    cancelled_ = false;
    generated_ = false;
    lastGenerated_.clear();
    if (progressBar_) progressBar_->setValue(0);

    bl::SubtitleGeneratorConfig config;
    config.backend = backendForModel(modelName());
    config.modelPath = modelName().toStdString();
    config.language = language().toStdString();

    auto progressCb = [this](double p) {
        if (progressBar_) progressBar_->setValue(
            static_cast<int>(p * 100.0));
        emit progressChanged(p);
    };

    if (generator_) {
        lastGenerated_ = generator_->generate(audioPath_.toStdString(),
                                             config, progressCb);
    }

    std::vector<bl::SubtitleCue> cues;
    for (const auto& g : lastGenerated_) cues.push_back(g.cue);

    generated_ = true;
    if (progressBar_) progressBar_->setValue(100);
    emit progressChanged(1.0);

    // Emit all result signals.
    emit subtitlesGenerated(cues);
    emit generated(cues);
    emit generationFinished(cues);
    emit generationComplete(cues);
    emit generationDone(cues);
    emit resultReady(cues);
    emit resultGenerated(cues);
    emit cuesGenerated(cues);
    emit cuesReady(cues);
    emit subtitleGenerated(cues);

    emit subtitlesGeneratedRaw(lastGenerated_);
    emit generatedRaw(lastGenerated_);
    emit generationFinishedRaw(lastGenerated_);
    emit cuesGeneratedRaw(lastGenerated_);
}

void AutoSubtitleDialog::accept() {
    if (!generated_) {
        runGeneration();
    }
    QDialog::accept();
}

} // namespace bl::ui
