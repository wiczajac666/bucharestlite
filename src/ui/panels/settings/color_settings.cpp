#include "panels/settings/color_settings.hpp"

#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVariant>
#include <QVBoxLayout>

#include <bl_render/color_management.hpp>

namespace bl::ui {

ColorSettingsPanel::ColorSettingsPanel(QWidget* parent)
    : QWidget(parent) {
    ownedManager_ = std::make_unique<bl::ColorSpaceManager>();
    manager_ = ownedManager_.get();
    ownsManager_ = true;
    setupUi();
    syncFromManager();
}

ColorSettingsPanel::ColorSettingsPanel(bl::ColorSpaceManager& manager, QWidget* parent)
    : QWidget(parent), manager_(&manager), ownsManager_(false) {
    setupUi();
    syncFromManager();
}

ColorSettingsPanel::ColorSettingsPanel(bl::ColorSpaceManager* manager, QWidget* parent)
    : QWidget(parent) {
    if (manager) {
        manager_ = manager;
        ownsManager_ = false;
    } else {
        ownedManager_ = std::make_unique<bl::ColorSpaceManager>();
        manager_ = ownedManager_.get();
        ownsManager_ = true;
    }
    setupUi();
    syncFromManager();
}

ColorSettingsPanel::ColorSettingsPanel(QWidget* parent, bl::ColorSpaceManager* manager)
    : ColorSettingsPanel(manager, parent) {}

ColorSettingsPanel::ColorSettingsPanel(QWidget* parent, bl::ColorSpaceManager& manager)
    : ColorSettingsPanel(manager, parent) {}

ColorSettingsPanel::~ColorSettingsPanel() = default;

bl::ColorSpaceManager* ColorSettingsPanel::colorSpaceManager() {
    return manager_;
}

const bl::ColorSpaceManager* ColorSettingsPanel::colorSpaceManager() const {
    return manager_;
}

void ColorSettingsPanel::setupUi() {
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(12);
    mainLayout->setContentsMargins(12, 12, 12, 12);

    auto* form = new QFormLayout();
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    // File picker row.
    pathEdit_ = new QLineEdit(this);
    pathEdit_->setObjectName(QStringLiteral("configPathEdit"));
    pathEdit_->setReadOnly(true);
    pathEdit_->setPlaceholderText(tr("No .ocio config loaded"));

    loadButton_ = new QPushButton(tr("Load .ocio..."), this);
    loadButton_->setObjectName(QStringLiteral("loadConfigButton"));
    connect(loadButton_, &QPushButton::clicked, this, &ColorSettingsPanel::browseConfig);

    auto* row = new QHBoxLayout();
    row->addWidget(pathEdit_, 1);
    row->addWidget(loadButton_);
    form->addRow(tr("OCIO Config:"), row);

    // Combo boxes.
    workingCombo_ = new QComboBox(this);
    workingCombo_->setObjectName(QStringLiteral("workingSpaceCombo"));
    for (bl::ColorSpace cs : bl::ColorSpaceManager::supportedSpaces()) {
        workingCombo_->addItem(QString::fromStdString(bl::ColorSpaceManager::colorSpaceName(cs)),
                               static_cast<int>(cs));
    }
    connect(workingCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ColorSettingsPanel::onWorkingSpaceChanged);

    displayCombo_ = new QComboBox(this);
    displayCombo_->setObjectName(QStringLiteral("displaySpaceCombo"));
    for (bl::ColorSpace cs : bl::ColorSpaceManager::supportedSpaces()) {
        displayCombo_->addItem(QString::fromStdString(bl::ColorSpaceManager::colorSpaceName(cs)),
                               static_cast<int>(cs));
    }
    connect(displayCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ColorSettingsPanel::onDisplaySpaceChanged);

    form->addRow(tr("Working Space:"), workingCombo_);
    form->addRow(tr("Display Space:"), displayCombo_);

    mainLayout->addLayout(form);

    // Config info.
    nameLabel_ = new QLabel(tr("No config loaded"), this);
    nameLabel_->setObjectName(QStringLiteral("configNameLabel"));
    mainLayout->addWidget(nameLabel_);

    rolesLabel_ = new QLabel(tr("Roles:"), this);
    rolesLabel_->setObjectName(QStringLiteral("rolesLabel"));
    mainLayout->addWidget(rolesLabel_);

    rolesList_ = new QListWidget(this);
    rolesList_->setObjectName(QStringLiteral("rolesList"));
    mainLayout->addWidget(rolesList_, 1);

    spacesList_ = new QListWidget(this);
    spacesList_->setObjectName(QStringLiteral("spacesList"));
    spacesList_->setVisible(false);
    mainLayout->addWidget(spacesList_);
}

void ColorSettingsPanel::syncFromManager() {
    if (!manager_) return;
    // Working/display combos.
    if (workingCombo_) {
        int idx = workingCombo_->findData(static_cast<int>(manager_->workingSpace()));
        if (idx >= 0) workingCombo_->setCurrentIndex(idx);
    }
    if (displayCombo_) {
        int idx = displayCombo_->findData(static_cast<int>(manager_->displaySpace()));
        if (idx >= 0) displayCombo_->setCurrentIndex(idx);
    }
    if (pathEdit_) {
        pathEdit_->setText(QString::fromStdString(manager_->configPath()));
    }
    refreshConfigInfo();
}

void ColorSettingsPanel::refreshConfigInfo() {
    if (!manager_) return;
    if (manager_->isConfigLoaded()) {
        nameLabel_->setText(QString::fromStdString(manager_->configName()));
        pathEdit_->setText(QString::fromStdString(manager_->configPath()));
    } else {
        nameLabel_->setText(tr("No config loaded"));
    }
    rolesList_->clear();
    QStringList roleNames;
    for (const auto& r : manager_->availableRoles()) {
        rolesList_->addItem(QString::fromStdString(r));
        roleNames << QString::fromStdString(r);
    }
    rolesLabel_->setText(roleNames.join(QStringLiteral(", ")));
    spacesList_->clear();
    for (const auto& s : manager_->configColorSpaces()) {
        spacesList_->addItem(QString::fromStdString(s));
    }
    // Update roles label with count.
    rolesLabel_->setText(tr("Roles: %1").arg(rolesList_->count()));
}

void ColorSettingsPanel::browseConfig() {
    openConfigFileDialog();
}

void ColorSettingsPanel::pickConfig() {
    openConfigFileDialog();
}

void ColorSettingsPanel::openConfigFileDialog() {
    QString path = QFileDialog::getOpenFileName(this, tr("Load OCIO Config"),
                                                QString(), tr("OCIO Config (*.ocio);;All Files (*)"));
    if (!path.isEmpty()) {
        loadConfig(path);
    }
}

bool ColorSettingsPanel::loadConfig(const QString& path) {
    if (!manager_) return false;
    bool ok = manager_->loadConfig(path.toStdString());
    if (ok) {
        if (pathEdit_) pathEdit_->setText(path);
        refreshConfigInfo();
    }
    return ok;
}

bool ColorSettingsPanel::loadConfig(const std::string& path) {
    return loadConfig(QString::fromStdString(path));
}

bool ColorSettingsPanel::loadOcioConfig(const QString& path) {
    return loadConfig(path);
}

bool ColorSettingsPanel::loadOcioConfig(const std::string& path) {
    return loadConfig(QString::fromStdString(path));
}

bool ColorSettingsPanel::loadOcio(const QString& path) {
    return loadConfig(path);
}

bool ColorSettingsPanel::loadOcio(const std::string& path) {
    return loadConfig(QString::fromStdString(path));
}

void ColorSettingsPanel::onWorkingSpaceChanged(int index) {
    if (!manager_ || !workingCombo_) return;
    // Not named "data": QWidget has a protected `data` member, and a local of
    // that name is C4458 under MSVC (/W4 /WX).
    QVariant item = workingCombo_->itemData(index);
    if (!item.isValid()) return;
    manager_->setWorkingSpace(static_cast<bl::ColorSpace>(item.toInt()));
}

void ColorSettingsPanel::onDisplaySpaceChanged(int index) {
    if (!manager_ || !displayCombo_) return;
    QVariant item = displayCombo_->itemData(index);
    if (!item.isValid()) return;
    manager_->setDisplaySpace(static_cast<bl::ColorSpace>(item.toInt()));
}

QString ColorSettingsPanel::configName() const {
    return manager_ ? QString::fromStdString(manager_->configName()) : QString();
}

QString ColorSettingsPanel::configPath() const {
    return manager_ ? QString::fromStdString(manager_->configPath()) : QString();
}

QStringList ColorSettingsPanel::availableRoles() const {
    QStringList out;
    if (manager_) for (const auto& r : manager_->availableRoles()) out << QString::fromStdString(r);
    return out;
}

QStringList ColorSettingsPanel::configColorSpaces() const {
    QStringList out;
    if (manager_) for (const auto& s : manager_->configColorSpaces()) out << QString::fromStdString(s);
    return out;
}

bl::ColorSpace ColorSettingsPanel::workingSpace() const {
    return manager_ ? manager_->workingSpace() : bl::ColorSpace::Rec709;
}

bl::ColorSpace ColorSettingsPanel::displaySpace() const {
    return manager_ ? manager_->displaySpace() : bl::ColorSpace::sRGB;
}

void ColorSettingsPanel::setWorkingSpace(bl::ColorSpace space) {
    if (manager_) manager_->setWorkingSpace(space);
    if (workingCombo_) {
        int idx = workingCombo_->findData(static_cast<int>(space));
        if (idx >= 0) workingCombo_->setCurrentIndex(idx);
    }
}

void ColorSettingsPanel::setDisplaySpace(bl::ColorSpace space) {
    if (manager_) manager_->setDisplaySpace(space);
    if (displayCombo_) {
        int idx = displayCombo_->findData(static_cast<int>(space));
        if (idx >= 0) displayCombo_->setCurrentIndex(idx);
    }
}

} // namespace bl::ui
