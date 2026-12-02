#pragma once

#include <bl_render/color_management.hpp>

#include <QWidget>

#include <QString>
#include <QStringList>

#include <memory>
#include <string>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace bl::ui {

// Minimal OCIO color settings panel: wraps a ColorSpaceManager, provides a
// file picker for .ocio configs and combo boxes for working/display spaces,
// and shows the loaded config name and its roles.
class ColorSettingsPanel : public QWidget {
    Q_OBJECT
public:
    explicit ColorSettingsPanel(QWidget* parent = nullptr);
    explicit ColorSettingsPanel(bl::ColorSpaceManager& manager,
                               QWidget* parent = nullptr);
    explicit ColorSettingsPanel(bl::ColorSpaceManager* manager,
                               QWidget* parent = nullptr);
    ColorSettingsPanel(QWidget* parent, bl::ColorSpaceManager* manager);
    ColorSettingsPanel(QWidget* parent, bl::ColorSpaceManager& manager);
    ~ColorSettingsPanel() override;

    // Wrapped manager access.
    bl::ColorSpaceManager* colorSpaceManager();
    const bl::ColorSpaceManager* colorSpaceManager() const;
    bl::ColorSpaceManager* colorManager() { return colorSpaceManager(); }
    const bl::ColorSpaceManager* colorManager() const { return colorSpaceManager(); }
    bl::ColorSpaceManager& colorSpaceManagerRef() { return *manager_; }
    const bl::ColorSpaceManager& colorSpaceManagerRef() const { return *manager_; }
    bl::ColorSpaceManager* manager() const { return manager_; }
    bl::ColorSpaceManager* colorSpaceManagerPtr() const { return manager_; }
    bl::ColorSpaceManager* colorManagerPtr() const { return manager_; }

    // Convenience accessors delegating to the wrapped manager.
    bool isConfigLoaded() const { return manager_ ? manager_->isConfigLoaded() : false; }
    QString configName() const;
    QString configPath() const;
    QStringList availableRoles() const;
    QStringList configColorSpaces() const;
    bl::ColorSpace workingSpace() const;
    bl::ColorSpace displaySpace() const;
    void setWorkingSpace(bl::ColorSpace space);
    void setDisplaySpace(bl::ColorSpace space);

    // Combo boxes.
    QComboBox* workingSpaceCombo() const { return workingCombo_; }
    QComboBox* workingSpaceComboBox() const { return workingCombo_; }
    QComboBox* workingCombo() const { return workingCombo_; }
    QComboBox* displaySpaceCombo() const { return displayCombo_; }
    QComboBox* displaySpaceComboBox() const { return displayCombo_; }
    QComboBox* displayCombo() const { return displayCombo_; }
    QComboBox* workingComboBox() const { return workingCombo_; }
    QComboBox* displayComboBox() const { return displayCombo_; }

    // File picker / path.
    QPushButton* loadConfigButton() const { return loadButton_; }
    QPushButton* browseButton() const { return loadButton_; }
    QPushButton* loadButton() const { return loadButton_; }
    QPushButton* filePickerButton() const { return loadButton_; }
    QPushButton* browseConfigButton() const { return loadButton_; }
    QPushButton* chooseConfigButton() const { return loadButton_; }
    QPushButton* selectConfigButton() const { return loadButton_; }
    QLineEdit* configPathEdit() const { return pathEdit_; }
    QLineEdit* pathEdit() const { return pathEdit_; }

    // Displayed info.
    QLabel* configNameLabel() const { return nameLabel_; }
    QLabel* nameLabel() const { return nameLabel_; }
    QLabel* configLabel() const { return nameLabel_; }
    QLabel* ocioConfigLabel() const { return nameLabel_; }
    QLabel* rolesLabel() const { return rolesLabel_; }
    QListWidget* rolesList() const { return rolesList_; }
    QListWidget* rolesWidget() const { return rolesList_; }
    QListWidget* availableRolesList() const { return rolesList_; }
    QListWidget* spacesList() const { return spacesList_; }
    QListWidget* configSpacesList() const { return spacesList_; }
    QListWidget* roleList() const { return rolesList_; }
    QListWidget* rolesListView() const { return rolesList_; }

public slots:
    // Opens a file dialog and loads the chosen .ocio config.
    void browseConfig();
    void pickConfig();
    void openConfigFileDialog();

    // Loads a specific config path. Returns true on success.
    bool loadConfig(const QString& path);
    bool loadConfig(const std::string& path);
    bool loadOcioConfig(const QString& path);
    bool loadOcioConfig(const std::string& path);
    bool loadOcio(const QString& path);
    bool loadOcio(const std::string& path);

private slots:
    void onWorkingSpaceChanged(int index);
    void onDisplaySpaceChanged(int index);

private:
    void setupUi();
    void syncFromManager();
    void refreshConfigInfo();

    bl::ColorSpaceManager* manager_{nullptr};
    std::unique_ptr<bl::ColorSpaceManager> ownedManager_;
    bool ownsManager_{false};

    QComboBox* workingCombo_{nullptr};
    QComboBox* displayCombo_{nullptr};
    QPushButton* loadButton_{nullptr};
    QLineEdit* pathEdit_{nullptr};
    QLabel* nameLabel_{nullptr};
    QLabel* rolesLabel_{nullptr};
    QListWidget* rolesList_{nullptr};
    QListWidget* spacesList_{nullptr};
};

} // namespace bl::ui
