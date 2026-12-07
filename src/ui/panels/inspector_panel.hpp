#pragma once

#include "app/project_controller.hpp"
#include "panels/clip_edit_controller.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QTableWidget>
#include <QWidget>

#include <bl_render/motion_tracker.hpp>
#include <bl_timeline/clip.hpp>

#include <functional>

class QCheckBox;
class QLineEdit;
class QMenu;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

namespace bl::ui {

class ParamSlider;

// Full inspector panel: clip properties, speed, keyframes (list-based), and
// effect stack. Single-clip editing only — showing or editing nothing when
// zero or two-or-more clips are selected.
class InspectorPanel : public QWidget {
    Q_OBJECT
public:
    explicit InspectorPanel(ProjectController* controller,
                            QWidget* parent = nullptr);

    // Reloads the entire inspector from the model. Called by MainWindow after
    // wiring selectionChanged → showSelection.
    void showSelection(const QSet<ClipId>& ids);

    // Adds an effect to the selected clip by registry id (test + menu entry).
    void addEffectById(const QString& effectId);

    // Adds a LUT (.cube) effect to the selected clip, sourced from `path`.
    void addCubeLutEffect(const QString& path);

    // Supplies source frames for motion tracking. The provider receives the
    // media item id, the source start time, frame count and requested frame
    // size. MainWindow wires this to the preview engine's decoder.
    using SourceFrameProvider = std::function<bl::TrackFrameSequence(
        const std::string&, bl::Time, int, int, int)>;
    void setSourceFrameProvider(SourceFrameProvider provider);

    // Test helpers.
    bool hasClip() const { return currentFlat_.has_value(); }
    bool isPlaceholderShown() const;

signals:
    void clipChanged();

private:
    // Helpers.
    struct ClipLocation {
        int flat{0};
        ClipId id;
    };
    std::optional<ClipLocation> findSelectedClip(const QSet<ClipId>& ids) const;
    void clearUI();
    void reloadFromModel();

    // Sections.
    QWidget* buildNameSection(QWidget* parent);
    QWidget* buildSourceSection(QWidget* parent);
    QWidget* buildSpeedSection(QWidget* parent);
    QWidget* buildAudioSection(QWidget* parent);
    QWidget* buildColorSection(QWidget* parent);
    QWidget* buildKeyframeSection(QWidget* parent);
    QWidget* buildMotionTrackingSection(QWidget* parent);
    QWidget* buildEffectSection(QWidget* parent);
    QWidget* buildMaskSection(QWidget* parent);

    void onNameChanged();
    void onSubtitleChanged();
    void onSourceChanged();
    void onSpeedChanged();
    void onGainChanged();
    void onPanChanged();
    void onColorButton(int index);
    void onKeyframeChannelChanged();
    void onAddKeyframe();
    void onRemoveKeyframe();
    void onKeyframeCellChanged(int row, int column);
    void onAnalyzeMotion();
    void onRemoveEffect();
    void onReorderEffectUp();
    void onReorderEffectDown();
    void onEffectEnabledChanged();
    void onEffectParamsChanged();
    void rebuildEffectParams(const EffectInstance& effect);
    void onParamCommitted(const std::string& key, double value);

    // Masks.
    const Clip* currentClip() const;
    int selectedMaskIndex() const;
    void reloadMaskTable();
    void commitMasks(std::vector<Mask> masks);
    void onAddMask();
    void onRemoveMask();
    void onMaskSelected(int row);
    void onMaskPointChanged(int row, int column);
    void onMaskAddPoint();
    void onMaskRemovePoint();
    void onMaskPropertyChanged();

    ProjectController* controller_{nullptr};
    ClipEditController editor_;

    std::optional<int> currentFlat_;
    ClipId currentId_;
    bool suppress_{false};

    // Stacked layout: index 0 = placeholder, index 1 = clip editor.
    QStackedWidget* stack_{nullptr};
    QLabel* placeholderLabel_{nullptr};
    QWidget* editorWidget_{nullptr};

    // Name.
    QLineEdit* nameEdit_{nullptr};

    // Subtitle text (soft subtitles; exported as a subtitle stream).
    QLineEdit* subtitleEdit_{nullptr};

    // Source / timeline readouts.
    QLineEdit* sourceInEdit_{nullptr};
    QLineEdit* sourceOutEdit_{nullptr};
    QLabel* timelineStartLabel_{nullptr};
    QLabel* timelineDurationLabel_{nullptr};

    // Speed.
    QSpinBox* speedNum_{nullptr};
    QSpinBox* speedDen_{nullptr};
    QCheckBox* speedReverse_{nullptr};

    // Audio (gain/pan).
    QWidget* audioGroup_{nullptr};
    QDoubleSpinBox* gainSpin_{nullptr};
    QDoubleSpinBox* panSpin_{nullptr};

    // Color label buttons.
    std::vector<QPushButton*> colorButtons_;

    // Keyframes.
    QComboBox* keyframeChannel_{nullptr};
    QTableWidget* keyframeTable_{nullptr};
    QPushButton* keyframeAdd_{nullptr};
    QPushButton* keyframeRemove_{nullptr};

    // Motion tracking (region is entered in sequence pixels).
    QSpinBox* motionX_{nullptr};
    QSpinBox* motionY_{nullptr};
    QSpinBox* motionW_{nullptr};
    QSpinBox* motionH_{nullptr};
    QSpinBox* motionFrames_{nullptr};
    QPushButton* motionAnalyze_{nullptr};
    QLabel* motionStatus_{nullptr};
    SourceFrameProvider sourceFrames_;

    // Effects.
    QListWidget* effectList_{nullptr};
    QPushButton* effectAdd_{nullptr};
    QMenu* effectAddMenu_{nullptr};
    QPushButton* effectRemove_{nullptr};
    QPushButton* effectUp_{nullptr};
    QPushButton* effectDown_{nullptr};
    QLabel* effectEnabledLabel_{nullptr};
    QCheckBox* effectEnabledCheck_{nullptr};
    QLabel* effectParamsLabel_{nullptr};
    QLineEdit* effectParamsEdit_{nullptr};
    QWidget* effectSliders_{nullptr};
    QVBoxLayout* effectSlidersLayout_{nullptr};
    std::vector<ParamSlider*> paramSliders_;

    // Masks.
    QListWidget* maskList_{nullptr};
    QPushButton* maskAdd_{nullptr};
    QPushButton* maskRemove_{nullptr};
    QPushButton* maskPointAdd_{nullptr};
    QPushButton* maskPointRemove_{nullptr};
    QTableWidget* maskPointTable_{nullptr};
    QDoubleSpinBox* maskFeather_{nullptr};
    QDoubleSpinBox* maskOpacity_{nullptr};
    QCheckBox* maskInvert_{nullptr};
    QCheckBox* maskSmooth_{nullptr};
    QWidget* maskDetail_{nullptr};
};

} // namespace bl::ui